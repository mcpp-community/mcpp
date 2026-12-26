// package_root.cpp -- P4b: a package's root, the snapshot of its build inputs
// (include directories, their private part, flags) the graph records for it.
// Split from graph.cpp at that boundary; graph.cpp, its steps and the phases
// after it take a root from here.

module mcpp.build.prepare;
import :state;

import mcpp.build.prepare_inputs;

import std;
import mcpp.diag;
import mcpp.build.plan;
import mcpp.manifest;
import mcpp.modgraph.graph;

namespace mcpp::build {

// A package's include directories, each entry expanded as the root manifest's
// are (plan.cppm's expand_manifest_include_entry): an absolute entry in its
// native spelling (a TOML `C:/SDL2/include` stays mixed on MSVC and leaks into
// the CDB's -I otherwise, mcpp#230), a glob as the directories it matches, and
// a literal directory that does not exist yet as written, since a build step
// may create it (#390). One expansion serves `include_dirs`,
// `include_dirs_after` (#249: the -idirafter channel) and
// `private_include_dirs`, the resource compiler's search list and the root's
// compile steps, so a package's configuration has one set of directories
// whichever consumer reads it.
static std::vector<std::filesystem::path> expandEntries(
        PrepareState& state,
        const std::filesystem::path& packageRoot,
        const std::vector<std::filesystem::path>& entries)
{
        std::vector<std::filesystem::path> dirs;
        for (auto const& inc : entries)
            for (auto& dir : expand_manifest_include_entry(packageRoot, inc))
                state.appendUniquePath(dirs, std::move(dir));
        return dirs;
}

static std::vector<std::filesystem::path> expandIncludeDirs(
        PrepareState& state,
        const std::filesystem::path& packageRoot,
        const mcpp::manifest::Manifest& manifest)
{
        return expandEntries(state, packageRoot, manifest.buildConfig.includeDirs);
}

static std::vector<std::filesystem::path> expandIncludeDirsAfter(
        PrepareState& state,
        const std::filesystem::path& packageRoot,
        const mcpp::manifest::Manifest& manifest)
{
        return expandEntries(state, packageRoot, manifest.buildConfig.includeDirsAfter);
}

static std::vector<std::filesystem::path> expandPrivateIncludeDirs(
        PrepareState& state,
        const std::filesystem::path& packageRoot,
        const mcpp::manifest::Manifest& manifest)
{
        return expandEntries(state, packageRoot, manifest.buildConfig.privateIncludeDirs);
}

std::expected<mcpp::modgraph::PackageRoot, std::string> makePackageRoot(
        PrepareState& state,
        const std::filesystem::path& packageRoot,
        const mcpp::manifest::Manifest& manifest)
{
        // THE SNAPSHOT READS A NORMALISED MANIFEST; IT DOES NOT NORMALISE ONE.
        //
        // Every merge that feeds a package's build inputs (workspace
        // inheritance, the conditional `[target.<sel>.build]` sections) runs
        // at the package's LOAD site, and `fold_build_defines_into_flags` runs
        // after all of them. This lambda only captures the result.
        //
        // `[workspace.build]` inheritance used to run here (#539). The root
        // had already inherited at load time, so it received the workspace
        // entries twice; a member reached as a sibling's `path` dependency
        // inherited after its `defines` had been folded, so the workspace
        // `defines` never reached its compile lines (#690). Both follow from
        // performing a merge at the snapshot, and both are removed by
        // performing it at the load site, where the root already did.
        //
        // The post-condition below is what keeps it removed: a merge placed
        // after the fold leaves `defines` non-empty here, and the build stops
        // with an internal error instead of dropping the macros in silence.
        if (auto unfolded = unfolded_defines_error(manifest))
            return std::unexpected(*unfolded);

        mcpp::modgraph::PackageRoot pkg;
        pkg.root = packageRoot;
        pkg.manifest = manifest;
        pkg.usageResolved = true;

        pkg.privateBuild.includeDirs = expandIncludeDirs(state, packageRoot, manifest);
        pkg.privateBuild.includeDirsAfter = expandIncludeDirsAfter(state, packageRoot, manifest);
        pkg.privateBuild.cflags = manifest.buildConfig.cflags;
        pkg.privateBuild.cxxflags = manifest.buildConfig.cxxflags;
        // NOT `= privateBuild` ANY MORE — a package may now say which of
        // its include directories stop at its own boundary.
        //
        // This line took the whole set for as long as the two were the same
        // set, which they are for almost every package. The one shape where
        // they are not is a package that vendors a library with an internal
        // header overlay: musl's `src/include` adds `hidden`, `weak` and
        // `weak_alias` for musl's own sources, and publishing it hands those
        // names to every consumer. See BuildInputs::privateIncludeDirs.
        //
        // THE FILTER IS APPLIED AFTER GLOB EXPANSION, so a private entry may
        // itself be a glob and still name exactly the directories it expands
        // to. Comparing the unexpanded spellings would let `musl/src/*` be
        // published because it is not literally equal to `musl/src/include`.
        {
            const auto privateExpanded =
                expandPrivateIncludeDirs(state, packageRoot, manifest);
            for (auto const& d : pkg.privateBuild.includeDirs)
                if (std::ranges::find(privateExpanded, d) == privateExpanded.end())
                    pkg.publicUsage.includeDirs.push_back(d);
            if (!pkg.publicUsage.includeDirs.empty() || !pkg.publicUsage.includeDirsAfter.empty())
                pkg.publicUsage.interfacePackages.push_back(
                    manifest.package.namespace_.empty() || manifest.package.name.starts_with(manifest.package.namespace_ + ".")
                        ? manifest.package.name
                        : manifest.package.namespace_ + "." + manifest.package.name);

            // AN ENTRY THAT WITHHOLDS NOTHING IS REPORTED, because the way
            // it fails is the very defect this key exists to prevent: a
            // directory the author believes is private stays published, and
            // nothing about the build looks different until a consumer trips
            // over a name months later.
            //
            // A WARNING AND NOT AN ERROR, for consistency with `include_dirs`
            // itself: that key silently ignores a glob matching nothing, and a
            // conditional manifest can legitimately name a directory that
            // exists on one platform only. Refusing here would be stricter
            // than the list this one filters.
            // A feature's directories join `include_dirs` when it is active
            // (joinFeatureIncludeDirs), so an entry naming one withholds it then.
            std::vector<std::filesystem::path> featureEntries;
            for (auto const& [feature, entries] : manifest.buildConfig.featureIncludeDirs)
                featureEntries.insert(featureEntries.end(), entries.begin(), entries.end());
            const auto featureDirs = expandEntries(state, packageRoot, featureEntries);
            for (auto const& want : privateExpanded) {
                if (std::ranges::find(pkg.privateBuild.includeDirs, want)
                    != pkg.privateBuild.includeDirs.end()
                    || std::ranges::find(featureDirs, want) != featureDirs.end())
                    continue;
                mcpp::diag::warning("manifest", std::format(
                    "package '{}': `private_include_dirs` names '{}', which is "
                    "not among this package's `include_dirs`.\n"
                    "       It withholds nothing — `private_include_dirs` says "
                    "which entries OF `include_dirs`\n"
                    "       stop at this package's boundary, and an entry that "
                    "is not one of them is published\n"
                    "       exactly as before.",
                    manifest.package.name, want.generic_string()));
            }
        }
        pkg.publicUsage.includeDirsAfter = pkg.privateBuild.includeDirsAfter;
        pkg.linkUsage.ldflags = manifest.buildConfig.ldflags;
        return pkg;
}

// THE ACTIVE FEATURES' INCLUDE DIRECTORIES JOIN THE PACKAGE'S (design 2026-12-21 D7):
// after its own entries, features in the order given (name order), each directory once,
// through the same expansion, and `private_include_dirs` withholds them as it withholds
// the package's own. From here on they are package entries: the manifest's list (which
// the scanner and the build lines read), the package's compile lines and, published,
// every consumer's, along the edges `include_dirs` travels.
void joinFeatureIncludeDirs(PrepareState& state, mcpp::modgraph::PackageRoot& pkg,
                            const std::vector<std::string>& activeInOrder)
{
        std::vector<std::filesystem::path> entries;
        for (auto const& f : activeInOrder)
            if (auto it = pkg.manifest.buildConfig.featureIncludeDirs.find(f);
                it != pkg.manifest.buildConfig.featureIncludeDirs.end())
                entries.insert(entries.end(), it->second.begin(), it->second.end());
        if (entries.empty()) return;
        auto& listed = pkg.manifest.buildConfig.includeDirs;
        for (auto const& e : entries)
            if (std::ranges::find(listed, std::filesystem::path(e)) == listed.end()) listed.push_back(e);
        const bool published = !pkg.publicUsage.includeDirs.empty() || !pkg.publicUsage.includeDirsAfter.empty();
        const auto privateExpanded = expandPrivateIncludeDirs(state, pkg.root, pkg.manifest);
        for (auto const& d : expandEntries(state, pkg.root, entries)) {
            if (!state.appendUniquePath(pkg.privateBuild.includeDirs, d)) continue;
            if (std::ranges::find(privateExpanded, d) == privateExpanded.end())
                pkg.publicUsage.includeDirs.push_back(d);
        }
        const auto& m = pkg.manifest;
        if (!published && !pkg.publicUsage.includeDirs.empty())
            pkg.publicUsage.interfacePackages.push_back(
                m.package.namespace_.empty() || m.package.name.starts_with(m.package.namespace_ + ".")
                    ? m.package.name : m.package.namespace_ + "." + m.package.name);
}

// The place in the graph `source` states for itself: its features, what it provides, claims and requires, and the
// tools it names for a run. The tools of its build have nothing to do for a library that is built.
static void keep_place(mcpp::manifest::Manifest& into, const mcpp::manifest::Manifest& source) {
    into.featuresMap = source.featuresMap;
    into.featureDescriptions = source.featureDescriptions;
    into.featureMutexGroups = source.featureMutexGroups;
    into.featureMutexGroupOwnerErrors = source.featureMutexGroupOwnerErrors;
    into.featureProvides = source.featureProvides;
    into.featureRequires = source.featureRequires;
    into.buildConfig.featureDefines = source.buildConfig.featureDefines;

    into.provides = source.provides;
    into.exclusive = source.exclusive;
    into.requires_ = source.requires_;
    into.privateRequires = source.privateRequires;
    into.capabilityDefaults = source.capabilityDefaults;

    into.xlings = source.xlings;
    const auto of_its_build = [&](const std::string& tool) {
        return source.xlings.when_of(tool) == mcpp::manifest::ToolWhen::Build; };
    std::erase_if(into.xlings.deps, of_its_build);
    for (auto& [_, tools] : into.xlings.featureDeps) std::erase_if(tools, of_its_build);
}

// What `source` says its code asks of the target it is linked for, and of the machine it runs on.
static void keep_code_requirements(mcpp::manifest::Manifest& into, const mcpp::manifest::Manifest& source) {
    into.kernelAbiRequiresInterfaces = source.kernelAbiRequiresInterfaces;
    into.featureRequiresAbiThreads = source.featureRequiresAbiThreads;
    into.featureRequiresAbiExceptions = source.featureRequiresAbiExceptions;
    into.targetFeatureRequiresAbiThreads = source.targetFeatureRequiresAbiThreads;
    into.targetFeatureRequiresAbiExceptions = source.targetFeatureRequiresAbiExceptions;
    into.requiresAbiThreads = source.requiresAbiThreads;
    into.requiresAbiExceptions = source.requiresAbiExceptions;
    into.targetRequiresAbiThreads = source.targetRequiresAbiThreads;
    into.targetRequiresAbiExceptions = source.targetRequiresAbiExceptions;

    auto& runtime = into.runtimeConfig;
    runtime.dlopenLibs = source.runtimeConfig.dlopenLibs;
    runtime.capabilities = source.runtimeConfig.capabilities;
    runtime.provides = source.runtimeConfig.provides;
    runtime.providerOverrides = source.runtimeConfig.providerOverrides;
    runtime.requirements = source.runtimeConfig.requirements;
}

// Images were made for a target of their own and have met there what their code asks of one: its layers (`mcpp:`)
// and its ABI. A program of a system that calls them supplies neither.
static void drop_code_requirements(mcpp::manifest::Manifest& into) {
    mcpp::manifest::Manifest none;
    none.runtimeConfig.provides = into.runtimeConfig.provides;
    none.runtimeConfig.providerOverrides = into.runtimeConfig.providerOverrides;
    keep_code_requirements(into, none);
    const auto layer = [](const std::string& name) { return name.starts_with("mcpp:"); };
    std::erase_if(into.requires_, layer);
    for (auto& [_, names] : into.featureRequires) std::erase_if(names, layer);
    into.privateRequires.clear();
}

std::expected<void, std::string> replace_package(PrepareState& state, std::size_t i,
                                                 const std::filesystem::path& root,
                                                 mcpp::manifest::Manifest manifest, PackageCode code) {
    keep_place(manifest, state.packages[i].manifest);
    if (code == PackageCode::Linked) keep_code_requirements(manifest, state.packages[i].manifest);
    else drop_code_requirements(manifest);
    withdraw_link_flags(state, i);
    for (auto& [_, record] : state.resolved)
        if (record.depIndex + 1 == i) record.linkFlagsAdded.clear();
    auto& slot = *state.dep_manifests[i - 1];
    slot = std::move(manifest);
    auto pkg = makePackageRoot(state, root, slot);
    if (!pkg) return std::unexpected(pkg.error());
    state.packages[i] = std::move(*pkg);
    return {};
}

} // namespace mcpp::build
