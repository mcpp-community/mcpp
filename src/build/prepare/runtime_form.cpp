// runtime_form.cpp -- P13: the form of the run-time each image takes, where the
// target's C library is a package of the graph (SPEC-002 §2.5).
//
// Such a package either is compiled here, with the image, or supplies its
// library built, in the forms its `[[runtime.artifacts]]` state. The contract of
// an image's role chooses between them (docs/20): an image that holds the
// run-time takes the archive, one that uses the process's takes the shared
// library, which is placed beside it. The C library and the C++ run-time are one
// library there, so what the contract says of the second it says of both.
//
// And where a platform's link writes no run path, every image a program needs is
// placed beside that program, whichever directory of the build it is in.

module mcpp.build.prepare;
import :state;

import std;
import mcpp.build.distribution;
import mcpp.build.flags;
import mcpp.build.linked_files;
import mcpp.build.plan;
import mcpp.build.refusal;
import mcpp.manifest;
import mcpp.modgraph.graph;
import mcpp.pack.prebuilt;
import mcpp.runtime.elf;
import mcpp.toolchain.triple;

namespace mcpp::build {

namespace {

namespace dist = mcpp::build::dist;
namespace fs = std::filesystem;
using Built = BuildPlan::BuiltRuntime;
using mcpp::toolchain::triple::Triple;

std::string id_of(const mcpp::modgraph::PackageRoot& p) {
    return std::format("{}@{}", p.manifest.package.name, p.manifest.package.version);
}

fs::path* file_of(Built& built, std::string_view role) {
    if (role == "static-library") return &built.archive;
    if (role == "shared-library") return &built.shared;
    if (role == "nonshared-library") return &built.beside;
    if (role == "compat-library") return &built.compat;
    return nullptr;
}

// The files the package states for this target, each by its role. A package
// that names none is compiled here; one written by `mcpp pack` states its own
// link line.
std::expected<Built, std::string> stated_forms(const mcpp::modgraph::PackageRoot& pkg, const Triple& target) {
    Built built;
    if (mcpp::pack::is_distribution_package(pkg.manifest)) return built;
    for (auto const& a : pkg.manifest.runtimeConfig.artifacts) {
        const auto abi = mcpp::toolchain::triple::parse(a.abi);
        auto* place = file_of(built, a.role);
        if (!abi || abi->str() != target.str() || !place) continue;
        const auto file = (a.path.is_absolute() ? a.path : pkg.root / a.path).lexically_normal();
        std::error_code ec;
        if (!fs::is_regular_file(file, ec)) {
            refusal::record(refusal::Code::TargetBase);
            return std::unexpected(std::format("'{}' states the {} of {} as {}, which is not there",
                                               id_of(pkg), a.role, target.str(), file.string()));
        }
        *place = file;
    }
    if (built.present()) built.package = id_of(pkg);
    return built;
}

bool needs(const fs::path& image, const std::string& name) {
    const auto facts = mcpp::runtime::elf::inspect_elf_runtime(image);
    return facts && std::ranges::contains(facts->needed, name);
}

// The archives of packages made earlier may name what the headers no longer
// declare; code compiled here cannot, so its links do not take those names.
bool links_a_packaged_archive(const PrepareState& state) {
    return std::ranges::any_of(state.packages, [](auto const& p) {
        return !p.buildTimeOnly && mcpp::pack::is_distribution_package(p.manifest)
            && std::ranges::any_of(linked_files(p.manifest, p.root),
                                   [](auto const& f) { return f.extension() == ".a"; });
    });
}

using Files = std::vector<BuildPlan::DeployFile>;

void place(Files& files, const fs::path& source, const fs::path& dest) {
    if (source != dest && !std::ranges::any_of(files, [&](auto const& f) { return f.dest == dest; }))
        files.push_back({{source}, dest});
}

// The link group of a workspace's member that a unit belongs to, whose files are
// placed beside the member's programs; null for the plan's own.
BuildPlan::LinkGroup* member_group_of(BuildPlan& plan, const LinkUnit& lu) {
    if (lu.linkGroup < 0) return nullptr;
    auto& group = plan.linkGroups[static_cast<std::size_t>(lu.linkGroup)];
    return group.linkOnly ? nullptr : &group;
}

// Beside every program and library that uses it: the loader looks there. The
// program of a dependency in a workspace is written to that package's own
// directory and placed beside each member's that ships it.
void place_run_time(BuildPlan& plan) {
    auto const& built = plan.builtRuntime;
    std::set<fs::path> users;
    for (auto const& lu : plan.linkUnits) {
        if (!std::ranges::contains(built.sharedBy, lu.kind)) continue;
        users.insert(lu.output);
        auto* group = member_group_of(plan, lu);
        place(group ? group->runtimeDeployFiles : plan.runtimeDeployFiles, built.shared,
              lu.output.parent_path() / built.sharedName);
    }
    for (auto& group : plan.linkGroups)
        for (auto const& p : group.placements)
            if (users.contains(p.source))
                place(group.runtimeDeployFiles, built.shared, p.dest.parent_path() / built.sharedName);
}

// The shared libraries of this plan that a unit's link reaches.
std::vector<const LinkUnit*> libraries_of(const BuildPlan& plan, const LinkUnit& unit) {
    std::vector<const LinkUnit*> out, work{&unit};
    while (!work.empty()) {
        const auto* at = work.back();
        work.pop_back();
        for (auto const& lu : plan.linkUnits)
            if (lu.kind == LinkUnit::SharedLibrary && std::ranges::contains(at->implicitInputs, lu.output)
                && !std::ranges::contains(out, &lu)) {
                out.push_back(&lu);
                work.push_back(&lu);
            }
    }
    return out;
}

// A test of a subdirectory of `tests/` is written to a directory of its own
// (`bin/<sub>/`). A driver's link gives it the way back to the libraries of
// `bin/` as a run path (`append_shared_image`); a platform that runs the linker
// itself writes none, so they are placed beside it.
void place_where_no_run_path_is_written(const PrepareState& state, BuildPlan& plan) {
    if (!state.platform.active || state.platform.fields.link.driver.value != "lld") return;
    for (auto const& lu : plan.linkUnits) {
        if (lu.kind != LinkUnit::TestBinary && lu.kind != LinkUnit::Binary) continue;
        const auto dir = lu.output.parent_path();
        auto* group = member_group_of(plan, lu);
        auto& files = group ? group->runtimeDeployFiles : plan.runtimeDeployFiles;
        auto const& carried = group ? group->carriedImages : plan.carriedImages;
        // A member's libraries are placed beside its programs already.
        const auto placed = [&](const fs::path& dest) {
            return group && std::ranges::any_of(group->placements, [&](auto const& p) { return p.dest == dest; });
        };
        for (auto const* library : libraries_of(plan, lu))
            if (const auto dest = dir / library->output.filename(); !placed(dest))
                place(files, library->output, dest);
        for (std::size_t i = 0, stated = files.size(); i < stated; ++i) {
            const auto source = files[i].sources.front();
            if (std::ranges::contains(carried, source)) place(files, source, dir / files[i].dest.filename());
        }
    }
}

// A statement the target's run-time cannot meet stops before compiling. A
// default does not: a shared library then holds its own.
std::expected<void, std::string>
refuse_absent_form(const PrepareState& state, const BuildPlan& plan, const Triple& target,
                   const dist::RoleContracts& contracts) {
    struct Row { LinkUnit::Kind kind; dist::Contract contract; bool stated; std::string_view what; };
    const Row rows[] = {{LinkUnit::Binary, contracts.program, contracts.programStated, "programs"},
                        {LinkUnit::TestBinary, contracts.tests, contracts.testsStated, "tests"},
                        {LinkUnit::SharedLibrary, contracts.shared, contracts.sharedStated, "shared libraries"}};
    const auto* row = std::ranges::find_if(rows, [&](auto const& r) {
        return r.stated && r.contract == dist::Contract::ToolchainCoupled
            && std::ranges::any_of(plan.linkUnits, [&](auto const& lu) { return lu.kind == r.kind; });
    });
    if (row == std::end(rows)) return {};
    refusal::record(refusal::Code::RuntimeFormAbsent);
    std::string suppliers;
    for (auto i : state.layerProviderIndices)
        suppliers += (suppliers.empty() ? "'" : ", '") + id_of(state.packages[i]) + "'";
    const bool built = plan.builtRuntime.present();
    return std::unexpected(std::format(
        "cxx_runtime = \"toolchain-coupled\" gives this build's {} the run-time that a process holds "
        "once, and here {} has it in the static form only: {}.\n"
        "       {}, or remove the statement, and each image holds its own.",
        row->what, target.str(),
        built ? std::format("'{}' states no shared library for this target", plan.builtRuntime.package)
              : std::format("its layers are compiled here, from {}", suppliers),
        built ? std::string("Build for an architecture that has the shared form")
              : std::string("Take the layers from the target's base package, which has both forms (no "
                            "`sysroot = \"source\"`, and no other supplier of a layer)")));
}

} // namespace

void place_beside(BuildPlan& plan, const LinkUnit& lu, const fs::path& source) {
    auto* group = member_group_of(plan, lu);
    place(group ? group->runtimeDeployFiles : plan.runtimeDeployFiles, source,
          lu.output.parent_path() / source.filename());
}

std::expected<void, std::string> step13_built_runtime(PrepareState& state, BuildContext& ctx) {
    auto& plan = ctx.plan;
    place_where_no_run_path_is_written(state, plan);
    if (!state.tc || !state.resolvedTargetSide.cAbi.fromGraph() || !state.cLayerProviderIndex) return {};
    const auto target = mcpp::toolchain::triple::parse(state.tc->targetTriple);
    if (!target) return {};
    auto forms = stated_forms(state.packages[*state.cLayerProviderIndex], *target);
    if (!forms) return std::unexpected(forms.error());
    plan.builtRuntime = std::move(*forms);
    auto& built = plan.builtRuntime;
    if (!built.compat.empty() && !links_a_packaged_archive(state)) built.compat.clear();
    if (!built.shared.empty()) {
        const auto facts = mcpp::runtime::elf::inspect_elf_runtime(built.shared);
        built.sharedName = facts && !facts->soname.empty() ? facts->soname : built.shared.filename().string();
        auto uses = [&](const fs::path& image) { return needs(image, built.sharedName); };
        built.carriedUse = std::ranges::any_of(plan.carriedImages, uses)
            || std::ranges::any_of(plan.linkGroups, [&](auto const& g) {
                   return std::ranges::any_of(g.carriedImages, uses);
               });
    }
    const auto contracts = role_contracts_of(plan);
    if (built.shared.empty())
        return target->loader_supplies_os() ? refuse_absent_form(state, plan, *target, contracts)
                                            : std::expected<void, std::string>{};
    for (auto [kind, contract] : {std::pair{LinkUnit::Binary, contracts.program},
                                  std::pair{LinkUnit::TestBinary, contracts.tests},
                                  std::pair{LinkUnit::SharedLibrary, contracts.shared}})
        if (contract != dist::Contract::SelfContained) built.sharedBy.push_back(kind);
    place_run_time(plan);
    return {};
}

} // namespace mcpp::build
