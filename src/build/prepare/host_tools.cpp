// host_tools.cpp -- what a host tool's store entry holds besides the tool: the
// tree it was built from, a user of the entry (mcpp#1025), and the shared
// objects of the graph it loads (mcpp#535). Declared in `:state`; the steps
// that build and publish a tool are in features.cpp.

module mcpp.build.prepare;
import :state;

import std;
import mcpp.build.plan;
import mcpp.build.source_digest;
import mcpp.build.tool_store;
import mcpp.build.unit_cache;   // stamp_of
import mcpp.build.unit_reads;
import mcpp.home;
import mcpp.libs.path_identity;
import mcpp.log;
import mcpp.manifest;
import mcpp.project;
import mcpp.toolchain.fingerprint;
import mcpplibs.os.fs;

namespace mcpp::build {

namespace fs = std::filesystem;

// The dependency closure a host tool's own build resolves (mcpp#874): its
// package's `[dependencies]`, transitively, read from the manifests. A path
// package is its version and the digest of its tree's content (mcpp#974), and
// is walked into; a git or index package is what the manifest asks for.
// Dev-dependencies are never in it: the tool's build builds no tests.
ToolClosure tool_closure(PrepareState& state, const fs::path& root, const mcpp::manifest::Manifest& manifest) {
    ToolClosure out;
    std::set<fs::path> seen{mcpp::libs::path_identity::resolved(root)};
    std::vector<std::pair<fs::path, mcpp::manifest::Manifest>> work{{root, manifest}};
    while (!work.empty()) {
        auto [dir, m] = std::move(work.back());
        work.pop_back();
        for (auto const& [name, spec] : m.dependencies) {
            if (!spec.git.empty()) {
                out.keys.push_back(std::format("{}@git.{}#{}", name, spec.git, spec.gitRev));
                continue;
            }
            if (spec.path.empty()) {
                out.keys.push_back(std::format("{}@{}", name, spec.version));
                continue;
            }
            const auto at = mcpp::libs::path_identity::given(dir / spec.path);
            auto dm = mcpp::manifest::load(at / "mcpp.toml", {.insideWorkspace = true});
            out.keys.push_back(std::format("{}@{}+path.{}", name, dm ? dm->package.version : std::string{},
                                           tree_digest(state, at, dm ? *dm : mcpp::manifest::Manifest{}).content.substr(0, 16)));
            if (dm && seen.insert(mcpp::libs::path_identity::resolved(at)).second) work.emplace_back(at, std::move(*dm));
        }
        out.trees.emplace_back(std::move(dir), std::move(m));
    }
    std::ranges::sort(out.keys);
    out.keys.erase(std::unique(out.keys.begin(), out.keys.end()), out.keys.end());
    std::string shapes;
    for (auto const& [dir, m] : out.trees) shapes += tree_digest(state, dir, m).shape + "\n";
    out.shape = mcpp::toolchain::hash_string(shapes);
    return out;
}

// What the build of a tool read (mcpp#1174), its plan having been built in `scratch`; nullopt when a tree was edited
// meanwhile: the tool serves this build, and its entry states no inputs, so the next one builds it from the edit.
std::optional<mcpp::build::tool_store::Inputs>
tool_inputs(PrepareState& state, const mcpp::build::BuildPlan& plan, const ToolClosure& closure, const fs::path& tree,
            const fs::path& scratch) {
    for (auto const& [dir, m] : closure.trees)
        if (source_tree_digest(dir, tree_digest_rows(dir), named_paths(dir, m)).content != tree_digest(state, dir, m).content)
            return std::nullopt;
    mcpp::build::tool_store::Inputs out;
    out.shape = closure.shape;
    // A step that is neither a compile nor a link reads what no record names.
    std::string_view unstated = !plan.actions.empty() ? "an action"
        : !plan.resourceUnits.empty() ? "a resource script"
        : !plan.carriedUnits.empty() ? "a generated interface"
        : !uses_of(plan.state_dir() / "uses.list", "host").empty() ? "a build program" : "";
    // What a version names, and what the build wrote, is not of the record.
    auto named = state.storeRoots;
    named.push_back(mcpp::home::root());
    named.push_back(scratch);
    std::error_code ec;
    std::set<fs::path> files;
    const auto deps = mcpp::build::unit_reads::ninja_deps(plan.outputDir / ".ninja_deps");
    for (auto const& unit : plan.compileUnits) {
        if (path_is_under_any(unit.source, named) || !fs::exists(plan.outputDir / unit.object, ec)) continue;
        files.insert(unit.source.lexically_normal());
        // An object placed from the package cache says nothing of what its compile read.
        const auto reads = mcpp::build::unit_reads::reads_of(plan.outputDir, unit.object, unit.source, deps);
        if (reads) files.insert(reads->begin(), reads->end());
        else if (unstated.empty()) unstated = "a unit placed from the package cache";
    }
    out.whole = unstated.empty();
    if (!out.whole)
        mcpp::log::verbose("tool", std::format("{} serves the tree it was built from alone: what {} read is not stated",
                                               mcpplibs::os::fs::generic_utf8(tree), unstated));
    // A member's manifest takes what its workspace's states.
    for (auto const& [dir, m] : closure.trees)
        if (const auto workspace = mcpp::project::find_workspace_root(dir); !workspace.empty())
            files.insert((workspace / "mcpp.toml").lexically_normal());
    // Relative where another checkout has its own: in a tree, or in a directory a tree's manifest names.
    std::vector<fs::path> own;
    for (auto const& [dir, m] : closure.trees) {
        own.push_back(dir);
        own.append_range(named_paths(dir, m));
        if (const auto workspace = mcpp::project::find_workspace_root(dir); !workspace.empty()) own.push_back(workspace);
    }
    for (auto const& file : files) {
        if (path_is_under_any(file, named)) continue;
        const bool relative = std::ranges::any_of(own, [&](const fs::path& p) {
            return mcpplibs::os::fs::within(file, p.lexically_normal());
        });
        const auto spelled = relative ? file.lexically_relative(tree.lexically_normal()) : file;
        out.reads.push_back({mcpplibs::os::fs::generic_utf8(spelled.empty() ? file : spelled),
                             mcpp::build::unit_cache::stamp_of(file).value_or(mcpp::build::unit_cache::Stamp{})});
    }
    return out;
}

void note_tool_reads(PrepareState& state, const fs::path& entry, const fs::path& tree) {
    if (tree.empty()) return;
    if (const auto inputs = mcpp::build::tool_store::stated_inputs(entry))
        for (auto const& file : mcpp::build::tool_store::files_of(*inputs, tree))
            state.toolReads.insert(mcpplibs::os::fs::generic_utf8(file));
}

std::filesystem::path tool_source_tree(const PrepareState& state, std::size_t depIdx) {
    if (depIdx < 1 || depIdx - 1 >= state.dep_cache_identities.size()
        || state.dep_cache_identities[depIdx - 1].sourceKind != "path")
        return {};
    const auto& id = state.dep_cache_identities[depIdx - 1];
    return id.sourceRef.empty() ? state.packages[depIdx].root : std::filesystem::path(id.sourceRef);
}

// THE TOOL IS AN IMAGE LIKE ANY OTHER (mcpp#535): what its link read from the
// sub-build's `bin/` it loads from beside itself (`$ORIGIN` is in its run
// path). The shared libraries of the graph it reaches -- through the link
// inputs of each, transitively -- and their run-time names are published with
// it. Before, the entry held the executable alone, and a tool over a `shared`
// package failed to start on a clean machine, or started with a library of the
// same name another installation had left in the environment.
std::vector<std::filesystem::path> tool_shared_objects(const mcpp::build::BuildPlan& plan,
                                                       const std::filesystem::path& goal) {
    std::vector<std::filesystem::path> out;
    std::vector<const LinkUnit*> work;
    for (auto const& lu : plan.linkUnits)
        if (lu.output == goal) work.push_back(&lu);
    std::set<std::filesystem::path> seen;
    while (!work.empty()) {
        const auto* at = work.back();
        work.pop_back();
        for (auto const& input : at->implicitInputs) {
            auto lu = std::ranges::find_if(plan.linkUnits, [&](const LinkUnit& u) {
                return u.kind == LinkUnit::SharedLibrary && u.output == input;
            });
            if (lu == plan.linkUnits.end() || !seen.insert(lu->output).second) continue;
            out.push_back(lu->output);
            for (auto const& alias : lu->runtimeAliases) out.push_back(alias);
            work.push_back(&*lu);
        }
    }
    return out;
}

} // namespace mcpp::build
