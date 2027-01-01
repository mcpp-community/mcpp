// host_graph.cpp -- the build programs' graph (mcpp#797). Declared in `:state`.
//
// A build program is a program of the build-program configuration: its main
// file is `build.mcpp` (or the program a rule feature synthesises), and its
// dependencies are the libraries its package asks for in
// `[build-dependencies]` -- and those a dependency hands on with
// `reexport = true`. The programs of one build that share a host toolchain and
// a C++ standard are the members of one workspace, written to
//
//     <work root>/target/.build-mcpp/host/<group>/
//
// and planned and built by the engine itself, in a sub-build (the same entry
// the host tools use). Each dependency is compiled as the whole package it is
// -- its include directories, defines, features, its own dependencies, its
// implementation units -- and `build.mcpp` is compiled by the same plan, so a
// BMI and the program importing it come from one flag producer by
// construction. The workspace is written to disk so that `mcpp build` in that
// directory reproduces the compile of the build programs.
//
// A PROGRAM IS COMPILED WHEN ITS IDENTITY MOVED. The identity is computed from
// this build's resolution, without planning the sub-build: the engine
// version, the toolchain, the standard, the program's text, and every package
// of its graph -- name, version, source, the features of its build-program
// instance, and the content of a source tree that can change in place
// (`source_digest`). Every program of a build whose identity stands is run, or
// replayed, without the sub-build being planned at all.

module mcpp.build.prepare;
import :state;

import std;
import mcpp.diag;
import mcpp.build.dirlock;   // refused: a lock not taken, as a refusal
import mcpp.log;
import mcpp.build.backend;
import mcpp.build.build_program;
import mcpp.build.engine_package;
import mcpp.build.ninja;
import mcpp.build.plan;
import mcpp.build.progress;
import mcpp.build.refusal;
import mcpp.build.provisions;
import mcpp.build.source_digest;
import mcpp.build.tool_store;
import mcpp.build.unit_cache;   // Stamp
import mcpp.build.unit_reads;
import nlohmann.json;
import mcpp.manifest;
import mcpp.config;   // resolve_project_index_path
import mcpp.modgraph.scanner;
import mcpplibs.os;            // fs::from_utf8: a recorded path back to a path
import mcpplibs.os.platform;
import mcpp.home;
import mcpp.home.files;
import mcpp.pm.mangle;
import mcpp.provider.select;
import mcpp.runtime.binding;
import mcpp.toolchain.fingerprint;
import mcpp.toolchain.triple;
import mcpp.ui;
import mcpp.version;
import mcpp.invocation;
import mcpp.libs.copy;
import mcpp.libs.entry_sizes;

namespace mcpp::build {

namespace fs = std::filesystem;

namespace {

std::string qualified(const mcpp::manifest::Manifest& m) {
    return m.package.namespace_.empty() ? m.package.name
                                        : m.package.namespace_ + "." + m.package.name;
}

const mcpp::manifest::Manifest& manifest_of(const PrepareState& state, std::size_t i) {
    return i == 0 ? *state.m : state.packages[i].manifest;
}

bool imports_engine(std::string_view text);
std::vector<fs::path> build_plugin_units(const mcpp::manifest::Manifest& m, const fs::path& root,
                                         const std::vector<std::string>& features);

// A TOML basic string.
std::string toml_string(std::string_view s) {
    std::string out = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') out.push_back('\\');
        out.push_back(c);
    }
    out.push_back('"');
    return out;
}

// A bare key when it is one, a quoted key otherwise.
std::string key(std::string_view s) {
    const bool bare = !s.empty() && std::ranges::all_of(s, [](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_';
    });
    return bare ? std::string(s) : toml_string(s);
}

std::string path_text(const fs::path& p) {
    const auto u = p.lexically_normal().generic_u8string();
    return std::string(reinterpret_cast<const char*>(u.data()), u.size());
}

std::string list(const std::vector<std::string>& v) {
    std::string out = "[";
    for (auto const& e : v) {
        if (out.size() > 1) out += ", ";
        out += toml_string(e);
    }
    return out + "]";
}

// The program text of package `i`: its `build.mcpp`, or the program its
// rules describe when it has none.
struct ProgramSource {
    fs::path    file;         // empty when synthesised
    std::string synthesised;  // the text, when synthesised
    bool exists() const { return !file.empty() || !synthesised.empty(); }
};

ProgramSource program_source(const PrepareState& state, std::size_t i) {
    const auto root = i == 0 ? *state.root : state.packages[i].root;
    std::error_code ec;
    if (fs::is_regular_file(root / "build.mcpp", ec)) return {root / "build.mcpp", {}};
    auto const& rules = manifest_of(state, i).buildConfig.ruleModules;
    if (rules.empty()) return {};
    return {{}, mcpp::build::synthesised_rule_program(rules)};
}

// The member a program is in the build programs' workspace: its package's
// qualified name, made a directory name, and a digest of its root (two
// packages of one name do not meet in one build, but a name says nothing
// about where it came from).
std::string member_name(const PrepareState& state, std::size_t i) {
    std::string n = qualified(manifest_of(state, i));
    for (auto& c : n)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_') c = '-';
    const auto root = i == 0 ? *state.root : state.packages[i].root;
    return std::format("{}-{}", n, mcpp::toolchain::hash_string(path_text(root)).substr(0, 6));
}

// The scope of package `i`'s build program (ResolvedKey::scope).
std::string program_scope_of(const PrepareState& state, std::size_t i);

// WHAT PROGRAM `i` HOLDS IN PLACE OF A PACKAGE OF THIS GRAPH (§21 A1). The edges
// of a package the target holds are the target's and name the versions the
// TARGET resolved; a program whose requests one of them does not admit holds
// another, and its graph compiles that one (`scope_pins`). Read without this,
// the program's packages were both versions, and one library was refused as two
// that declare one module (design 2026-12-25, M128).
std::map<std::size_t, std::size_t> own_versions(const PrepareState& state, std::size_t i) {
    std::map<std::size_t, std::size_t> out;
    const auto scope = program_scope_of(state, i);
    if (scope.empty()) return out;
    for (auto const& [k, rec] : state.resolved) {
        auto mine = k;
        mine.scope = scope;
        const auto it = state.resolved.find(mine);
        if (it != state.resolved.end() && it->second.depIndex != rec.depIndex)
            out[rec.depIndex + 1] = it->second.depIndex + 1;
    }
    return out;
}

std::size_t held(const std::map<std::size_t, std::size_t>& own, std::size_t d) {
    const auto it = own.find(d);
    return it == own.end() ? d : it->second;
}

// The libraries program `i` uses: the providers of a build-program library
// this package sees, its own `[build-dependencies]` and what a dependency
// re-exports to it.
std::vector<std::size_t> program_libraries(const PrepareState& state, std::size_t i) {
    std::set<std::size_t> out;
    if (i >= state.provisionGraph.visible.size()) return {};
    const auto own = own_versions(state, i);
    for (auto const& pr : state.provisionGraph.visible[i])
        if (pr.kind == mcpp::build::provisions::Kind::HostModule && pr.provider < state.packages.size())
            out.insert(held(own, pr.provider));
    return {out.begin(), out.end()};
}

// Every package below the libraries of program `i`, over every edge: the
// packages of its graph.
std::vector<std::size_t> program_closure(const PrepareState& state, std::size_t i) {
    const auto own = own_versions(state, i);
    auto work = program_libraries(state, i);
    std::set<std::size_t> seen(work.begin(), work.end());
    while (!work.empty()) {
        const auto p = work.back();
        work.pop_back();
        for (auto const& e : state.dependencyEdges) {
            if (e.consumerPackageIndex != p || e.dependencyPackageIndex >= state.packages.size()
                || e.targetRowOnly || !e.matches_mutex_instance(MutexGroupInstance::Build))
                continue;
            if (const auto d = held(own, e.dependencyPackageIndex); seen.insert(d).second) work.push_back(d);
        }
    }
    return {seen.begin(), seen.end()};
}

// How the build programs' graph names package `d`: the version this build
// resolved for an index package, the directory otherwise (a `path` package,
// a git checkout, a workspace member).
struct DependencyLine {
    std::string ns, name, source;   // `source`: the inline table's location keys
};

DependencyLine dependency_line(const PrepareState& state, std::size_t d) {
    auto const& m = state.packages[d].manifest;
    DependencyLine line{m.package.namespace_, m.package.name, {}};
    const auto* ident = d >= 1 && d - 1 < state.dep_cache_identities.size()
        ? &state.dep_cache_identities[d - 1] : nullptr;
    if (ident && ident->sourceKind == "version" && !engine::is_engine_package(state.packages[d].root)) {
        line.source = std::format("version = {}", toml_string("=" + (ident->version.empty()
                                                                ? m.package.version
                                                                : ident->version)));
        if (!ident->packageName.empty()) {
            // The index address the build resolved, which a Form B package's
            // manifest may spell differently.
            const auto dot = ident->packageName.find('.');
            if (line.ns.empty() && dot != std::string::npos) {
                line.ns = ident->packageName.substr(0, dot);
                line.name = ident->packageName.substr(dot + 1);
            }
        }
    } else {
        line.source = std::format("path = {}", toml_string(path_text(state.packages[d].root)));
    }
    return line;
}

std::string features_of(const PrepareState& state, std::size_t d) {
    const auto& f = d < state.buildProgramFeaturesByPackage.size()
        ? state.buildProgramFeaturesByPackage[d] : std::vector<std::string>{};
    std::vector<std::string> named;
    for (auto const& x : f)
        if (x != "default") named.push_back(x);
    return std::format("features = {}, default-features = {}", list(named),
                       std::ranges::find(f, std::string("default")) != f.end() ? "true" : "false");
}

// The toolchain the build programs are compiled with, as a sub-build is told
// it (the host tools' rule, SPEC-004 §10.1), and its identity.
struct HostToolchain {
    std::string spec;
    std::string identity;
    // What a program is linked against, and the revisions of the payloads that compile it: in each program's identity
    // and not in the group's name, since a base rewritten in place is the same group, built again in its directory.
    std::string base;
    // A toolchain named by path, as its table (design 2026-11-27 §3.1.1): the
    // build programs' workspace states it as `[workspace.toolchain]` and the
    // sub-build reads it there, as any project reads its own. A string spec
    // carries no table, and `path:<dir>` alone lost the sysroot, the launcher
    // and the tools the project stated.
    std::optional<mcpp::manifest::LocalToolchain> table;
    // The host graph's platform (SPEC-013 §6): the spelling the sub-build is
    // told it by and the target of this machine's architecture it serves.
    // Empty: the build programs are this machine's programs.
    std::string platform;
    std::string platformTarget;
    // It states its C library and C++ run-time in a prebuilt form
    // (`programs_under_platform`).
    bool platformPrebuilt = false;
};

std::expected<HostToolchain, std::string> host_toolchain(PrepareState& state) {
    HostToolchain t;
    // UNDER A HOST PLATFORM the build programs are images of this machine's
    // architecture: the platform's toolchain compiles them and its runner
    // runs them, the same on every system (§6.3). Their identity is the
    // platform's, with no trace of this machine's compiler.
    if (!state.hostPlatformSel.none) {
        if (auto r = load_host_platform(state); !r) return std::unexpected(r.error());
        t.platform = host_platform_choice(state);
        t.platformTarget = state.hostPlatformTarget;
        t.spec = state.hostPlatform.fields.toolchain.value;
        t.platformPrebuilt =
            mcpp::platform::provider_view(state.hostPlatform.fields, t.platformTarget).sysroot.set;
        t.identity = std::format("platform {}|{}|{}", state.hostPlatform.identity(),
                                 t.platformTarget, t.spec);
        return t;
    }
    auto host = state.host_tc_for_build_program();
    if (!host) return std::unexpected(host.error());
    t.spec = state.host_spec_for_build_program();
    t.identity = std::format("{}|{}|{}|{}", t.spec, path_text(host->first),
                             host->second.version, host->second.targetTriple);
    t.base = mcpp::runtime::base_digest(state.runtimeBindingSnapshot);
    if (const auto payload = mcpp::provider::payload_holding(host->first))
        t.base += revision_suffix(mcpp::provider::revision_of(*payload).value_or(0));
    // The table the build's own toolchain was named by, when the build
    // programs use that toolchain: its fields and its programs' stamps are in
    // the driver's identity (local_identity), which keys the programs too.
    if (state.localToolchain && !state.localToolchain->configure
        && t.spec == "path:" + state.localToolchain->path) {
        t.table = *state.localToolchain;
        t.identity += "|" + mcpp::toolchain::hash_string(host->second.driverIdent);
    }
    return t;
}

// `[workspace.toolchain]` for the build programs' workspace: this platform's
// entry, the table of the toolchain named by path, every path absolute (the
// manifest is written elsewhere than the project's).
std::string toolchain_table_text(const mcpp::manifest::LocalToolchain& lt) {
    std::vector<std::string> fields{"path = " + toml_string(lt.path)};
    if (!lt.prefix.empty())   fields.push_back("prefix = " + toml_string(lt.prefix));
    if (!lt.sysroot.empty())  fields.push_back("sysroot = " + toml_string(lt.sysroot));
    if (!lt.family.empty())   fields.push_back("family = " + toml_string(lt.family));
    if (!lt.launcher.empty()) fields.push_back("launcher = " + toml_string(lt.launcher));
    if (!lt.tools.empty()) {
        std::string tools;
        for (auto const& [role, program] : lt.tools)
            tools += std::format("{}{} = {}", tools.empty() ? "" : ", ", role, toml_string(program));
        fields.push_back("tools = { " + tools + " }");
    }
    std::string row;
    for (auto const& f : fields) row += (row.empty() ? "" : ", ") + f;
    return std::format("\n[workspace.toolchain]\n{} = {{ {} }}\n", kCurrentPlatform, row);
}

fs::path host_root(const PrepareState& state) {
    if (!state.overrides.host_programs_root.empty()) return state.overrides.host_programs_root;
    return state.workRoot / "target" / ".build-mcpp" / "host";
}

std::string standard_of(const PrepareState& state, std::size_t i) {
    auto const& s = manifest_of(state, i).cppStandard.canonical;
    return s.empty() ? std::string("c++23") : s;
}

}  // namespace

fs::path tree_digest_rows(const fs::path& root) {
    return mcpp::home::root() / "build-cache" / "digests"
         / (mcpp::toolchain::hash_string(path_text(root)).substr(0, 16) + ".tsv");
}

const TreeDigest& tree_digest(PrepareState& state, const fs::path& root, const mcpp::manifest::Manifest& m) {
    const auto key = path_text(root);
    if (auto it = state.treeDigests.find(key); it != state.treeDigests.end()) return it->second;
    return state.treeDigests.emplace(key, mcpp::build::source_tree_digest(
        root, tree_digest_rows(root), named_paths(root, m),
        mcpp::extension_table_for(m.buildConfig.moduleExtensions, m.buildConfig.deviceExtensions))).first->second;
}

std::string revision_suffix(int revision) { return revision > 0 ? std::format("+r{}", revision) : std::string{}; }

std::string source_identity_suffix(PrepareState& state, std::size_t pkgIdx) {
    if (pkgIdx == 0 || pkgIdx - 1 >= state.dep_cache_identities.size()) return {};
    const auto& id = state.dep_cache_identities[pkgIdx - 1];
    if (id.sourceKind == "git" && !id.sourceRef.empty()) return "+git." + id.sourceRef;
    if (id.sourceKind != "path") return {};
    const fs::path root = id.sourceRef.empty() ? state.packages[pkgIdx].root : fs::path(id.sourceRef);
    return "+path." + tree_digest(state, root, state.packages[pkgIdx].manifest).content.substr(0, 16);
}

namespace {

// The identity of program `i`: what its compile and link read.
std::string program_identity(PrepareState& state, std::size_t i, const ProgramSource& src,
                             const HostToolchain& tc) {
    std::string text = std::format("mcpp-build-program-v1\nengine {}\ntoolchain {}\nstandard {}\n",
                                   mcpp::MCPP_VERSION, tc.identity, standard_of(state, i));
    if (!tc.base.empty()) text += std::format("base {}\n", tc.base);
    text += src.file.empty() ? "program synthesised " + mcpp::toolchain::hash_string(src.synthesised)
                             : "program " + mcpp::toolchain::hash_file(src.file);
    text += '\n';
    // What the program reads when it runs is its package's payload, which a packaging revision replaces.
    if (const int r = manifest_of(state, i).package.payloadRevision; r > 0) text += std::format("payload {}\n", revision_suffix(r));
    const auto libs = program_libraries(state, i);
    for (auto d : libs) text += std::format("uses {}\n", qualified(state.packages[d].manifest));
    for (auto d : program_closure(state, i)) {
        auto const& pkg = state.packages[d];
        const auto* ident = d >= 1 && d - 1 < state.dep_cache_identities.size()
            ? &state.dep_cache_identities[d - 1] : nullptr;
        std::string source = ident ? ident->sourceKind + ":" + ident->sourceRef : "";
        std::string tree;
        // What names its tree beyond that: the content of one that can change
        // in place, the packaging revision of an index package's payload; a
        // pinned git checkout is named by its commit.
        if (!ident || (ident->sourceKind != "version" && ident->sourceKind != "git"))
            tree = tree_digest(state, pkg.root, pkg.manifest).content;
        else if (ident->sourceKind == "version") tree = revision_suffix(pkg.manifest.package.payloadRevision);
        const auto& f = d < state.buildProgramFeaturesByPackage.size()
            ? state.buildProgramFeaturesByPackage[d] : std::vector<std::string>{};
        text += std::format("package {} {} {} [{}] {}\n", qualified(pkg.manifest),
                            ident ? ident->version : pkg.manifest.package.version, source,
                            list(f), tree);
    }
    return mcpp::toolchain::hash_string(text);
}

// The primary modules package `d` exports in its build-program instance: the
// units its sources select, with the sources of the features that instance
// has and the target instance's manifest may not have folded in.
std::set<std::string> exported_modules(const PrepareState& state, std::size_t d,
                                       const std::vector<std::string>& features) {
    auto const& pkg = state.packages[d];
    std::set<fs::path> files;
    for (auto const& f : mcpp::modgraph::package_source_files(pkg.root, pkg.manifest))
        files.insert(f);
    for (auto const& f : features)
        if (auto it = pkg.manifest.buildConfig.featureSources.find(f);
            it != pkg.manifest.buildConfig.featureSources.end())
            for (auto const& g : it->second)
                for (auto const& file : mcpp::modgraph::expand_glob(pkg.root, g))
                    files.insert(file);
    std::set<std::string> out;
    for (auto const& file : files) {
        std::ifstream in(file, std::ios::binary);
        const std::string text{std::istreambuf_iterator<char>(in), {}};
        for (auto const& m : mcpp::pm::declared_module_roots(text)) out.insert(m);
    }
    return out;
}

const std::vector<std::string>& program_features(const PrepareState& state, std::size_t d) {
    static const std::vector<std::string> none;
    return d < state.buildProgramFeaturesByPackage.size() ? state.buildProgramFeaturesByPackage[d]
                                                          : none;
}

// What a program may import, refused by name before anything is compiled: a
// module of a package that reaches the program only as another library's
// dependency, a module a library offers behind a feature that is not enabled
// (SPEC-007 R9.7), and a module no library provides. Left to the compiler,
// each is `failed to read compiled module`, naming neither the package nor
// the key that would change the answer.
std::expected<void, std::string> check_program_imports(PrepareState& state, std::size_t i,
                                                       const ProgramSource& src) {
    std::string text = src.synthesised;
    if (!src.file.empty()) {
        std::ifstream in(src.file, std::ios::binary);
        text.assign(std::istreambuf_iterator<char>(in), {});
    }
    const auto wants = mcpp::pm::imported_module_names(text);
    if (wants.empty()) return {};
    auto libs = program_libraries(state, i);
    // What a library hands on: a dependency on a `reexport = true` edge of its
    // own `[dependencies]` is importable by the programs that use the library,
    // as a `[build-dependencies]` entry it re-exports is (provisions).
    const auto own = own_versions(state, i);
    for (std::size_t k = 0; k < libs.size(); ++k)
        for (auto const& e : state.dependencyEdges)
            if (e.consumerPackageIndex == libs[k] && !e.buildTable
                && e.matches_mutex_instance(MutexGroupInstance::Build) && e.reexport
                && e.dependencyPackageIndex < state.packages.size()
                && std::ranges::find(libs, held(own, e.dependencyPackageIndex)) == libs.end())
                libs.push_back(held(own, e.dependencyPackageIndex));
    std::set<std::string> available{"std", "std.compat", "mcpp", "mcpp.core"};
    std::map<std::string, std::size_t> providerOf;
    for (auto d : libs)
        for (auto const& m : exported_modules(state, d, program_features(state, d))) {
            available.insert(m);
            providerOf.emplace(m, d);
        }
    std::set<std::string> prerequisites;
    for (auto d : program_closure(state, i))
        if (std::ranges::find(libs, d) == libs.end())
            for (auto const& m : exported_modules(state, d, program_features(state, d)))
                prerequisites.insert(m);

    auto const& m = manifest_of(state, i);
    for (auto const& want : wants) {
        if (available.contains(want)) continue;
        if (prerequisites.contains(want)) {
            refusal::record(refusal::Code::HostModuleMissing);
            return std::unexpected(std::format(
                "build.mcpp imports '{}', which reaches this build only as a "
                "dependency of another build dependency.\n"
                "       A library's own dependencies are not importable from the "
                "program unless that library hands them on.\n"
                "       Either depend on the package providing '{}' directly, or "
                "have the library that owns it re-export it:\n"
                "         <that library's package> = {{ ..., reexport = true }}",
                want, want));
        }
        // #734 E7: a module a library offers behind a feature this build has
        // not enabled. Its files are read only now, on the way to an error.
        for (auto d : libs) {
            auto const& pm = state.packages[d].manifest;
            const auto& active = program_features(state, d);
            for (auto const& [feature, globs] : pm.buildConfig.featureSources) {
                if (std::ranges::find(active, feature) != active.end()) continue;
                for (auto const& g : globs)
                    for (auto const& file : mcpp::modgraph::expand_glob(state.packages[d].root, g)) {
                        std::ifstream in(file, std::ios::binary);
                        const std::string t{std::istreambuf_iterator<char>(in), {}};
                        const auto decl = mcpp::pm::declared_module_roots(t);
                        if (std::ranges::find(decl, want) == decl.end()) continue;
                        refusal::record(refusal::Code::HostModuleMissing);
                        return std::unexpected(std::format(
                            "build.mcpp imports '{}'\n"
                            "  provided by: {}, feature \"{}\" (not enabled)\n"
                            "  help: enable it on the dependency edge: {} = {{ ..., "
                            "features = [\"{}\"] }}",
                            want, qualified(pm), feature, qualified(pm), feature));
                    }
            }
        }
        // A dependency that could plausibly be meant: one the program does not
        // use as a library. Ranked by the one relation available without
        // resolving anything: a key sharing the imported name's first segment.
        const auto dot  = want.find('.');
        const auto head = dot == std::string::npos ? want : want.substr(0, dot);
        std::string near, all;
        auto scan = [&](const std::map<std::string, mcpp::manifest::DependencySpec>& deps,
                        std::string_view section, bool buildTable) {
            for (auto const& [k, s] : deps) {
                const bool library = buildTable
                    && (s.hostModuleDeclared ? s.hostModule : s.tools.empty() && s.artifacts.empty());
                if (library) continue;
                const auto one = std::format("{} (in [{}])", k, section);
                auto& dst = k.starts_with(head + ".") || k == head ? near : all;
                if (!dst.empty()) dst += ", ";
                dst += one;
            }
        };
        scan(m.buildDependencies, "build-dependencies", true);
        scan(m.dependencies, "dependencies", false);
        const std::string candidates = near.empty() ? all : near;
        std::string importable;
        for (auto const& a : available) {
            if (a == "std" || a == "std.compat" || a == "mcpp" || a == "mcpp.core") continue;
            if (!importable.empty()) importable += ", ";
            importable += a;
        }
        refusal::record(refusal::Code::HostModuleMissing);
        return std::unexpected(std::format(
            "build.mcpp imports '{}', and no build dependency provides it.\n"
            "       A build program imports the public modules of the libraries in its\n"
            "       package's [build-dependencies]; an entry that lists only `tools`, or\n"
            "       states `host-module = false`, asks for no library:\n"
            "         [build-dependencies]\n"
            "         <namespace>.<name> = {{ version = \"...\" }}      # or `host-module = true` beside `tools`\n"
            "       importable here: {}\n"
            "{}",
            want, importable.empty() ? "(none)" : importable,
            candidates.empty()
                ? "       This package declares no dependency that could provide it."
                : std::format("       declared without its library: {}", candidates)));
    }
    return {};
}

// ONE MODULE NAME, ONE PROVIDER, IN ONE PROGRAM. Two packages of a program's
// graph that declare one module name would both be compiled and linked, and
// the failure would be a duplicate module initializer naming one object twice.
// The two package identities and the two interface paths are the content of
// the refusal: with one name shared they are the only way to tell them apart.
std::expected<void, std::string> check_module_collisions(const PrepareState& state, std::size_t i) {
    std::map<std::string, std::pair<std::size_t, fs::path>> seen;
    for (auto d : program_closure(state, i)) {
        if (engine::is_engine_package(state.packages[d].root)) continue;
        auto const& pkg = state.packages[d];
        std::set<fs::path> files;
        for (auto const& f : mcpp::modgraph::package_source_files(pkg.root, pkg.manifest))
            files.insert(f);
        for (auto const& f : program_features(state, d))
            if (auto it = pkg.manifest.buildConfig.featureSources.find(f);
                it != pkg.manifest.buildConfig.featureSources.end())
                for (auto const& g : it->second)
                    for (auto const& file : mcpp::modgraph::expand_glob(pkg.root, g))
                        files.insert(file);
        for (auto const& file : files) {
            std::ifstream in(file, std::ios::binary);
            const std::string text{std::istreambuf_iterator<char>(in), {}};
            for (auto const& m : mcpp::pm::declared_module_roots(text)) {
                auto [it, fresh] = seen.try_emplace(m, d, file);
                if (fresh || it->second.first == d) continue;
                return std::unexpected(std::format(
                    "two libraries of the build program of '{}' declare the module '{}':\n"
                    "         {}  ({})\n"
                    "         {}  ({})\n"
                    "       A module name identifies one module within a program. Depend on one "
                    "of them, or rename the module in one.",
                    qualified(manifest_of(state, i)), m,
                    qualified(state.packages[it->second.first].manifest),
                    path_text(it->second.second), qualified(pkg.manifest), path_text(file)));
            }
        }
    }
    return {};
}

// SPEC-007 R9.6: a module whose name opens with `mcpp.<reserved>` comes only
// from a package of namespace `mcpp`. Warned once per (package, module).
void warn_reserved_prefixes(const PrepareState& state, std::size_t i) {
    static std::set<std::string> warned;
    for (auto d : program_libraries(state, i)) {
        auto const& pm = state.packages[d].manifest;
        for (auto const& m : exported_modules(state, d, program_features(state, d)))
            if (auto w = mcpp::build::provisions::reserved_prefix_warning(m, pm.package.namespace_,
                                                                          qualified(pm)))
                if (warned.insert(qualified(pm) + "\x1e" + m).second)
                    mcpp::diag::warning("build/rule-namespace", *w);
    }
}

// What `ensure_build_programs` learned about one program.
struct Program {
    std::size_t   index = 0;
    ProgramSource source;
    std::string   member;
    std::string   identity;
    std::string   group;      // the group directory's name
    // The versions its own resolution holds (design 2026-11-19 §21 A2).
    std::map<std::string, std::string> pins;
};

// A file a program's compile read, as the group's record keeps it (`reads`).
struct ProgramRead {
    fs::path                          path;
    mcpp::build::unit_cache::Stamp    stamp;
};

nlohmann::json reads_json(const std::vector<ProgramRead>& reads) {
    auto out = nlohmann::json::array();
    for (auto const& r : reads)
        out.push_back({{"path", path_text(r.path)}, {"size", r.stamp.size},
                       {"mtime", r.stamp.mtime}, {"digest", r.stamp.digest}});
    return out;
}

// The reads a row records; nullopt when a row of an earlier engine has none
// or one entry cannot be read, which makes the program stale.
std::optional<std::vector<ProgramRead>> reads_of_row(const nlohmann::json& row) {
    auto it = row.find("reads");
    if (it == row.end() || !it->is_array()) return std::nullopt;
    std::vector<ProgramRead> out;
    for (auto const& e : *it) {
        if (!e.is_object() || !e.contains("path") || !e["path"].is_string()
            || !e.contains("digest") || !e["digest"].is_string())
            return std::nullopt;
        out.push_back({mcpplibs::os::fs::from_utf8(e["path"].get<std::string>()),
                       {e.value("size", std::uintmax_t{0}), e.value("mtime", std::int64_t{0}),
                        e["digest"].get<std::string>()}});
    }
    return out;
}

// The identity the run cache is keyed on: the prediction, and each file the
// compile read with its content. A program that read none keeps the prediction.
std::string observed_identity(const std::string& predicted, const std::vector<ProgramRead>& reads) {
    if (reads.empty()) return predicted;
    std::string text = predicted + "\n";
    for (auto const& r : reads) text += std::format("read {} {}\n", path_text(r.path), r.stamp.digest);
    return mcpp::toolchain::hash_string(text);
}

// Whether every read still holds what the row recorded; a read whose time
// moved over the same content is refreshed in place.
bool reads_unchanged(std::vector<ProgramRead>& reads, bool& refreshed) {
    for (auto& r : reads) {
        std::optional<mcpp::build::unit_cache::Stamp> now;
        if (!mcpp::build::unit_cache::unchanged(r.path, r.stamp, &now)) return false;
        if (now) { r.stamp = std::move(*now); refreshed = true; }
    }
    return true;
}

// The record of the programs a group directory holds.
nlohmann::json read_record(const fs::path& file) {
    std::ifstream in(file);
    auto j = in ? nlohmann::json::parse(in, nullptr, false) : nlohmann::json{};
    return j.is_object() ? j : nlohmann::json::object();
}

void write_if_changed(const fs::path& file, const std::string& text) {
    std::error_code ec;
    {
        std::ifstream in(file, std::ios::binary);
        if (in && std::string{std::istreambuf_iterator<char>(in), {}} == text) return;
    }
    fs::create_directories(file.parent_path(), ec);
    const auto tmp = file.string() + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out << text;
    }
    fs::rename(tmp, file, ec);
}

// The packages one resolution scope holds by version, at their versions.
std::map<std::string, std::string> scope_pins(const PrepareState& state, std::string_view scope);

}  // namespace

// THE PROGRAM, ALSO WHERE ITS PACKAGE KEEPS IT. The graph compiles and runs it
// in its own directory; a copy beside the package's run record, under the name
// it had before the graph (`build.mcpp.bin`, `build.mcpp.exe` on Windows), is
// what a person or a test runs by hand with an environment of their choosing.
// Placed when absent or older than the compiled program, by a build.
static void place_program_copy(const PrepareState& state, std::size_t i, const fs::path& bin) {
    if (state.overrides.describes()) return;   // a planning pass writes nothing in the project
    const auto dest = build_program_dir(state, i)
        / ((mcpplibs::os::host() == mcpplibs::os::platform::windows) ? "build.mcpp.exe" : "build.mcpp.bin");
    std::error_code ec;
    const auto src = fs::last_write_time(bin, ec);
    if (ec) return;
    if (std::error_code dc; fs::last_write_time(dest, dc) == src && !dc) return;
    fs::create_directories(dest.parent_path(), ec);
    // A link where the file system allows one: the program is the host
    // group's binary, and a copy beside every record doubled each one (mcpp#874).
    fs::remove(dest, ec);
    fs::create_hard_link(bin, dest, ec);
    if (ec) ec = mcpp::libs::copy::file(bin, dest);
    if (!ec) fs::last_write_time(dest, src, ec);
    if (ec) mcpp::log::verbose("build-program", std::format(
        "cannot place {} beside its record: {}", path_text(dest), ec.message()));
}

std::filesystem::path build_program_dir(const PrepareState& state, std::size_t i) {
    if (i == 0) return state.workRoot / "target" / ".build-mcpp";
    auto const& pkg = state.packages[i];
    if (pkg.selectedMember || (state.isWorkspaceMemberPackage && state.isWorkspaceMemberPackage(i)))
        return pkg.root / "target" / ".build-mcpp";
    auto safe = pkg.manifest.package.name;
    for (auto& c : safe) if (c == '/' || c == '\\' || c == ':') c = '_';
    return state.workRoot / "target" / ".build-mcpp" / "deps"
        / (safe + "@" + pkg.manifest.package.version);
}

namespace {

// The file a program is compiled from: its package's, or the synthesised one,
// written where it has always been, beside the package's program cache: the
// file a project copies to its root to take it over.
fs::path program_main(const PrepareState& state, const Program& p) {
    return p.source.file.empty() ? build_program_dir(state, p.index) / "build.mcpp" : p.source.file;
}

void write_group(PrepareState& state, const fs::path& dir, const std::vector<Program>& programs,
                 const std::string& standard, const fs::path& enginePackage,
                 const HostToolchain& tc, const std::map<std::string, std::string>& pins) {
    std::string root = std::format(
        "# Written by mcpp {}: the build programs of {} (mcpp#797).\n"
        "# `mcpp build` here reproduces their compile; it is rewritten on every build.\n"
        "[workspace]\nmembers = [",
        mcpp::MCPP_VERSION, path_text(state.workRoot));
    for (std::size_t k = 0; k < programs.size(); ++k)
        root += (k ? ", " : "") + toml_string(programs[k].member);
    // The engine that wrote it is its floor: the workspace layer below is read
    // by 2026.10.10.1 and later.
    root += std::format("]\n\n[workspace.package]\nmcpp = \">={}\"\n", mcpp::MCPP_VERSION);
    root += "\n[workspace.profile.build-program]\nopt = 0\ndebug = false\n";
    if (tc.table) root += toolchain_table_text(*tc.table);
    if (!state.m->indices.empty()) {
        root += "\n[workspace.indices]\n";
        for (auto const& [name, idx] : state.m->indices) {
            std::vector<std::string> fields;
            // Where the project's manifest places it: a relative path is
            // relative to that manifest, and this one is written elsewhere. As
            // written, the build programs' graph looked for the index beside
            // itself and found no package of it (measured with mcpp#956).
            if (idx.is_local())
                fields.push_back("path = " + toml_string(path_text(
                    mcpp::config::resolve_project_index_path(*state.root, idx))));
            if (!idx.url.empty()) fields.push_back("url = " + toml_string(idx.url));
            if (!idx.rev.empty()) fields.push_back("rev = " + toml_string(idx.rev));
            if (!idx.tag.empty()) fields.push_back("tag = " + toml_string(idx.tag));
            if (!idx.branch.empty()) fields.push_back("branch = " + toml_string(idx.branch));
            if (!idx.artifact.empty()) fields.push_back("artifact = " + toml_string(idx.artifact));
            if (!idx.source.empty()) fields.push_back("source = " + toml_string(idx.source));
            std::string row;
            for (auto const& f : fields) row += (row.empty() ? "" : ", ") + f;
            root += std::format("{} = {{ {} }}\n", key(name.empty() ? "default" : name), row);
        }
    }
    // Where a payload comes from is the build root's statement (mcpp#755); the
    // packages of the build programs' graph declare payloads too, and are
    // provisioned by the sub-build under the same statement. A relative path
    // is relative to the manifest that wrote it.
    {
        std::map<std::string, std::string> rows;
        const mcpp::manifest::Manifest* stating[] = {state.m ? &*state.m : nullptr,
                                                     state.runtimeOwnerManifest};
        for (auto const* man : stating) {
            if (!man) continue;
            for (auto const& [k, o] : man->xlings.overrides) {
                if (rows.contains(k)) continue;
                using Kind = mcpp::manifest::XlingsOverride::Kind;
                auto value = o.value;
                if (fs::path v(value); (o.kind != Kind::Program || names_a_file_path(value))
                                           && v.is_relative())
                    value = path_text((man->sourcePath.parent_path() / v).lexically_normal());
                const bool isRoot = o.kind == Kind::Root
                    || (o.kind == Kind::Path && fs::is_directory(value));
                std::vector<std::string> fields;
                fields.push_back(std::format("{} = {}", isRoot ? "root" : "program", toml_string(value)));
                if (!o.version.empty()) fields.push_back("version = " + toml_string(o.version));
                std::string row;
                for (auto const& f : fields) row += (row.empty() ? "" : ", ") + f;
                rows.emplace(k, std::format("{} = {{ {} }}\n", toml_string(k), row));
            }
        }
        if (!rows.empty()) {
            root += "\n[workspace.xlings.overrides]\n";
            for (auto const& [k, row] : rows) root += row;
        }
    }
    write_if_changed(dir / "mcpp.toml", root);
    // What the sub-build is given, for a command run in this directory
    // (driver.cpp, `read_build_programs_marker`).
    {
        // A table is the manifest's, and is read there.
        std::string marker = std::format("toolchain={}\nprofile=build-program\nindex-store={}\n",
                                         tc.table ? std::string() : tc.spec, path_text(state.projectIndexRoot()));
        // The host graph's platform, when it has one: what `mcpp build` in this
        // directory compiles the programs for.
        if (!state.hostPlatformSel.none)
            marker += std::format("platform={}\ntarget={}\n{}", host_platform_choice(state),
                                  state.hostPlatformTarget,
                                  tc.platformPrebuilt ? "programs=platform\n" : "");
        for (auto const& [k, v] : pins) marker += std::format("pin={}={}\n", k, v);
        write_if_changed(dir / ".mcpp-build-programs", marker);
    }

    for (auto const& p : programs) {
        const auto memberDir = dir / p.member;
        const fs::path main = program_main(state, p);
        if (p.source.file.empty()) {
            std::error_code ec;
            fs::create_directories(main.parent_path(), ec);
            write_if_changed(main, p.source.synthesised);
        }
        std::string m = std::format(
            "# The build program of {} ({}).\n"
            "[package]\nname = {}\nversion = \"0.0.0\"\nstandard = {}\n\n"
            "[build]\nsources = []\n\n",
            qualified(manifest_of(state, p.index)), path_text(main), toml_string(p.member),
            toml_string(standard));
        std::map<std::string, std::vector<std::string>> tables;   // namespace -> lines
        // THE ENGINE INTERFACE ONLY WHERE SOMETHING IMPORTS IT. A module's
        // object is linked whether or not anything references it, and the
        // interface announces the directive protocol when the program starts:
        // a hand-written `printf` program that imports nothing must stay one,
        // whose unknown directives are warned about rather than refused.
        bool needsEngine = !p.source.synthesised.empty();
        if (!needsEngine) {
            std::ifstream in(p.source.file, std::ios::binary);
            needsEngine = imports_engine(std::string{std::istreambuf_iterator<char>(in), {}});
        }
        if (!needsEngine)
            for (auto d : program_closure(state, p.index))
                if (!build_plugin_units(state.packages[d].manifest, state.packages[d].root,
                                        program_features(state, d)).empty()) {
                    needsEngine = true;
                    break;
                }
        if (needsEngine)
            tables[std::string(engine::kNamespace)].push_back(
                std::format("{} = {{ path = {} }}", key(engine::kName), toml_string(path_text(enginePackage))));
        for (auto d : program_libraries(state, p.index)) {
            const auto line = dependency_line(state, d);
            tables[line.ns].push_back(std::format("{} = {{ {}, {} }}", key(line.name),
                                                  line.source, features_of(state, d)));
        }
        if (auto it = tables.find(""); it != tables.end()) {
            m += "[dependencies]\n";
            for (auto const& l : it->second) m += l + "\n";
            m += "\n";
        }
        for (auto const& [ns, lines] : tables) {
            if (ns.empty()) continue;
            m += std::format("[dependencies.{}]\n", key(ns));
            for (auto const& l : lines) m += l + "\n";
            m += "\n";
        }
        m += std::format("[targets.build-program]\nkind = \"bin\"\nmain = {}\n"
                         "windows_code_page = \"utf-8\"\n", toml_string(path_text(main)));
        write_if_changed(memberDir / "mcpp.toml", m);
    }
}

// The packages of this build that the build programs' graph shares, at the
// version one resolution scope holds: the target's for the empty scope, a
// build program's own otherwise (design 2026-11-19 §21 A2).
std::map<std::string, std::string> scope_pins(const PrepareState& state, std::string_view scope) {
    std::map<std::string, std::string> pins;
    for (auto const& [k, rec] : state.resolved) {
        if (k.scope != scope || rec.depIndex >= state.dep_cache_identities.size()) continue;
        auto const& ident = state.dep_cache_identities[rec.depIndex];
        if (ident.sourceKind != "version" || rec.version.empty()) continue;
        pins[k.ns.empty() ? k.shortName : k.ns + "." + k.shortName] = rec.version;
    }
    return pins;
}

// The packages two build programs of this build hold at different versions:
// the programs that disagree on one cannot share a graph, which takes each
// package at one version. The programs of the build proper are counted among
// themselves, so each finds the same group under `mcpp test`, whose
// development dependencies bring programs of their own (§21 A2).
std::set<std::string> contested_packages(const PrepareState& state, bool withDevelopment) {
    std::map<std::string, std::set<std::string>> versions;
    for (auto const& [k, rec] : state.resolved)
        if (!k.scope.empty() && !rec.version.empty() && rec.source == "version"
            && (withDevelopment || !rec.devOnly))
            versions[k.ns.empty() ? k.shortName : k.ns + "." + k.shortName].insert(rec.version);
    std::set<std::string> out;
    for (auto const& [name, vs] : versions)
        if (vs.size() > 1) out.insert(name);
    return out;
}

// A program only development dependencies reach: every record of its scope is.
static bool development_program(const PrepareState& state, std::string_view scope) {
    bool any = false;
    for (auto const& [k, rec] : state.resolved) {
        if (k.scope != scope) continue;
        if (!rec.devOnly) return false;
        any = true;
    }
    return any;
}

std::string program_scope_of(const PrepareState& state, std::size_t i) {
    if (i == 0) return root_program_scope(state);
    for (auto const& [k, rec] : state.resolved)
        if (rec.depIndex + 1 == i)
            return program_scope(std::format("{}{}{}@{}", k.ns, k.ns.empty() ? "" : ".", k.shortName,
                                             rec.source == "version" ? rec.version : rec.source));
    return {};
}

// A program the sub-build linked, and the files its own unit's compile read
// outside the sub-build's directory (unit_reads: the deps log and the scan's
// depfile, as for any unit).
struct BuiltProgram {
    fs::path              binary;
    std::vector<fs::path> reads;
};

// Build the group's programs `goals`: one sub-build, one ninja.
std::expected<std::map<std::string, BuiltProgram>, std::string>
build_group(PrepareState& state, const fs::path& dir, const std::vector<Program>& all,
            const std::vector<const Program*>& goals, const HostToolchain& tc,
            const std::map<std::string, std::string>& pins) {
    // The graph `mcpp emit build-database` describes, beside the one it builds.
    auto describe = [&](const BuildContext& ctx) {
        if (!state.overrides.describes()) return;
        BuildProgramGraph g;
        g.ctx = std::make_shared<const BuildContext>(ctx);
        g.dir = dir;
        for (auto const& p : all) g.programOf[p.member] = qualified(manifest_of(state, p.index));
        state.buildProgramGraphs.push_back(std::move(g));
    };
    BuildOverrides sub;
    sub.project_root = dir;
    sub.work_dir     = dir;
    sub.target_triple = "";
    sub.host_target  = true;
    sub.toolchain    = tc.table ? std::string() : tc.spec;
    // Under a host platform: the platform's target of this architecture, and
    // its toolchain by the platform's own pin.
    if (!tc.platform.empty()) {
        sub.target_triple   = tc.platformTarget;
        sub.host_target     = false;
        sub.toolchain       = "";
        sub.platform_choice = tc.platform;
        sub.programs_under_platform = tc.platformPrebuilt;
    }
    sub.profile      = "build-program";
    sub.cache_mode   = state.overrides.cache_mode;
    sub.strict       = state.overrides.strict;
    sub.tool_depth   = state.overrides.tool_depth + 1;
    sub.tool_chain_sources = state.overrides.tool_chain_sources;
    sub.own_roots    = state.overrides.own_roots;
    sub.own_roots.push_back(state.workRoot);
    sub.tool_chain   = state.overrides.tool_chain.empty()
        ? std::string("root → build programs")
        : state.overrides.tool_chain + " → build programs";
    sub.inherited_runtime_selection =
        std::make_shared<const mcpp::provider::runtime::RuntimeSelection>(state.runtimeSelection);
    sub.inherited_runtime_binding =
        std::make_shared<const mcpp::runtime::RuntimeBinding>(state.runtimeBindingSnapshot);
    sub.resolution_pins = pins;
    sub.build_program_graph = true;
    sub.host_programs_root = host_root(state);
    sub.project_index_root = state.projectIndexRoot();
    sub.inherited_lock = state.lockReadPath.empty() ? state.overrides.inherited_lock : state.lockReadPath;
    for (auto const& p : all) sub.workspace_members.push_back(p.member);

    auto reproduce = [&] {
        return std::format("\n  the build programs' workspace: {}\n"
                           "  re-run it directly:  cd {} && mcpp build\n"
                           "  (MCPP_TOOL_BUILD_VERBOSE=1 shows the inner build's output unfiltered)",
                           path_text(dir), path_text(dir));
    };
    if (state.overrides.tool_depth >= mcpp::build::tool_store::kMaxDepth)
        return std::unexpected(std::format(
            "build programs nested more than {} levels deep — a build program's library "
            "is its own build program's library.\n  chain: {}",
            mcpp::build::tool_store::kMaxDepth, sub.tool_chain));

    mcpp::log::ScopedTimer timer("host-graph", std::format("build programs in {}", path_text(dir)));
    // THE SUB-BUILD SAYS NOTHING ON THE TERMINAL. Its toolchain, its members
    // and its compiles are the build programs' line ("build.mcpp <pkg>
    // compiled · ran"); what it would narrate is in the log, and a failure
    // comes back as this function's error.
    struct Quiet {
        bool prev = mcpp::ui::is_quiet();
        Quiet() { mcpp::ui::set_quiet(true); }
        ~Quiet() { mcpp::ui::set_quiet(prev); }
    } quiet;
    auto ctx = prepare_build(/*print_fingerprint=*/false, /*includeDevDeps=*/false, {}, sub);
    if (!ctx) {
        // THE MESSAGE NAMES THE USER'S OBJECTS (design 2026-11-27 §10, G5): the
        // build programs it is for, and, for a refusal about the toolchain, the
        // statement of the main project that chose it. The sub-build's code is
        // kept for the outer refusal.
        const auto code = refusal::take_refused();
        refusal::record(code);
        std::string names;
        for (auto const& p : all)
            names += std::format("{}'{}'", names.empty() ? "" : ", ", qualified(manifest_of(state, p.index)));
        std::string toolchain;
        using C = refusal::Code;
        if (state.m && (code == C::LocalToolchain || code == C::TargetBase || code == C::ToolchainHasNoArchiver
                        || code == C::CompilerWithoutModules || code == C::StdModulePrecompile))
            if (const int line = state.m->toolchain.line_for(kCurrentPlatform); line > 0)
                toolchain = std::format("\n  the toolchain is the one {}:{} names ([toolchain])",
                                        path_text(state.m->sourcePath), line);
        return std::unexpected(std::format("build program{} {}: planning failed: {}{}{}",
                                           all.size() == 1 ? "" : "s", names, ctx.error(), toolchain,
                                           reproduce()));
    }
    timer.mark("planned");
    describe(*ctx);
    if (goals.empty()) return std::map<std::string, BuiltProgram>{};

    // THE RUNNER, under a host platform: the platform's, with its program
    // as that build located it (§6.1). A platform with none cannot run what
    // it built, which is said here rather than at the first program's run.
    // A system that starts images itself starts them with no runner.
    if (!tc.platform.empty()
        && !mcpp::toolchain::triple::starts_images_itself(mcpp::toolchain::triple::host_triple())) {
        auto const& pr = ctx->plan.platform.fields.runner;
        if (!pr.set || pr.cmd.empty())
            return std::unexpected(std::format(
                "the host graph's platform {} states no runner, so the build programs it "
                "builds cannot be run", ctx->plan.platform.display()));
        std::vector<std::string> argv = pr.cmd;
        if (auto it = ctx->plan.platform.tools.find(argv.front()); it != ctx->plan.platform.tools.end())
            argv.front() = it->second;
        state.hostPlatformRunner = std::move(argv);
        // The tools the host graph's build located, for the report of the
        // host configuration (`self env --host`).
        state.hostPlatform.tools = ctx->plan.platform.tools;
        state.hostPlatform.fields.runner = pr;
    }
    std::map<std::string, BuiltProgram> binaries;
    std::vector<std::string> ninjaGoals;
    for (auto const& lu : ctx->plan.linkUnits) {
        if (lu.kind != mcpp::build::LinkUnit::Binary || lu.targetName != "build-program") continue;
        for (auto const* g : goals)
            if (lu.memberOf == g->member) {
                binaries[g->member].binary = ctx->plan.outputDir / lu.output;
                ninjaGoals.push_back(lu.output.generic_string());
            }
    }
    for (auto const* g : goals)
        if (!binaries.contains(g->member)) {
            std::string planned;
            for (auto const& lu : ctx->plan.linkUnits)
                planned += std::format("{}{}:{}", planned.empty() ? "" : ", ",
                                       lu.memberOf.empty() ? lu.package : lu.memberOf,
                                       lu.targetName);
            return std::unexpected(std::format(
                "the build programs' plan has no program for '{}' (member {}; planned: {}){}",
                qualified(manifest_of(state, g->index)), g->member,
                planned.empty() ? std::string("nothing") : planned, reproduce()));
        }

    auto be = mcpp::build::make_ninja_backend();
    mcpp::build::BuildOptions bopt;
    bopt.ninjaTargets = ninjaGoals;
    bopt.report = mcpp::build::BuildOptions::Report::Caller;
    // A build program's inner build is filtered whatever the command's
    // verbosity: its lines are the program's, not the user's build.
    bopt.verbose = mcpp::invocation::get("MCPP_TOOL_BUILD_VERBOSE").value_or("0") != "0";
    auto br = be->build(ctx->plan, bopt);
    timer.mark("built");
    // What an index package and the engine interface compiled to is kept in
    // the global dependency cache, as for any build (`--cache` decides).
    if (br && br->exitCode == 0) mcpp::build::populate_dependency_cache(*ctx);
    if (!br || br->exitCode != 0) {
        std::string who;
        for (auto const* g : goals)
            who += (who.empty() ? "" : ", ") + qualified(manifest_of(state, g->index));
        const auto diag = br ? std::string{} : br.error().diagnosticOutput;
        const auto msg  = br ? std::format("exit {}", br->exitCode) : br.error().message;
        return std::unexpected(std::format("build.mcpp of {} failed to compile ({}){}\n{}",
                                           who, msg, reproduce(), diag));
    }
    // A program's member has one unit of its own, the program; what the
    // sub-build wrote itself is its output, not an input.
    const auto deps = mcpp::build::unit_reads::ninja_deps(ctx->plan.outputDir / ".ninja_deps");
    for (auto const* g : goals) {
        const auto main = program_main(state, *g).lexically_normal();
        auto cu = std::ranges::find_if(ctx->plan.compileUnits, [&](const CompileUnit& u) {
            return u.source.lexically_normal() == main;
        });
        if (cu == ctx->plan.compileUnits.end()) continue;
        auto& reads = binaries[g->member].reads;
        for (auto const& f : mcpp::build::unit_reads::reads_of(ctx->plan.outputDir, cu->object, cu->source, deps).value_or({}))
            if (f != main && !path_is_under_any(f, {dir, ctx->plan.outputDir})) reads.push_back(f);
    }
    return binaries;
}

// ── Build plugins (mcpp#797, SPEC-007 P1-P5) ──────────────────────────────
//
// A unit that imports the engine interface (`mcpp.core`, or `mcpp`) is a
// build-plugin unit: the interface exists only in the build-program
// configuration. Nothing declares it; the import is the fact.

bool imports_engine(std::string_view text) {
    for (auto const& m : mcpp::pm::imported_module_names(text))
        if (m == "mcpp" || m == "mcpp.core") return true;
    return false;
}

std::vector<fs::path> build_plugin_units(const mcpp::manifest::Manifest& m, const fs::path& root,
                                         const std::vector<std::string>& features) {
    std::set<fs::path> files;
    for (auto const& f : mcpp::modgraph::package_source_files(root, m)) files.insert(f);
    for (auto const& f : features)
        if (auto it = m.buildConfig.featureSources.find(f); it != m.buildConfig.featureSources.end())
            for (auto const& g : it->second)
                for (auto const& file : mcpp::modgraph::expand_glob(root, g)) files.insert(file);
    std::vector<fs::path> units;
    bool declaresEngine = false;
    for (auto const& file : files) {
        std::ifstream in(file, std::ios::binary);
        const std::string text{std::istreambuf_iterator<char>(in), {}};
        for (auto const& d : mcpp::pm::declared_module_roots(text))
            if (d == "mcpp" || d == "mcpp.core") declaresEngine = true;
        if (imports_engine(text)) units.push_back(file);
    }
    // A package that is itself named `mcpp` provides that module; its units
    // import their own package.
    if (declaresEngine) units.clear();
    return units;
}

}  // namespace

// P3: a package whose LIBRARY has build-plugin units, built as the root of a
// build (`mcpp build`, `mcpp test`, a selected member), is planned in the
// build-program configuration: for this machine, with the engine interface a
// dependency of it. The library's own `[dependencies]` are then build-program
// instances, which is what a plugin built on other plugins needs.
std::expected<void, std::string>
configure_build_plugin_root(PrepareState& state, mcpp::manifest::Manifest& m,
                            const fs::path& root, const std::vector<std::string>& features) {
    if (state.overrides.build_program_graph) return {};
    if (!mcpp::manifest::has_lib_target(m)) return {};
    const auto units = build_plugin_units(m, root, features);
    if (units.empty()) return {};
    const auto who = qualified(m);
    if (!state.overrides.target_triple.empty()) {
        const auto want = mcpp::toolchain::triple::parse(state.overrides.target_triple);
        const auto host = mcpp::toolchain::triple::host_triple();
        if (!want || want->arch != host.arch || want->os != host.os)
            return std::unexpected(std::format(
                "'{}' is a build plugin: '{}' imports mcpp.core, which exists only in a build\n"
                "       program, and a build program runs on the machine doing the build. It is\n"
                "       built for this machine; --target {} cannot apply to it.",
                who, path_text(units.front()), state.overrides.target_triple));
    }
    auto engineDir = engine::ensure_package();
    if (!engineDir) return std::unexpected(engineDir.error());
    const std::string key = std::format("{}.{}", engine::kNamespace, engine::kName);
    if (!m.dependencies.contains(key)) {
        mcpp::manifest::DependencySpec spec;
        spec.namespace_ = std::string(engine::kNamespace);
        spec.shortName  = std::string(engine::kName);
        spec.path       = path_text(*engineDir);
        spec.declaredIn = "[dependencies]";
        spec.candidates = {{.namespace_ = spec.namespace_, .shortName = spec.shortName}};
        m.dependencies.emplace(key, std::move(spec));
    }
    state.buildPluginRoots.insert(path_text(root));
    mcpp::log::info("build-program", std::format(
        "{}: a build plugin ({} imports mcpp.core); planned in the build-program configuration",
        who, path_text(units.front())));
    mcpp::ui::status("Configuration", std::format("build-program (host {}) for {}",
                                                  mcpp::toolchain::triple::host_triple().str(), who));
    return {};
}

// P1, P4: a build-plugin unit in a target instance. Called after the scan.
std::expected<void, std::string> refuse_plugin_units_in_target(PrepareState& state) {
    if (state.overrides.build_program_graph) return {};
    bool engineInGraph = false;
    for (auto const& pkg : state.packages)
        if (engine::is_engine_package(pkg.root)) engineInGraph = true;
    if (engineInGraph) return {};
    for (auto const& u : state.scan.graph.units) {
        bool importsEngine = false;
        for (auto const& req : u.requires_)
            if (req.logicalName == "mcpp" || req.logicalName == "mcpp.core") importsEngine = true;
        if (!importsEngine) continue;
        std::size_t p = state.packages.size();
        for (std::size_t i = 0; i < state.packages.size(); ++i)
            if (qualified(state.packages[i].manifest) == u.packageName) { p = i; break; }
        if (p == state.packages.size()) continue;
        refusal::record(refusal::Code::HostModuleMissing);
        if (p == 0 || state.packages[p].selectedMember)
            return std::unexpected(std::format(
                "{}: imports mcpp.core, the engine interface, which exists only in a build\n"
                "       program. A project's build program is its `build.mcpp`; a library that\n"
                "       other build programs import is a build plugin, built as such when its\n"
                "       library imports mcpp.core (this unit belongs to a program target).",
                path_text(u.path)));
        // The chain of ordinary edges that brought it into the target.
        std::vector<std::size_t> parent(state.packages.size(), state.packages.size());
        std::vector<std::size_t> work{0};
        std::vector<bool> seen(state.packages.size(), false);
        seen[0] = true;
        while (!work.empty()) {
            const auto c = work.back();
            work.pop_back();
            for (auto const& e : state.dependencyEdges)
                if (e.consumerPackageIndex == c && !e.buildTable
                    && e.matches_mutex_instance(MutexGroupInstance::Target)
                    && e.dependencyPackageIndex < seen.size() && !seen[e.dependencyPackageIndex]) {
                    seen[e.dependencyPackageIndex] = true;
                    parent[e.dependencyPackageIndex] = c;
                    work.push_back(e.dependencyPackageIndex);
                }
        }
        std::string chain = qualified(state.packages[p].manifest);
        for (auto q = parent[p]; q < state.packages.size(); q = parent[q])
            chain = qualified(manifest_of(state, q)) + " → " + chain;
        const auto consumer = parent[p] < state.packages.size()
            ? qualified(manifest_of(state, parent[p])) : std::string("the project");
        return std::unexpected(std::format(
            "'{}' is a build plugin: {} imports mcpp.core, which exists only in a build program,\n"
            "       and it reaches this target through [dependencies]: {}\n"
            "       A build plugin serves the build program. In {}, write it in\n"
            "       [build-dependencies] instead of [dependencies].",
            qualified(state.packages[p].manifest), path_text(u.path), chain, consumer));
    }
    return {};
}

namespace {

// Of the files a program's compile read, those no package identity covers. A
// file of the home (the store: the toolchain, an index package, a git
// checkout, the engine's interface) or of a library of the program's closure
// is named by that package's identity already. A link of the package that leads
// out of its directory is not followed by that identity, and the file read
// through it is one of these.
std::vector<fs::path> uncovered_reads(PrepareState& state, std::size_t i,
                                      const std::vector<fs::path>& reads) {
    std::vector<fs::path> roots = state.storeRoots;
    roots.push_back(mcpp::home::root());
    std::vector<fs::path> packages;
    for (auto d : program_closure(state, i)) packages.push_back(state.packages[d].root);
    std::vector<fs::path> out;
    for (auto const& f : reads)
        if (!path_is_under_any(f, roots)
            && std::ranges::none_of(packages, [&](const fs::path& p) { return mcpp::libs::path_identity::within(f, p); }))
            out.push_back(f);
    return out;
}

// What a program's compile read outside its package (§3.4): the build reads
// a file of this machine, and the package's archive does not carry it.
void notice_outside_reads(PrepareState& state, std::size_t i, const std::vector<fs::path>& reads) {
    std::vector<std::string> outside;
    for (auto const& f : reads)
        if (!path_is_under_any(f, {state.packages[i].root})) outside.push_back(path_text(f));
    if (outside.empty()) return;
    const auto who = qualified(manifest_of(state, i));
    mcpp::diag::notice(
        mcpp::diag::Severity::Warning, "build-program/reads-outside", who, outside,
        [&](std::string_view files) {
            return std::format("build.mcpp of `{}` reads files outside its package: {}; the build "
                               "depends on this machine, and the package's archive does not carry them",
                               who, files);
        },
        state.editablePackage(i)
            ? "move them into the package, or into a path package listed in [build-dependencies] "
              "(docs/30, \"Headers or modules\")"
            : "report it to the package's maintainers");
}

// The identifiers of `line` that are macros a compiler defines for a system.
void add_system_macros(std::string_view line, std::set<std::string>& out) {
    const auto word = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_'; };
    for (std::size_t at = 0; at < line.size();) {
        std::size_t end = at;
        while (end < line.size() && word(line[end])) ++end;
        const auto name = line.substr(at, end - at);
        if (name == "__linux__" || name == "_WIN32" || name == "__APPLE__") out.emplace(name);
        at = end + 1;
    }
}

// A PROGRAM THAT RUNS AS AN IMAGE IS NOT A PROGRAM OF THIS MACHINE'S SYSTEM: a conditional on a system macro answers
// for the form it was compiled in (design 2027-01-01 §7.6). Its own source is asked, each conditional directive.
void notice_system_macros(PrepareState& state, std::size_t i, const ProgramSource& src) {
    if (src.file.empty()) return;
    std::ifstream in(src.file, std::ios::binary);
    std::set<std::string> macros;
    for (std::string line; std::getline(in, line);) {
        auto at = line.find_first_not_of(" \t");
        if (at == std::string::npos || line[at] != '#') continue;
        at = line.find_first_not_of(" \t", at + 1);
        if (at == std::string::npos) continue;
        const auto directive = std::string_view(line).substr(at);
        if (directive.starts_with("if") || directive.starts_with("elif")) add_system_macros(directive, macros);
    }
    if (macros.empty()) return;
    const auto who = qualified(manifest_of(state, i));
    mcpp::diag::notice(
        mcpp::diag::Severity::Warning, "build-program/system-macro", who,
        std::vector<std::string>(macros.begin(), macros.end()),
        [&](std::string_view names) {
            return std::format("build.mcpp of `{}` branches on {} and runs as an image: the macro says what form the "
                               "program was compiled in, not which machine it runs on", who, names);
        },
        state.editablePackage(i) ? "ask `mcpp::host()` (docs/30, \"A build program that runs as an image\")"
                                 : "report it to the package's maintainers");
}

// The headers the programs of the project include (§3.3), by usage: one note
// for each usage, naming the packages that have it.
struct HeaderUsage {
    std::vector<std::string> system, local;   // the packages
};

void collect_header_usage(PrepareState& state, std::size_t i, const ProgramSource& src,
                          HeaderUsage& usage) {
    if (!state.editablePackage(i) || src.file.empty()) return;
    std::ifstream in(src.file, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    bool system = false, local = false;
    for (auto const& h : mcpp::pm::included_headers(text)) (h.front() == '<' ? system : local) = true;
    const auto who = qualified(manifest_of(state, i));
    if (system) usage.system.push_back(who);
    if (local) usage.local.push_back(who);
}

void notice_header_usage(const HeaderUsage& usage) {
    constexpr std::string_view kDocs = "docs/30, \"Headers or modules\"";
    mcpp::diag::notice(
        mcpp::diag::Severity::Note, "build-program/includes-header", "system", usage.system,
        [](std::string_view who) {
            return std::format("build.mcpp of {} includes standard or system headers; this works, "
                               "and the recommended form imports them", who);
        },
        std::format("`import std;` ({})", kDocs));
    mcpp::diag::notice(
        mcpp::diag::Severity::Note, "build-program/includes-header", "package", usage.local,
        [](std::string_view who) {
            return std::format("build.mcpp of {} includes headers of a package; this works, and the "
                               "recommended form imports them", who);
        },
        std::format("a module of a path package listed in [build-dependencies] ({})", kDocs));
}

// Compiles `these` of a group's `programs`, in the graph that holds all of them, and records each.
std::expected<void, std::string>
compile_programs(PrepareState& state, const fs::path& dir, const std::vector<Program>& programs,
                 const std::vector<const Program*>& these, const std::string& standard, const fs::path& enginePackage,
                 const HostToolchain& tc, const std::map<std::string, std::string>& pins, nlohmann::json& record) {
    for (auto const* p : these) {
        warn_reserved_prefixes(state, p->index);
        if (auto r = check_module_collisions(state, p->index); !r)
            return std::unexpected(r.error());
        if (auto r = check_program_imports(state, p->index, p->source); !r)
            return std::unexpected(r.error());
    }

    write_group(state, dir, programs, standard, enginePackage, tc, pins);
    const auto began = std::chrono::steady_clock::now();
    for (auto const* p : these)
        mcpp::build::progress::program_compiling(qualified(manifest_of(state, p->index)),
                                                 p->index == 0 || state.packages[p->index].selectedMember);
    auto built = build_group(state, dir, programs, these, tc, pins);
    if (!built) return std::unexpected(built.error());
    const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - began);
    for (auto const* p : these) {
        const auto& made = built->at(p->member);
        const auto bin = made.binary;
        // A file gone since the compile keeps an empty stamp: the next
        // build finds it changed and compiles again.
        std::vector<ProgramRead> reads;
        const auto uncovered = uncovered_reads(state, p->index, made.reads);
        for (auto const& f : uncovered)
            reads.push_back({f, mcpp::build::unit_cache::stamp_of(f).value_or(mcpp::build::unit_cache::Stamp{})});
        notice_outside_reads(state, p->index, uncovered);
        if (!state.hostPlatformRunner.empty()) notice_system_macros(state, p->index, p->source);
        state.buildProgramBinaries[p->index] = {bin, observed_identity(p->identity, reads), took,
                                                state.hostPlatformRunner, uncovered};
        place_program_copy(state, p->index, bin);
        nlohmann::json row;
        row["identity"] = p->identity;
        row["reads"]    = reads_json(reads);
        row["binary"]   = path_text(bin);
        if (!state.hostPlatformRunner.empty()) row["runner"] = state.hostPlatformRunner;
        row["package"]  = qualified(manifest_of(state, p->index));
        row["source"]   = p->source.file.empty() ? std::string("synthesised")
                                                 : path_text(p->source.file);
        std::vector<std::string> libs;
        for (auto d : program_libraries(state, p->index))
            libs.push_back(qualified(state.packages[d].manifest));
        row["libraries"] = libs;
        record[p->member] = std::move(row);
    }
    write_if_changed(dir / "programs.json", record.dump(2) + "\n");
    return {};
}

}  // namespace

std::expected<void, std::string>
ensure_build_programs(PrepareState& state, const std::vector<std::size_t>& packages) {
    std::vector<std::size_t> wanted;
    for (auto i : packages)
        if (!state.buildProgramBinaries.contains(i) && program_source(state, i).exists())
            wanted.push_back(i);
    if (wanted.empty()) return {};

    auto tc = host_toolchain(state);
    if (!tc) return std::unexpected(tc.error());
    auto enginePackage = engine::ensure_package();
    if (!enginePackage) return std::unexpected(enginePackage.error());

    // One group per standard: a BMI is used only by a compile that agrees on
    // it. Within a standard, one group per set of versions of the packages the
    // programs disagree on (§21 A2): a graph takes each package at one
    // version. Named by those versions, a program finds its group again
    // whichever programs a command builds with it; with no disagreement the
    // group is the standard's alone, as before programs resolved apart.
    const auto contestedInBuild = contested_packages(state, /*withDevelopment=*/false);
    const auto contestedInAll = contested_packages(state, /*withDevelopment=*/true);
    const auto targetPins = scope_pins(state, "");
    std::map<std::pair<std::string, std::string>, std::vector<Program>> groups;
    for (auto i : wanted) {
        Program p;
        p.index = i;
        p.source = program_source(state, i);
        p.member = member_name(state, i);
        p.identity = program_identity(state, i, p.source, *tc);
        const auto scope = program_scope_of(state, i);
        p.pins = scope_pins(state, scope);
        const auto& contested = development_program(state, scope) ? contestedInAll : contestedInBuild;
        const auto standard = standard_of(state, i);
        std::string versions;
        for (auto const& [name, version] : p.pins)
            if (contested.contains(name)) versions += std::format("{}={}\n", name, version);
        p.group = mcpp::toolchain::hash_string(
            std::format("{}|{}|{}", tc->identity, standard, mcpp::MCPP_VERSION)).substr(0, 12);
        if (!versions.empty()) p.group += "-" + mcpp::toolchain::hash_string(versions).substr(0, 12);
        groups[{standard, versions}].push_back(std::move(p));
    }

    for (auto& [groupKey, programs] : groups) {
        auto const& standard = groupKey.first;
        // The versions the group's graph takes: its programs' own, which agree
        // where they meet, and the target's for a package none of them holds.
        auto pins = targetPins;
        for (auto const& p : programs)
            for (auto const& [name, version] : p.pins) pins[name] = version;
        // A group the build programs' graph needs is its sibling, named by its
        // depth: the group that asked holds its own directory's lock while it
        // builds.
        const auto dir = host_root(state) / (state.overrides.build_program_graph
            ? std::format("{}.{}", programs.front().group, state.overrides.tool_depth)
            : programs.front().group);
        state.usedHostGroups.insert(programs.front().group);
        std::error_code ec;
        fs::create_directories(dir, ec);
        // Two configuration groups of one command may share a host toolchain
        // and a standard: one builds, the other waits and finds it built.
        auto lock = mcpp::home::FileLock::acquire(dir, ".lock",
            {.resource = std::format("the build programs of {}", path_text(dir)), .doing = "building build programs"});
        if (!lock) return std::unexpected(mcpp::build::dirlock::refused(lock.error()));

        auto record = read_record(dir / "programs.json");
        bool recordChanged = false;
        std::vector<const Program*> stale;
        // What the project is told of its programs (§3.3, §3.4), judged on every
        // plan: a `once` notice says nothing again, and `--verbose` shows it.
        HeaderUsage headers;
        for (auto const& p : programs) collect_header_usage(state, p.index, p.source, headers);
        for (auto const& p : programs) {
            auto it = record.find(p.member);
            // A program under its name with nothing in it was linked while the machine stopped (mcpp#1132).
            bool current = it != record.end() && it->is_object()
                && it->value("identity", std::string{}) == p.identity
                && mcpp::libs::entry_sizes::damaged(dir, std::vector{it->value("binary", std::string{})}).empty();
            // AND WHAT ITS COMPILE READ (§3.2): a header the program includes
            // is no package's, so the prediction above cannot name it.
            auto reads = current ? reads_of_row(*it) : std::nullopt;
            if (current) {
                bool refreshed = false;
                current = reads && reads_unchanged(*reads, refreshed);
                if (current && refreshed) {
                    (*it)["reads"] = reads_json(*reads);
                    recordChanged = true;
                }
            }
            if (current) {
                place_program_copy(state, p.index, fs::path(it->value("binary", std::string{})));
                std::vector<std::string> runner;
                if (it->contains("runner") && (*it)["runner"].is_array())
                    runner = (*it)["runner"].get<std::vector<std::string>>();
                // A program built under the host platform by an earlier run:
                // its runner as that run located it, for the report.
                if (!runner.empty() && state.hostPlatformRunner.empty()) {
                    state.hostPlatformRunner = runner;
                    auto const& cmd = state.hostPlatform.fields.runner.cmd;
                    if (!cmd.empty()) state.hostPlatform.tools[cmd.front()] = runner.front();
                }
                std::vector<fs::path> paths;
                for (auto const& r : *reads) paths.push_back(r.path);
                notice_outside_reads(state, p.index, paths);
                if (!runner.empty()) notice_system_macros(state, p.index, p.source);
                state.buildProgramBinaries[p.index] = {fs::path(it->value("binary", std::string{})),
                                                       observed_identity(p.identity, *reads), {},
                                                       std::move(runner), std::move(paths)};
                mcpp::log::verbose("build-program", std::format(
                    "{}: identity {} current", qualified(manifest_of(state, p.index)), p.identity));
                continue;
            }
            mcpp::log::verbose("build-program", std::format(
                "{}: identity {} -> {}{}, compiled", qualified(manifest_of(state, p.index)),
                it != record.end() && it->is_object() ? it->value("identity", std::string("none"))
                                                      : std::string("none"),
                p.identity,
                it != record.end() && it->is_object() && it->value("identity", std::string{}) == p.identity
                    ? " (a file its compile read changed)" : ""));
            stale.push_back(&p);
        }
        if (recordChanged && stale.empty()) write_if_changed(dir / "programs.json", record.dump(2) + "\n");
        if (stale.empty()) {
            notice_header_usage(headers);
            // Described, not built: `mcpp emit build-database` lists the graph
            // of programs that are current too.
            if (state.overrides.describes()) {
                write_group(state, dir, programs, standard, *enginePackage, *tc, pins);
                if (auto r = build_group(state, dir, programs, {}, *tc, pins); !r)
                    mcpp::log::verbose("host-graph", r.error());
            }
            continue;
        }
        auto compile = [&](const std::vector<const Program*>& these) {
            return compile_programs(state, dir, programs, these, standard, *enginePackage, *tc, pins, record);
        };
        if (auto r = compile(stale); !r) return r;
        notice_header_usage(headers);
        // A PROGRAM FOUND STANDING MAY BE GONE WITH THE DIRECTORY (mcpp#1136). Which stand is asked before these are
        // built, and the build that finds its base changed, or that the machine stopped under its last, empties the
        // directory all of them are in: the ones it took are compiled now, in the directory as it is left.
        std::vector<const Program*> gone;
        for (auto const& p : programs)
            if (!std::ranges::contains(stale, &p) && !fs::exists(state.buildProgramBinaries.at(p.index).path, ec)) gone.push_back(&p);
        if (gone.empty()) continue;
        if (auto r = compile(gone); !r) return r;
    }
    return {};
}

std::expected<BuildProgramBinary, std::string>
build_program_binary(PrepareState& state, std::size_t i) {
    if (auto it = state.buildProgramBinaries.find(i); it != state.buildProgramBinaries.end())
        return it->second;
    if (auto r = ensure_build_programs(state, {i}); !r) return std::unexpected(r.error());
    if (auto it = state.buildProgramBinaries.find(i); it != state.buildProgramBinaries.end())
        return it->second;
    return BuildProgramBinary{};
}

}  // namespace mcpp::build
