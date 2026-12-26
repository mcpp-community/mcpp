// image_interface.cpp -- P4b and P13: a library package used by the interface of its images
// (SPEC-014 §4.9, §6.1).
//
// A program of a system cannot link an image. Where a library package has no leg of this build's
// target, and carries an interface that is complete on its system, what stands in the graph is what the
// package generated: sources the program compiles, which reach the images through a library of the
// system, the carrier. The images travel in the program, or beside it where the project asks for the
// shared form; what they need of their own target, its run-time, is that of the base package of the
// platform that serves the target.
//
// ONE LIBRARY IS ONE COPY IN A PROCESS. A library whose images a program uses finds the libraries it
// uses as images too, so a package is used by its interface with every library below it, or not at all.

module mcpp.build.prepare;
import :state;

import std;
import mcpp.build.plan;
import mcpp.build.prepare_inputs;
import mcpp.build.refusal;
import mcpp.manifest;
import mcpp.modgraph.graph;
import mcpp.modgraph.scanner;
import mcpp.pack.abi_tag;
import mcpp.pack.prebuilt;
import mcpp.platform;
import mcpp.pm.compat;
import mcpp.pm.dep_spec;
import mcpp.runtime.elf;
import mcpp.toolchain.model;
import mcpp.toolchain.registry;
import mcpp.toolchain.base;
import mcpp.toolchain.triple;
import mcpp.ui;

namespace mcpp::build {

namespace {

namespace fs = std::filesystem;
namespace mp = mcpp::manifest::platform;
using mcpp::manifest::Distribution;
using mcpp::manifest::Manifest;
using mcpp::toolchain::triple::Triple;

std::string joined(const std::vector<std::string>& words, std::string_view last) {
    std::string out;
    for (std::size_t i = 0; i < words.size(); ++i)
        out += (i == 0 ? "" : i + 1 == words.size() ? std::format(" {} ", last) : ", ") + words[i];
    return out;
}

std::string label_of(const Manifest& m) {
    return std::format("{}@{}", qualified_package_name(m), m.package.version);
}

// The target of the images: this build's architecture, for what loads them.
std::optional<Triple> images_target(const Triple& t, const Distribution::Interface& in) {
    return mcpp::toolchain::triple::parse(std::format("{}-{}", t.arch, in.leg));
}

// Whether the package has a library for `t` itself.
bool has_leg(const Manifest& m, const Triple& t) {
    return std::ranges::any_of(m.runtimeConfig.artifacts, [&](auto const& a) {
        const auto tag = a.role == "static-library" || a.role == "shared-library" ? mcpp::pack::parse_abi_tag(a.abi)
                                                                                  : std::nullopt;
        return tag && tag->triple == t.str();
    });
}

std::vector<fs::path> images_of(const Distribution::Interface& in, const fs::path& root, const Triple& images) {
    std::vector<fs::path> out;
    for (auto const& image : in.images)
        out.push_back((root / "lib" / images.str() / image).lexically_normal());
    return out;
}

// The library packages below package `i`, by index; a package of headers alone is none.
std::vector<std::size_t> libraries_below(const PrepareState& state, std::size_t i) {
    std::vector<std::size_t> out;
    for (auto const& e : state.dependencyEdges) {
        const auto d = e.dependencyPackageIndex;
        if (e.consumerPackageIndex != i || d == 0 || d >= state.packages.size() || e.buildTable || e.devTable
            || std::ranges::contains(out, d))
            continue;
        auto const& pkg = state.packages[d];
        if (state.libraryPackage(d) || !mcpp::modgraph::package_source_files(pkg.root, pkg.manifest).empty())
            out.push_back(d);
    }
    return out;
}

// The compiler of this build: the toolchain's, or, while the graph is decided and the toolchain is not
// read yet, the family the build asks for. Empty where neither is known.
std::string_view compiler_of(const PrepareState& state) {
    if (state.tc) return state.tc->compiler_name();
    if (!state.tcSpec || *state.tcSpec == "system") return {};
    const auto spec = mcpp::toolchain::parse_toolchain_spec(*state.tcSpec);
    if (!spec) return {};
    using mcpp::toolchain::Family;
    return spec->family == Family::Gcc ? "gcc" : spec->family == Family::Llvm ? "clang" : "msvc";
}

// Why this build's compiler does not compile an interface that `compilers` do; empty when it does, and
// while the compiler is not known.
std::string wrong_compiler(const PrepareState& state, const std::vector<std::string>& compilers) {
    const auto compiler = compiler_of(state);
    if (compiler.empty() || compilers.empty() || std::ranges::contains(compilers, compiler)) return {};
    return std::format("its interface is compiled by {}, and this build uses {}", joined(compilers, "or"), compiler);
}

// Why the images of `m`, whose files lie below `root`, cannot serve this build; empty when they can.
std::string why_not(const PrepareState& state, const Manifest& m, const fs::path& root) {
    if (!m.distribution.interface) return "it has no interface for programs of a system";
    auto const& in = *m.distribution.interface;
    const auto t = target_of(state);
    const auto system = mcpp::toolchain::triple::platform_name(t);
    if (!std::ranges::contains(in.completeOn, system))
        return std::format("its interface is not complete on {}", system);
    const auto images = images_target(t, in);
    std::error_code ec;
    if (!images || std::ranges::any_of(images_of(in, root, *images), [&](auto const& f) { return !fs::exists(f, ec); }))
        return std::format("it has no image for {}", t.arch);
    if (auto why = wrong_compiler(state, in.compilers); !why.empty()) return why;
    if (auto const* leg = m.distribution.leg(images->str()))
        for (auto const& range : leg->requires_)
            if (range.name == "c++" && !range.holds(std::to_string(state.m->cppStandard.level)))
                return std::format("its interface is {} and this build is c++{}", range.text, state.m->cppStandard.level);
    return {};
}

// The packages that stand in the graph by their interfaces when package `i` does, or why it cannot.
std::expected<std::set<std::size_t>, std::string> closure_of(const PrepareState& state, std::size_t i) {
    std::set<std::size_t> out;
    std::vector<std::size_t> work{i};
    while (!work.empty()) {
        const auto at = work.back();
        work.pop_back();
        if (!out.insert(at).second || state.usedImages.contains(at)) continue;   // used so before, with those below it
        const auto package = state.libraryPackage(at);
        auto why = package ? why_not(state, *package->manifest, package->root)
                           : std::string("it is built from source here");
        if (!why.empty())
            return std::unexpected(at == i ? why : std::format("it needs {}, {}", label_of(state.packages[at].manifest),
                                                               why.starts_with("its ") ? "whose " + why.substr(4)
                                                                                       : "which " + why.substr(3)));
        for (auto d : libraries_below(state, at)) work.push_back(d);
    }
    return out;
}

// What the package generated, as a package of its sources over the carrier. The macros of the
// interface have the values its images were built with.
Manifest by_interface(const Manifest& stated, const Triple& images) {
    auto const& in = *stated.distribution.interface;
    Manifest m = stated.beforeConditionalMerge ? *stated.beforeConditionalMerge : stated;
    merge_conditional_config(m, cfgpred::context_for(images.str()));
    m.package = stated.package;
    m.dependencies = stated.dependencies;
    m.beforeConditionalMerge.reset();
    m.conditionalConfigs.clear();
    m.runtimeConfig = {};
    auto sources = in.sources;
    sources.insert(sources.end(), in.modules.begin(), in.modules.end());
    auto& b = m.buildConfig;
    b.sources = m.modules.sources = std::move(sources);
    b.includeDirs.assign(in.includeDirs.begin(), in.includeDirs.end());
    b.includeDirsAfter.clear();
    b.ldflags.clear();
    b.cxxRuntime.clear();
    for (auto& target : m.targets) target.kind = mcpp::manifest::Target::Library;
    return m;
}

// Package `i` and those below it, each replaced by what it generated, with a request for its carrier.
std::expected<void, std::string> use_interfaces(PrepareState& state, const std::set<std::size_t>& packages,
                                                const Triple& t) {
    for (auto i : packages) {
        if (state.usedImages.contains(i)) continue;
        const auto package = *state.libraryPackage(i);
        auto const& in = *package.manifest->distribution.interface;
        const auto images = *images_target(t, in);
        if (auto r = mcpp::pack::check_interfaces(*package.manifest, package.root, label_of(*package.manifest)); !r)
            return std::unexpected(r.error());
        state.usedImages.emplace(i, PrepareState::UsedImages{
            .target = images, .files = images_of(in, package.root, images), .carrier = in.carrierName,
            .compilers = in.compilers });
        auto m = by_interface(*package.manifest, images);

        mp::PackageRef carrier{ .name = in.carrierName };
        const auto dot = in.carrierName.rfind('.');
        carrier.spec.shortName = in.carrierName.substr(dot == std::string::npos ? 0 : dot + 1);
        if (dot != std::string::npos) carrier.spec.namespace_ = in.carrierName.substr(0, dot);
        carrier.spec.version = in.carrierVersion;
        carrier.spec.features = in.carrierFeatures;
        auto item = work_item_of(carrier);
        item.spec.declaredIn = std::format("the images of {}", label_of(m));
        item.requestedBy = item.spec.declaredIn;
        item.consumerDepIndex = i - 1;
        item.resolveRoot = package.root;
        m.dependencies[item.name] = item.spec;
        state.platformInjected.insert(mcpp::pm::compat::qualified_name(item.spec.namespace_, item.spec.shortName));
        state.worklist.push_back(std::move(item));
        if (auto r = replace_package(state, i, package.root, std::move(m), PackageCode::InImages); !r) return r;
    }
    return {};
}

// The base package for `images`: the one the project or this machine states, else that of their platform,
// selected as for a build of theirs. The platform is read and is no package of this graph, which builds
// nothing for it: neither its tools nor its build program have a part in a program of a system.
std::expected<mcpp::toolchain::base::Statement, std::string> base_for(PrepareState& state, const Triple& images) {
    namespace tb = mcpp::toolchain::base;
    if (auto stated = base_package_stated_for(state, images)) return *stated;
    auto selected = selection_for(images, state.overrides, /*commanded=*/false);
    if (!selected) return std::unexpected(selected.error());
    if (selected->none)
        return std::unexpected(std::format("images for {} need the run-time of its platform, and none is selected",
                                           images.str()));
    auto platform = load_platform_package(state, *selected, std::format("the platform of images for {}", images.str()));
    if (!platform) return std::unexpected(platform.error());
    state.readPackages.push_back(platform->first);
    auto base = tb::parse_text(mcpp::platform::provider_view(platform->second.platform, images.str()).sysroot.value);
    if (!base || (base->form != tb::Form::Package && base->form != tb::Form::Path))
        return std::unexpected(std::format("{} names no base package for {}, whose run-time the images need",
                                           label_of(platform->second), images.str()));
    return *base;
}

// The images' range for the library they take from their run-time (`libokrt >=1.2`).
std::expected<void, std::string> check_run_time(const PrepareState& state, std::size_t i,
                                                const PrepareState::UsedImages& used) {
    auto const& runtime = state.imageRunTimes.at(used.target.str());
    auto const& m = state.packages[i].manifest;
    auto const* leg = m.distribution.leg(used.target.str());
    const auto file = runtime.file.stem().string();
    for (auto const& range : leg ? leg->requires_ : std::vector<mcpp::manifest::Range>{})
        if (file == range.name && !range.holds(runtime.version))
            return std::unexpected(std::format("the images of {} need {}, and this build's is {}.\n"
                                               "       Update the platform that serves {}, or take an earlier package.",
                                               label_of(m), range.text, runtime.package, used.target.str()));
    return {};
}

std::vector<std::string> needed_by(const fs::path& image) {
    const auto facts = mcpp::runtime::elf::inspect_elf_runtime(image);
    return facts ? facts->needed : std::vector<std::string>{};
}

// Whether the images of a package need a library that is no image of this build's packages.
bool needs_run_time(const PrepareState& state, const PrepareState::UsedImages& used) {
    const auto here = [&](const std::string& name) {
        return std::ranges::any_of(state.usedImages, [&](auto const& u) {
            return std::ranges::any_of(u.second.files, [&](auto const& f) { return f.filename() == name; }); });
    };
    return !std::ranges::all_of(used.files, [&](auto const& f) { return std::ranges::all_of(needed_by(f), here); });
}

} // namespace

// The shared library of a base package for `images`.
std::expected<void, std::string> take_run_time(PrepareState& state, const Triple& images,
                                               const mcpp::toolchain::base::Statement& base,
                                               PrepareState::ImageRunTime& runtime) {
    auto root = base.form == mcpp::toolchain::base::Form::Path
                    ? std::expected<fs::path, std::string>(base.path)
                    : package_dir(state, base.text, /*install=*/true);
    if (!root) return std::unexpected(root.error());
    state.readPackages.push_back(*root);
    auto m = mcpp::manifest::load(*root / "mcpp.toml");
    if (!m) return std::unexpected(m.error().format());
    runtime.package = std::format("{}@{}", m->package.name, m->package.version);
    runtime.version = m->package.version;
    for (auto const& a : m->runtimeConfig.artifacts)
        if (auto abi = mcpp::toolchain::triple::parse(a.abi); a.role == "shared-library" && abi && *abi == images)
            runtime.file = (a.path.is_absolute() ? a.path : *root / a.path).lexically_normal();
    return {};
}

std::optional<PrepareState::LibraryPackage> PrepareState::libraryPackage(std::size_t i) const {
    if (auto it = libraryPackages.find(i); it != libraryPackages.end()) return it->second;
    auto const& pkg = packages[i];
    if (!mcpp::pack::is_distribution_package(pkg.manifest)) return std::nullopt;
    return LibraryPackage{ std::make_shared<const Manifest>(pkg.manifest), pkg.root };
}

std::string why_no_interface(const PrepareState& state, std::size_t i) {
    auto closure = closure_of(state, i);
    return closure ? std::string{} : closure.error();
}

std::expected<bool, std::string> step4b_image_interfaces(PrepareState& state) {
    const auto t = target_of(state);
    if (t.compiler_told_no_os()) return false;
    for (std::size_t i = 1; i < state.packages.size(); ++i) {
        const auto package = state.libraryPackage(i);
        if (!package || !package->manifest->distribution.interface || state.usedImages.contains(i)
            || has_leg(*package->manifest, t))
            continue;
        auto closure = closure_of(state, i);
        // The check of what a build links refuses the package, with this reason, and nothing its code requires
        // is asked before: none of it is linked here. A package whose prebuilt form this is has its source in the
        // graph, which is built then and asks what it asks.
        if (!closure) {
            state.interfaceRefusals.insert_or_assign(i, closure.error());
            if (state.libraryPackages.contains(i)) continue;
            auto const& refused = state.packages[i];
            if (auto r = replace_package(state, i, refused.root, refused.manifest, PackageCode::InImages); !r)
                return std::unexpected(r.error());
            continue;
        }
        if (auto r = use_interfaces(state, *closure, t); !r) return std::unexpected(r.error());
    }
    for (auto const& [i, used] : state.usedImages) {
        if (!needs_run_time(state, used)) continue;
        auto& runtime = state.imageRunTimes[used.target.str()];
        if (runtime.package.empty()) {
            auto base = base_for(state, used.target);
            if (!base) return std::unexpected(base.error());
            if (auto r = take_run_time(state, used.target, *base, runtime); !r) return std::unexpected(r.error());
        }
        if (auto r = check_run_time(state, i, used); !r) return std::unexpected(r.error());
    }
    return !state.worklist.empty();
}

// ── P13: where the images are ───────────────────────────────────────────

std::expected<void, std::string> step13_image_compilers(const PrepareState& state) {
    for (auto const& [i, used] : state.usedImages)
        if (auto why = wrong_compiler(state, used.compilers); !why.empty())
            return std::unexpected(std::format(
                "the images of {} do not serve this build: {}.\n"
                "       fix: build with one of those compilers (--toolchain, [toolchain]), or take the package's source.",
                label_of(state.packages[i].manifest), why));
    return {};
}

namespace {

// The images of the packages in `held`, and of those `held` need; the run-time last.
std::expected<std::vector<fs::path>, std::string>
images_for(const PrepareState& state, const std::set<std::size_t>& held) {
    std::map<std::string, fs::path> known;
    for (auto const& [_, used] : state.usedImages)
        for (auto const& f : used.files) known.emplace(f.filename().string(), f);
    for (auto const& [_, runtime] : state.imageRunTimes)
        if (!runtime.file.empty()) known.emplace(runtime.file.filename().string(), runtime.file);
    std::vector<fs::path> out;
    for (auto i : held)
        for (auto const& f : state.usedImages.at(i).files)
            if (!std::ranges::contains(out, f)) out.push_back(f);
    for (std::size_t at = 0; at < out.size(); ++at)
        for (auto const& name : needed_by(out[at])) {
            auto it = known.find(name);
            if (it == known.end())
                return std::unexpected(std::format("{} needs {}, which no package of this build has",
                                                   out[at].generic_string(), name));
            if (!std::ranges::contains(out, it->second)) out.push_back(it->second);
        }
    return out;
}

} // namespace

std::expected<void, std::string> step13_carried_images(PrepareState& state, BuildContext& ctx) {
    if (state.usedImages.empty()) return {};
    auto& plan = ctx.plan;
    std::map<fs::path, std::string> packageOf;
    for (auto const& cu : plan.compileUnits) packageOf.emplace(cu.object, cu.packageName);
    std::map<std::string, std::size_t> usedBy;   // the package's name in the plan
    for (auto const& [i, _] : state.usedImages) usedBy.emplace(qualified_package_name(state.packages[i].manifest), i);
    std::map<std::vector<fs::path>, fs::path> objects;

    for (auto& lu : plan.linkUnits) {
        if (lu.kind == LinkUnit::StaticLibrary) continue;
        std::set<std::size_t> carried, beside;
        bool carrier = false;
        for (auto const& object : lu.objects) {
            const auto owner = packageOf.find(object);
            if (owner == packageOf.end()) continue;
            if (auto used = usedBy.find(owner->second); used != usedBy.end())
                (state.usedImages.at(used->second).beside ? beside : carried).insert(used->second);
            carrier = carrier || std::ranges::any_of(state.usedImages, [&](auto const& u) {
                return owner->second == u.second.carrier || owner->second.ends_with("." + u.second.carrier); });
        }
        if (auto files = images_for(state, beside); !files) return std::unexpected(files.error());
        else for (auto const& f : *files) place_beside(plan, lu, f);
        if (!carrier) continue;
        // A carrier that is a shared library of the build serves every image that uses it.
        if (carried.empty() && beside.empty())
            for (auto const& [i, used] : state.usedImages) if (!used.beside) carried.insert(i);
        auto files = images_for(state, carried);
        if (!files) return std::unexpected(files.error());
        auto [at, anew] = objects.try_emplace(*files);
        if (anew) {
            at->second = fs::path("obj") / "carried" / std::format("images-{}.o", objects.size());
            plan.carriedUnits.push_back({ *files, at->second });
        }
        lu.objects.push_back(at->second);
    }
    return {};
}

} // namespace mcpp::build
