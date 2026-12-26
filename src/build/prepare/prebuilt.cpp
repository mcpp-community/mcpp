// prebuilt.cpp -- a dependency taken prebuilt (SPEC-014 §4.11, SPEC-004 `try-prebuilt`).
//
// The graph is resolved from the descriptions of the sources, as it is without the key: the lock file,
// the features and the versions are those of a build from source. Then, for a package the project asks
// `try-prebuilt` of and whose index entry names a prebuilt package (`mcpp_prebuilt`), that package's
// files are fetched, checked against what this build resolved, and taken in place of the sources.
//
// TWO STEPS, because the answers come at two times. Which package can stand for which source is a matter
// of the graph alone, and is settled while the graph is walked: a package used by the interface of its
// images brings a library that opens them (image_interface.cpp). Whether a library of the target's own
// form serves this build is a matter of the toolchain, which is resolved after the graph.
//
// A project without the key reads nothing here.

module mcpp.build.prepare;
import :state;

import std;
import mcpp.build.plan;
import mcpp.build.prepare_inputs;
import mcpp.config;
import mcpp.effects;
import mcpp.fetcher.progress;
import mcpp.manifest;
import mcpp.modgraph.graph;
import mcpp.modgraph.scanner;
import mcpp.pack.library;
import mcpp.pack.prebuilt;
import mcpp.pm.dep_spec;
import mcpp.pm.index_spec;
import mcpp.pm.package_fetcher;
import mcpp.provider;
import mcpp.toolchain.apple_sdk;
import mcpp.toolchain.model;
import mcpp.toolchain.platform;
import mcpp.toolchain.triple;
import mcpp.ui;

namespace mcpp::build {

namespace {

namespace fs = std::filesystem;
using mcpp::manifest::Distribution;
using mcpp::manifest::Manifest;
using mcpp::toolchain::triple::Triple;

// `try-prebuilt` as the project's own manifests write it, by package index.
std::map<std::size_t, bool> written(const PrepareState& state) {
    std::map<std::size_t, bool> out;
    for (std::size_t c = 0; c < state.packages.size(); ++c) {
        if (c != 0 && !state.packages[c].selectedMember) continue;
        auto const& m = state.packages[c].manifest;
        for (auto const* table : { &m.dependencies, &m.devDependencies })
            for (auto const& [_, spec] : *table) {
                if (!spec.tryPrebuilt) continue;
                for (auto const& e : state.dependencyEdges)
                    if (e.consumerPackageIndex == c && !e.buildTable && e.dependencyPackageIndex > 0
                        && asks_for(spec, state.packages[e.dependencyPackageIndex].manifest)) {
                        auto [at, anew] = out.emplace(e.dependencyPackageIndex, *spec.tryPrebuilt);
                        if (!anew) at->second = at->second || *spec.tryPrebuilt;
                    }
            }
    }
    return out;
}

// The packages the key covers, each with the package the project wrote it on: that one and those it
// depends on. A value written on one of them is its own.
std::map<std::size_t, std::size_t> covered(const PrepareState& state) {
    const auto stated = written(state);
    std::map<std::size_t, std::size_t> out;
    for (auto const& [from, on] : stated) {
        if (!on) continue;
        out.insert_or_assign(from, from);
        std::set<std::size_t> seen{from};
        std::vector<std::size_t> work{from};
        while (!work.empty()) {
            const auto p = work.back();
            work.pop_back();
            for (auto const& e : state.dependencyEdges) {
                const auto d = e.dependencyPackageIndex;
                if (e.consumerPackageIndex != p || e.buildTable || e.devTable || d == 0 || !seen.insert(d).second) continue;
                work.push_back(d);
                if (!stated.contains(d)) out.emplace(d, from);
            }
        }
    }
    return out;
}

// The index coordinate package `i` was resolved at; none for a `path` or `git` package.
struct Coordinate { std::string ns, name, version; };

std::optional<Coordinate> coordinate_of(const PrepareState& state, std::size_t i) {
    for (auto const& [key, record] : state.resolved)
        if (record.depIndex + 1 == i && i - 1 < state.dep_cache_identities.size()
            && state.dep_cache_identities[i - 1].sourceKind == "version")
            return Coordinate{key.ns, key.shortName, record.version};
    return std::nullopt;
}

// The system whose package a build for `t` takes: empty for this machine's. A target that names no
// system of its own (openkal, a bare machine, the web) takes this machine's: its libraries are the same
// in every system's archive.
std::string other_system(const Triple& t) {
    const auto host = mcpp::toolchain::triple::host_triple();
    const auto system = mcpp::toolchain::platform::xpkg_platform_key_for(t.os);
    if (!system || (t.os == host.os && t.arch == host.arch)) return {};
    // As xlings spells it (`--system`): `arm64` for aarch64 outside its ELF system.
    const bool arm64 = t.arch == "aarch64" && t.object_format() != mcpp::toolchain::triple::ObjectFormat::Elf;
    return std::format("{}-{}", *system, arm64 ? std::string_view("arm64") : std::string_view(t.arch));
}

std::string first_line(std::string_view text) {
    return std::string(text.substr(0, text.find('\n')));
}

// The files of the package `ref` for this build's system, in the store; nothing of it is registered in
// an environment. A package that is there is not fetched again.
//
// For this machine the provider is asked what it holds, and installs only what it cannot use. Of another
// system it answers one question, a fetch, which keeps a complete payload of the index's packaging, places
// one that is not, and waits for one being placed: a directory there says nothing by itself.
std::expected<fs::path, std::string> files_of(PrepareState& state, const std::string& ref) {
    auto cfg = state.get_cfg(true);
    if (!cfg) return std::unexpected(cfg.error());
    const auto system = other_system(target_of(state));
    mcpp::pm::Fetcher fetcher(**cfg);
    fetcher.take_by_path(system);
    mcpp::fetcher::InstallProgressHandler progress;
    // Offline, nothing is asked without a directory of archives; with one the provider takes them from there.
    const bool nothingToAsk = mcpp::effects::install_sources() == mcpp::effects::InstallSources::None;
    const auto offline = [&] { return std::format("offline, and {} is not in the store", ref); };
    const auto failed = [&](std::string_view why) {
        return std::format("{} could not be fetched: {}", ref, first_line(why));
    };
    if (system.empty()) {
        auto payload = fetcher.resolve_xpkg_path(ref, mcpp::pm::PayloadIntent::Use, &progress);
        if (payload) return payload->root;
        return std::unexpected(nothingToAsk ? offline() : failed(payload.error().message));
    }
    // Another system's package lies in the provider's home of that system.
    auto there = mcpp::config::make_xlings_env(**cfg);
    there.home = there.home / "systems" / system;
    // What is there and not marked as the rest of an install that did not finish: all that can be told
    // where nothing may be asked.
    const auto kept = [&]() -> std::optional<fs::path> {
        const auto dir = mcpp::provider::open(there)->payload(mcpp::provider::parse_ref(ref));
        std::error_code ec;
        if (!dir.empty() && fs::exists(dir / "mcpp.toml", ec) && !mcpp::provider::install_failed(dir)) return dir;
        return std::nullopt;
    };
    if (!nothingToAsk) {
        auto installed = fetcher.install({ref}, &progress);
        if (!installed) return std::unexpected(failed(installed.error().message));
        if (installed->exitCode != 0)
            return std::unexpected(failed(installed->error ? installed->error->message : "no files of it"));
    }
    if (auto dir = kept()) return *dir;
    return std::unexpected(nothingToAsk ? offline() : failed("no files of it"));
}

// ── The checks of a package against the source it stands for ────────────

std::string joined_name(const Manifest& m) {
    auto name = m.package.name.substr(0, m.package.name.find("+p"));
    return mcpp::pack::package_identity(m.package.namespace_, name);
}

// Whether a version is lower than another, by their numbers.
bool lower_version(std::string_view a, std::string_view b) {
    const auto numbers = [](std::string_view v) {
        std::vector<int> out;
        for (auto const part : std::views::split(v.substr(0, v.find('-')), '.')) {
            int n = 0;
            std::from_chars(part.data(), part.data() + part.size(), n);
            out.push_back(n);
        }
        while (!out.empty() && out.back() == 0) out.pop_back();
        return out;
    };
    return numbers(a) < numbers(b);
}

// Whether a package compiles C++: as `mcpp pack` judges the interface of a dependency.
bool compiles_cxx(const mcpp::modgraph::PackageRoot& pkg) {
    return std::ranges::any_of(mcpp::modgraph::package_source_files(pkg.root, pkg.manifest), [](auto const& file) {
        const auto ext = file.extension();
        return ext != ".c" && ext != ".s" && ext != ".S" && ext != ".asm";
    });
}

// The features this build gives package `i`.
std::vector<std::string> active_features(const PrepareState& state, std::size_t i) {
    auto const& m = state.packages[i].manifest;
    std::vector<std::string> requested;
    bool defaults = false, any = false;
    for (auto const& e : state.dependencyEdges) {
        if (e.dependencyPackageIndex != i || e.buildTable) continue;
        any = true;
        defaults = defaults || e.defaultFeatures;
        for (auto const& f : e.requestedFeatures)
            if (!std::ranges::contains(requested, f)) requested.push_back(f);
    }
    if (auto resolved = resolve_manifest_mutex_groups(m, requested, false); resolved && (defaults || !any))
        return std::move(*resolved);
    return feature_closure(m, requested, defaults || !any);
}

std::string feature_refusal(const PrepareState& state, std::size_t i, const Distribution& d) {
    auto const& m = state.packages[i].manifest;
    const auto active = active_features(state, i);
    for (auto const& f : active)
        if (f != "default" && !std::ranges::contains(d.features, f))
            return std::format("the prebuilt has no feature '{}'", f);
    for (auto const& extra : d.features) {
        if (extra == "default" || std::ranges::contains(active, extra)) continue;
        if (auto it = m.buildConfig.featureDefines.find(extra); it != m.buildConfig.featureDefines.end() && !it->second.empty())
            return std::format("the prebuilt has feature '{}', which defines {}", extra, it->second.front());
        if (auto it = m.featureDeps.find(extra); it != m.featureDeps.end())
            for (auto const& [name, spec] : it->second)
                if (std::ranges::none_of(state.packages, [&](auto const& p) { return asks_for(spec, p.manifest); }))
                    return std::format("the prebuilt has feature '{}', which needs {}", extra, name);
    }
    return {};
}

// VERSIONS is what `[distribution]` states of every leg, or of one.
std::string dependency_refusal(const PrepareState& state, std::size_t i, const std::vector<std::string>& versions) {
    for (auto const& made : versions) {
        const auto at = made.rfind('@');
        if (at == std::string::npos) continue;
        const auto name = made.substr(0, at), version = made.substr(at + 1);
        for (auto const& e : state.dependencyEdges) {
            if (e.consumerPackageIndex != i || e.buildTable || e.devTable) continue;
            auto const& dep = state.packages[e.dependencyPackageIndex];
            if (name != dep.manifest.package.name && name != joined_name(dep.manifest)
                && name != qualified_package_name(dep.manifest))
                continue;
            auto const& have = dep.manifest.package.version;
            if (compiles_cxx(dep) ? have != version : lower_version(have, version))
                return std::format("the prebuilt was made with {} {}, this build has {}", name, version, have);
            break;
        }
    }
    return {};
}

// What the source states of itself for a program of the consumer (SPEC-004 §22), which the library package has to
// state too. The table of its interface is read where the package is made, and by nobody after.
std::string metadata_refusal(const Manifest& source, const Manifest& prebuilt) {
    for (auto const& [name, text] : source.packageMetadata) {
        const auto held = prebuilt.packageMetadata.find(name);
        if (name != "interface" && (held == prebuilt.packageMetadata.end() || held->second != text))
            return std::format("the prebuilt does not hold its metadata '{}'", name);
    }
    return {};
}

// What only the source gives: a program of the package that this build takes, a layer of the target it supplies.
std::string source_refusal(const PrepareState& state, std::size_t i) {
    auto const& m = state.packages[i].manifest;
    const auto takes = [](std::string_view program) { return std::format("this build takes its program '{}'", program); };
    for (auto const& e : state.dependencyEdges) {
        if (e.dependencyPackageIndex != i) continue;
        if (!e.requestedTools.empty()) return takes(e.requestedTools.front());
        if (!e.requestedArtifacts.empty()) return takes(e.requestedArtifacts.front());
    }
    for (auto const& f : active_features(state, i))
        if (auto it = m.featureTools.find(f); it != m.featureTools.end() && !it->second.empty())
            return takes(it->second.front());
    for (auto const& capability : m.provides)
        if (capability.starts_with("mcpp:")) return std::format("it supplies {} of this build", capability);
    return {};
}

// A file the source places beside a program that the prebuilt does not. The source may not be here, so its entries are
// read as they are written: a file by where it lies beside the program, a pattern by the directory it fills.
std::string placed_refusal(const Manifest& source, const Manifest& prebuilt) {
    const auto entries = [](const Manifest& m) {
        auto out = m.runtimeConfig.linkIntent.deploy;
        for (auto const& file : m.runtimeConfig.linkIntent.deployFiles) out.push_back({file, ".", {}});
        return out;
    };
    const auto lies = [](const mcpp::manifest::DeployEntry& e) {
        return (std::filesystem::path(e.to) / (e.name.empty() ? e.from.filename() : std::filesystem::path(e.name))).lexically_normal();
    };
    const auto held = entries(prebuilt);
    for (auto const& e : entries(source)) {
        const bool pattern = e.from.generic_string().find_first_of("*?{") != std::string::npos;
        const auto below = std::filesystem::path(e.to).lexically_normal();
        if (std::ranges::any_of(held, [&](auto const& h) {
                const auto at = lies(h);
                return pattern ? below == "." || std::ranges::mismatch(below, at).in1 == below.end() : at == lies(e);
            }))
            continue;
        return std::format("the prebuilt does not place '{}' beside a program", (pattern ? below : lies(e)).generic_string());
    }
    return {};
}

// The macros a build writes on package `i`, and the flags of the whole graph.
std::string flag_refusal(const PrepareState& state, std::size_t i, const Manifest& prebuilt) {
    auto const& m = state.packages[i].manifest;
    if (m.package.name.contains("+p")) return "this build patches it";
    std::vector<std::pair<std::string, mcpp::pm::DefineValue>> writes;
    for (auto const& e : state.dependencyEdges)
        if (e.dependencyPackageIndex == i && !e.buildTable)
            writes.insert(writes.end(), e.requestedDefines.begin(), e.requestedDefines.end());
    if (state.wsManifest)
        for (auto const& [_, spec] : state.wsManifest->workspace.dependencies)
            if (asks_for(spec, m)) writes.insert(writes.end(), spec.defines.begin(), spec.defines.end());
    for (auto const& [name, value] : writes) {
        const auto built = prebuilt.assignableDefines.find(name);
        if (built == prebuilt.assignableDefines.end() || built->second.defaultValue != value)
            return std::format("this build defines {} for it", name);
    }
    if (const auto words = mcpp::manifest::dialect_flags(state.m->buildConfig); !words.empty())
        return std::format("this build compiles the whole graph with {}", words.front());
    return {};
}

// The checks of SPEC-014 §4.11, in their order; the first that fails, as the build says it.
std::string refusal_of(const PrepareState& state, std::size_t i, const Coordinate& at, const Manifest& prebuilt) {
    auto const& d = prebuilt.distribution;
    if (d.format == 0) return "it states no [distribution]";
    if (d.format > mcpp::manifest::kDistributionFormat) return "it needs a newer mcpp";
    auto const& m = state.packages[i].manifest;
    const auto digest = state.entryDigests.find({at.ns, at.name, at.version});
    if (d.source != std::format("{}@{}", joined_name(m), m.package.version)
        || (digest != state.entryDigests.end() && !digest->second.empty() && d.sourceSha256 != digest->second))
        return "the prebuilt was made from another source";
    if (auto why = feature_refusal(state, i, d); !why.empty()) return why;
    if (auto why = dependency_refusal(state, i, d.dependencies); !why.empty()) return why;
    if (auto why = metadata_refusal(m, prebuilt); !why.empty()) return why;
    if (auto why = source_refusal(state, i); !why.empty()) return why;
    if (auto why = placed_refusal(m, prebuilt); !why.empty()) return why;
    return flag_refusal(state, i, prebuilt);
}

// ── The leg of this build's target ──────────────────────────────────────

const Distribution::Leg* leg_for(const Distribution& d, const Triple& t, std::string_view stdlib) {
    const auto name = t.str();
    if (auto leg = d.leg(name)) return leg;
    return d.leg(std::format("{}/{}", name, stdlib == "libc++" ? "libcxx" : "libstdcxx"));
}

// The one place a package whose images serve a native program is asked for: given why no library of the
// target's own form serves, the reason the build states.
std::string without_own_leg(const PrepareState& state, std::size_t i, std::string own, bool hasLeg) {
    const auto images = state.interfaceRefusals.find(i);
    return hasLeg || images == state.interfaceRefusals.end() ? own : images->second;
}

// The dependencies of the source that the prebuilt package does not name are part of it: a package that
// nothing else reaches is compiled by neither plan.
void drop_unnamed(PrepareState& state, std::size_t i) {
    auto const& m = state.packages[i].manifest;
    const auto reached = [&] {
        std::set<std::size_t> seen;
        std::vector<std::size_t> work;
        for (std::size_t r = 0; r < state.packages.size(); ++r)
            if (r == 0 || state.packages[r].selectedMember) { seen.insert(r); work.push_back(r); }
        while (!work.empty()) {
            const auto p = work.back();
            work.pop_back();
            for (auto const& e : state.dependencyEdges)
                if (e.consumerPackageIndex == p && seen.insert(e.dependencyPackageIndex).second)
                    work.push_back(e.dependencyPackageIndex);
        }
        return seen;
    };
    const auto before = reached();
    const auto unnamed = [&](auto const& e) {
        if (e.consumerPackageIndex != i) return false;
        auto const& dep = state.packages[e.dependencyPackageIndex].manifest;
        return std::ranges::none_of(m.dependencies, [&](auto const& d) { return asks_for(d.second, dep); });
    };
    if (std::erase_if(state.dependencyEdges, unnamed) == 0) return;
    const auto after = reached();
    for (auto p : before)
        if (!after.contains(p)) {
            state.withdrawnSlots.insert(p);
            withdraw_link_flags(state, p);
        }
}

// The packages an edge leads from to package `i`, directly or through others: those its usage reaches.
std::set<std::size_t> reaching(const PrepareState& state, std::size_t i) {
    std::set<std::size_t> seen{i};
    std::vector<std::size_t> work{i};
    while (!work.empty()) {
        const auto to = work.back();
        work.pop_back();
        for (auto const& e : state.dependencyEdges)
            if (!e.buildTable && e.dependencyPackageIndex == to && seen.insert(e.consumerPackageIndex).second)
                work.push_back(e.consumerPackageIndex);
    }
    seen.erase(i);
    return seen;
}

// The include directories a package's own manifest states.
std::vector<fs::path> stated_include_dirs(const mcpp::modgraph::PackageRoot& pkg) {
    auto entries = pkg.manifest.buildConfig.includeDirs;
    entries.append_range(pkg.manifest.buildConfig.includeDirsAfter);
    std::vector<fs::path> out;
    for (auto const& e : entries) out.append_range(mcpp::build::expand_manifest_include_entry(pkg.root, e));
    return out;
}

// What package `i` published of its sources and does not publish as it stands now, taken back before
// the usage is computed again: from the packages it reaches, and never what one states itself. What is
// still published, by it or by another package, the computation gives again.
void withdraw_usage(PrepareState& state, std::size_t i, const mcpp::modgraph::UsageRequirements& had) {
    const auto less = [](auto list, auto const& kept) {
        std::erase_if(list, [&](auto const& x) { return std::ranges::contains(kept, x); });
        return list;
    };
    const auto without = [](auto& list, auto const& gone) {
        std::erase_if(list, [&](auto const& x) { return std::ranges::contains(gone, x); });
    };
    auto const& now = state.packages[i].publicUsage;
    const auto dirs   = less(had.includeDirs, now.includeDirs);
    const auto system = less(had.includeDirsSystem, now.includeDirsSystem);
    const auto after  = less(had.includeDirsAfter, now.includeDirsAfter);
    const auto c      = less(had.cflags, now.cflags);
    const auto cxx    = less(had.cxxflags, now.cxxflags);
    for (auto p : reaching(state, i)) {
        auto& pkg = state.packages[p];
        auto const& stated = pkg.manifest.buildConfig;
        const auto own = stated_include_dirs(pkg);
        for (auto* usage : { &pkg.privateBuild, &pkg.publicUsage, &pkg.testBuild }) {
            without(usage->includeDirs, less(dirs, own));
            without(usage->includeDirsSystem, dirs);
            without(usage->includeDirsSystem, system);
            without(usage->includeDirsAfter, less(after, own));
            without(usage->cflags, less(c, stated.cflags));
            without(usage->cxxflags, less(cxx, stated.cxxflags));
        }
    }
}

// The packages asked prebuilt, each before those it depends on: the order their libraries are linked
// in, as static libraries need.
std::vector<std::size_t> dependents_first(const PrepareState& state) {
    const auto height = link_heights(state);
    std::vector<std::size_t> out;
    for (auto const& [i, _] : state.prebuilt) out.push_back(i);
    std::ranges::stable_sort(out, std::ranges::greater{}, [&](std::size_t i) { return height[i]; });
    return out;
}

// Package `i` stands in the graph by its prebuilt package, under its own identity: the lock file, the names
// and what it states of itself for the graph are those of the source, a feature's macros among them: the
// prebuilt was made with them.
std::expected<void, std::string> take(PrepareState& state, std::size_t i,
                                      const PrepareState::LibraryPackage& library) {
    Manifest m = *library.manifest;
    auto const& source = state.packages[i].manifest;
    if (!m.conditionalConfigs.empty()) merge_conditional_config(m, state.cfgCtx());
    report_flag_words_changes(m);
    fold_build_defines_into_flags(m.buildConfig);
    m.package.name = source.package.name;
    m.package.namespace_ = source.package.namespace_;
    m.package.sourceProvenance = source.package.sourceProvenance;
    if (const auto payload = mcpp::provider::payload_holding(library.root))
        m.package.payloadRevision = std::max(0, mcpp::provider::revision_of(*payload).value_or(0));
    const auto had = state.packages[i].publicUsage;
    if (auto r = replace_package(state, i, library.root, std::move(m), PackageCode::Linked); !r) return r;
    withdraw_usage(state, i, had);
    add_link_flags(state, i, state.packages[i].manifest.buildConfig.ldflags);
    // Its interface units are compiled from the prebuilt package's files, and cached as theirs.
    auto& identity = state.dep_cache_identities[i - 1];
    identity.version += "+prebuilt";
    identity.sourceRef = library.root.generic_string();
    drop_unnamed(state, i);
    return {};
}

std::string form_of(const PrepareState& state, const Distribution::Leg& leg) {
    for (auto const& range : leg.requires_)
        if (range.name == "libstdc++" || range.name == "libc++") return std::format("native, {}", range.name);
    return "native";
}

} // namespace

// What this build has of each name a range can ask.
std::map<std::string, std::string> present_values(PrepareState& state) {
    std::map<std::string, std::string> out;
    auto const& tc = *state.tc;
    for (auto const* name : {"c++", "glibc", "libc++", "libstdc++", "msvc", "msvc-crt", "msvc-stl"}) out[name];
    out["c++"] = std::to_string(state.m->cppStandard.level);
    if (tc.compiler == mcpp::toolchain::CompilerId::MSVC) out["msvc"] = range_version(tc.version, 2);
    else if (!tc.stdlibId.empty()) out[tc.stdlibId] = stdlib_range_version(tc);
    if (const auto crt = program_msvc_crt_linkage(*state.m, tc); !crt.empty()) out["msvc-crt"] = crt == "static" ? "mt" : "md";
    const auto t = target_of(state);
    // The range of a system's deployment target is named by the system.
    if (const auto least = mcpp::toolchain::apple::deployment_target_of(t.str(), state.m->buildConfig.macosDeploymentTarget);
        !least.empty())
        out[std::string(t.os)] = least;
    auto const& runtime = state.targetRuntimeBinding ? *state.targetRuntimeBinding : state.runtimeBindingSnapshot;
    if (tc.base.libc == "glibc" && !tc.base.libcVersion.empty())
        out["glibc"] = tc.base.libcVersion;
    else if (t.env == "gnu" && !t.is_pe() && runtime.runtimeId.starts_with("glibc@"))
        out["glibc"] = runtime.runtimeId.substr(runtime.runtimeId.find('@') + 1);
    // The base package of an openkal build: its range is named by the file its shared form states
    // (SPEC-014 §4.9). A build of its own source layers has none, and a static library over it takes C
    // and C++ names alone.
    if (auto stated = base_package_stated_for(state, t)) {
        PrepareState::ImageRunTime runtime;
        if (take_run_time(state, t, *stated, runtime) && !runtime.file.empty())
            out[runtime.file.stem().string()] = runtime.version;
    }
    return out;
}

std::expected<void, std::string> step4b_prebuilt(PrepareState& state) {
    const auto wanted = covered(state);
    for (auto const& [i, under] : wanted) {
        if (state.prebuilt.contains(i)) continue;
        const bool declared = i == under;
        const auto at = coordinate_of(state, i);
        const auto entry = at ? state.entryPrebuilts.find({at->ns, at->name, at->version}) : state.entryPrebuilts.end();
        if (!at || entry == state.entryPrebuilts.end()) {
            // Only an index entry names a prebuilt, which a `path` or `git` dependency has none of; the packages
            // it needs are still tried. One that states `[distribution]` is a library package already.
            if (declared && (at || state.packages[i].manifest.distribution.format == 0))
                state.prebuilt.emplace(i, PrepareState::Prebuilt{ .reason = at
                    ? std::string("the index names no prebuilt of it")
                    : std::format("it is a {} dependency, which no index names a prebuilt of",
                                  state.dep_cache_identities[i - 1].sourceKind), .under = under });
            continue;
        }
        auto& choice = state.prebuilt.emplace(i, PrepareState::Prebuilt{ .ref = entry->second, .under = under }).first->second;
        auto root = files_of(state, entry->second);
        if (!root) {
            choice.reason = root.error();
            continue;
        }
        auto m = mcpp::manifest::load(*root / "mcpp.toml");
        if (!m) {
            choice.reason = std::format("{} is no library package: {}", entry->second, first_line(m.error().format()));
            continue;
        }
        choice.reason = refusal_of(state, i, *at, *m);
        if (choice.reason.empty())
            state.libraryPackages.insert_or_assign(i, PrepareState::LibraryPackage{
                std::make_shared<const Manifest>(std::move(*m)), *root });
    }
    return {};
}

std::expected<void, std::string> phase5b_prebuilt(PrepareState& state) {
    if (state.prebuilt.empty() || !state.tc) return {};
    const auto values = present_values(state);
    const auto t = target_of(state);
    bool replaced = false;
    for (auto i : dependents_first(state)) {
        auto& choice = state.prebuilt.at(i);
        if (!choice.reason.empty() || choice.taken) continue;
        if (auto used = state.usedImages.find(i); used != state.usedImages.end()) {
            choice.taken = true;
            choice.form = std::format("{} image", used->second.target.os);
            continue;
        }
        const auto library = state.libraryPackages.at(i);
        auto const* leg = leg_for(library.manifest->distribution, t, state.tc->stdlibId);
        if (!leg) {
            choice.reason = without_own_leg(state, i, std::format("the prebuilt has no {}-{}", t.arch,
                                            mcpp::toolchain::triple::platform_name(t)), false);
            continue;
        }
        if (auto unmet = mcpp::pack::unmet_requirement(*leg, values); !unmet.empty()) {
            choice.reason = without_own_leg(state, i, std::move(unmet), true);
            continue;
        }
        // The leg's own versions, asked here: its C++ library, and so the leg, is known from here on.
        if (auto other = dependency_refusal(state, i, leg->dependencies); !other.empty()) {
            choice.reason = without_own_leg(state, i, std::move(other), true);
            continue;
        }
        choice.form = form_of(state, *leg);
        if (auto r = take(state, i, library); !r) return r;
        choice.taken = true;
        replaced = true;
    }
    if (replaced) state.computeUsageRequirements();

    // One line for each package it was tried for. A package taken with the one the project asked it
    // with is counted in that one's line; one used by its images has its own line where its form is known.
    for (auto const& [i, choice] : state.prebuilt) {
        auto const& p = state.packages[i].manifest.package;
        if (!choice.taken) {
            mcpp::ui::info("Source", std::format("{} {}  {}", p.name.substr(0, p.name.find("+p")), p.version,
                                                 choice.reason));
            continue;
        }
        const auto asked = state.prebuilt.find(choice.under);
        if (state.usedImages.contains(i) || (choice.under != i && asked != state.prebuilt.end() && asked->second.taken))
            continue;
        const auto with = std::ranges::count_if(state.prebuilt, [&](auto const& other) {
            return other.first != i && other.second.taken && other.second.under == i; });
        mcpp::ui::info("Prebuilt", std::format("{} {}  {}{}", p.name, p.version, choice.form,
                                               with == 0 ? std::string{} : std::format("; with {} it needs", with)));
    }
    return {};
}

} // namespace mcpp::build
