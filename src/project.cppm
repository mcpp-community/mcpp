// mcpp.project — project/workspace location + workspace-dependency merging.
//
// Shared by the CLI layer and the pm subsystem (which previously kept a
// private copy of find_manifest_root to avoid importing mcpp.cli).
// Bodies moved verbatim from the CLI layer. Zero behavior change.

export module mcpp.project;

import std;
import mcpp.manifest;

namespace mcpp::project {

// A COMMAND RUN OUTSIDE A PROJECT says it in one sentence, with the two next
// steps (design 2026-11-27 §3.9.2): every command that needs a project uses
// these words, so a reader, a test and an agent meet one message.
export inline constexpr std::string_view kNoProject = "no mcpp.toml in the current directory or any parent";
export std::string no_project_message();

// Locate mcpp.toml by walking upward from cwd.
export std::optional<std::filesystem::path> find_manifest_root(std::filesystem::path start);

// Find the workspace root by walking upward from a member directory.
// Returns empty if no workspace root found.
export std::filesystem::path find_workspace_root(const std::filesystem::path& memberRoot);

// Merge workspace.dependencies into a member's deps (`x.workspace = true`).
//
// #224: this used to propagate only `version`, so a workspace-level
// `[workspace.dependencies] x = { path = "..." }` inherited by a member was
// silently treated as a version/index dep (empty version) and failed to
// resolve. Now the location fields (path/git/*) travel too — a dep spec is
// one of {version, path, git} so copying whichever the workspace declared
// is correct.
//
// `wsRoot` anchors a relative `path`: the workspace author wrote it
// relative to the WORKSPACE ROOT (where `[workspace.dependencies]` lives),
// not the inheriting member's own directory, so it is resolved to an
// absolute path here — downstream path-dep resolution (relative to the
// member root) then sees an already-absolute path and leaves it alone.
export void merge_workspace_deps(mcpp::manifest::Manifest& member,
                          const mcpp::manifest::Manifest& workspace,
                          const std::filesystem::path& wsRoot = {});

// Inherit the workspace root's `[indices]` when the member declares none.
// A relative `[indices].path` was written at the WORKSPACE ROOT, so it must
// resolve against `wsRoot` and not the member directory — otherwise every
// member needs its own `../`-prefixed copy of the same declaration (#224).
//
// Shared so every reader of `[indices]` sees the same effective map: the build
// path resolves dependencies through it, and `mcpp add` decides whether a
// package exists through it. Two copies of this rule is how the two ended up
// disagreeing about which packages are real.
export void inherit_workspace_indices(mcpp::manifest::Manifest& member,
                                      const mcpp::manifest::Manifest& workspace,
                                      const std::filesystem::path& wsRoot);

// Is `candidate` one of this workspace's declared members?
//
// The membership test is the workspace's OWN `members` list resolved against
// the workspace root — not "is this path under the workspace directory". A
// `path` dependency can live inside the tree without being a member (a vendored
// copy, an example, a scratch package), and a member's flags are exactly what
// it must not acquire.
export bool is_workspace_member(const mcpp::manifest::Manifest& workspace,
                                const std::filesystem::path& wsRoot,
                                const std::filesystem::path& candidate);

export void inherit_workspace_build(mcpp::manifest::Manifest& member,
                                    const mcpp::manifest::Manifest& workspace,
                                    const std::filesystem::path& wsRoot);

// The `[workspace.package]` half on its own — metadata, no paths, so no anchor
// argument. Second caller: a member reached as a sibling's `path` dependency,
// which may legally omit `version` because this table supplies it.
export void inherit_workspace_package(mcpp::manifest::Manifest& member,
                                      const mcpp::manifest::Manifest& workspace);

// ─── The workspace layer and the position reading (SPEC-004 §9.10) ──────────
//
// A workspace root speaks to its members through `[workspace.X]` (the layer,
// `WorkspaceConfig::layer`) and nothing else (W1). The merge rule is the key's,
// not the table's (W3): a scalar the member declared is the member's, a list
// appends with the workspace first, a named table (`profile.<name>`,
// `target.<triple>`) is merged key by key, conditional rows are inherited row
// by row ahead of the member's own, and a relative path is anchored at the
// manifest that wrote it (#224).
//
// The root's own `[toolchain]`, `[indices]`, `[profile.*]`, `[target.*]` and
// `[xlings]` still reach members by position where they have no
// `[workspace.X]` (mcpp.pm.compat.workspace_position), with the old merge and
// a warning.

// The workspace's `[xlings]` entries, for a member, at every position it is
// reached (W5): selected, a sibling's `path` dependency, a member of a
// git-hosted workspace, a host tool's sub-build root (#713).
//
// An xlings entry describes the environment a build runs in, so it is
// inherited without an opt-in; only dependencies, which are graph edges, need
// `.workspace = true` (`merge_workspace_deps`).
//
// The entries only: `[xlings.overrides]` is a root-position table
// (`inherit_workspace_xlings_overrides`). `reportPosition` is false for a
// member reached as a dependency of a build rooted in the same workspace, whose
// root already received these entries (R5).
export void inherit_workspace_xlings(mcpp::manifest::Manifest& member,
                                     const mcpp::manifest::Manifest& workspace,
                                     bool reportPosition = true);

// `[workspace.xlings.overrides]` and `[workspace.target.<sel>.xlings.overrides]`,
// and by position the root's own `[xlings.overrides]`, for a member that is
// the root of a build (mcpp#797, R4).
export void inherit_workspace_xlings_overrides(mcpp::manifest::Manifest& member,
                                               const mcpp::manifest::Manifest& workspace);

// The rows of `[workspace.target.<sel>]` -- `.build`, `.abi`, `.runtime` --
// for a member, at every position it is reached (W5), ahead of the member's
// own rows (W3). Their `.xlings` part is `inherit_workspace_xlings`'s.
// A relative path in them was written against the workspace root (#224).
export void inherit_workspace_layer_rows(mcpp::manifest::Manifest& member,
                                         const mcpp::manifest::Manifest& workspace,
                                         const std::filesystem::path& wsRoot);

// The tables only the root of a build reads -- `toolchain`, `indices`,
// `profile.<name>`, the scalar rows of `target.<triple>` -- for a member that
// is the root of one: selected by a command, or the root of a host tool's
// sub-build (#710). A member reached as somebody's dependency takes them from
// that build's root instead.
export void inherit_workspace_root_position(mcpp::manifest::Manifest& member,
                                            const mcpp::manifest::Manifest& workspace,
                                            const std::filesystem::path& wsRoot);

// The effective `[indices]` of a member, for a reader that needs only them
// (`mcpp add`, the index router): `[workspace.indices]` by name (W3), and the
// root's own `[indices]` by position where the root has no
// `[workspace.indices]` (COMPAT(workspace-position)). A relative `path` was
// written at the workspace root and is anchored there (#224).
void inherit_workspace_indices(mcpp::manifest::Manifest& member,
                               const mcpp::manifest::Manifest& workspace,
                               const std::filesystem::path& wsRoot);

// THE ROOT PACKAGE OF A WORKSPACE IS ONE OF ITS MEMBERS.
//
// A root that carries `[package]` beside `[workspace]` is selected as member
// `"."`, and it receives `[workspace.package]`, `[workspace.build]` and the
// workspace layer once, as every other member does, so that one manifest
// compiles the same way in every selection. Its own `[toolchain]`,
// `[target.*]`, ... are its own declarations and come first; its
// `[workspace.dependencies]` are merged explicitly by the caller.
//
// `asBuildRoot` is false when the package is reached as a dependency of a
// member's build: it then takes the workspace's entries and not its
// `[xlings.overrides]`, which belong to the build's root (R4).
export void inherit_as_root_package(mcpp::manifest::Manifest& root,
                                    const std::filesystem::path& wsRoot,
                                    bool asBuildRoot = true);

// EVERYTHING A MEMBER INHERITS FROM ITS WORKSPACE ROOT, IN ONE FUNCTION.
//
// There are two inheritance SITES in prepare_build — the command issued at the
// workspace root with `-p <member>`, and the command issued inside a member
// directory — and until this function existed they were two hand-copied lists
// of the same merges. A fifth key added to one of them is a defect that
// compiles, which is exactly how `[build]` came to be inherited by neither
// (#527 Bug 2).
//
// The discipline is stated on `WorkspaceInherited`: scalars are taken when the
// member did not DECLARE the key, vectors append with the workspace first, and
// dependencies keep their explicit `.workspace = true` opt-in because they are
// graph edges. The workspace layer follows the same rule (W3, above).
//
// `wsRoot` anchors relative paths: an `[indices].path` or a
// `[workspace.dependencies] path` was written against the WORKSPACE ROOT, and
// re-anchoring it to the member directory is #224.
export void inherit_workspace_config(mcpp::manifest::Manifest& member,
                                     const mcpp::manifest::Manifest& workspace,
                                     const std::filesystem::path& wsRoot);

// The `[workspace.build]` half on its own.
//
// SEPARATE BECAUSE IT HAS A SECOND CALLER. `inherit_workspace_config` runs for
// the manifest the command names; this runs additionally for every OTHER member
// pulled in as a `path` dependency — which is what workspace members are to each
// other, and therefore the ordinary case rather than an exotic one. Without the
// second call, `mcpp build -p appb` gave `appb` the workspace flags and gave the
// sibling `liba` none, while compiling both in the same command.
//
// `[workspace.package] standard` needs no second call: the standard is imposed
// graph-wide from the root for BMI-compatibility reasons, which is precisely
// why this gap stayed invisible until a `[build]` key became inheritable too.
export void inherit_workspace_build(mcpp::manifest::Manifest& member,
                                    const mcpp::manifest::Manifest& workspace,
                                    const std::filesystem::path& wsRoot);

// The required-field check, asked at the one point where it is answerable.
//
// `mcpp.manifest`'s parser cannot enforce `package.name` / `package.version` on
// a workspace member, because a member manifest carries no evidence that it is
// one. Deferring the check is not relaxing it: it runs here, after inheritance,
// and the message can name the workspace table that would have supplied the
// value — which the parser could not have done either.
export std::optional<std::string> workspace_inheritance_error(
    const mcpp::manifest::Manifest& member,
    const std::filesystem::path& memberDir);

// A `x.workspace = true` entry that no workspace resolved (#714).
//
// Inheritance replaces the entry with the workspace's declaration; an entry
// still marked afterwards names nothing. It used to fall through as a version
// dependency with an empty version, refused far downstream as "SemVer
// constraint '' ... run `mcpp index update`" -- an instruction about the index
// for a mistake in the manifest. Asked once, after inheritance, at each place a
// manifest enters a build: the root, a member built with `-p`, and every
// dependency load site. The two ways out are the two ways inheritance happens.
export std::optional<std::string>
unresolved_workspace_dependency_error(const mcpp::manifest::Manifest& m,
                                      const std::filesystem::path& manifestDir);

// THE EFFECTIVE MANIFEST OF A PROJECT DIRECTORY, FOR EVERY READER OUTSIDE
// `prepare_build`.
//
// `prepare_build` applies workspace inheritance where it loads the manifest a
// command names. Every other command that reads a project manifest (publish,
// pack routing, `emit xpkg`, `toolchain list`) used to call `manifest::load`
// directly and therefore saw the raw file: a member that omits `version`
// because `[workspace.package]` supplies it was refused, and a member without
// `[toolchain]` was reported against the global default while `mcpp build` in
// the same directory resolved the workspace's toolchain (#690, F5a and F6).
//
// The rule is the one `prepare_build` follows: a directory that its workspace
// lists as a member is loaded with `insideWorkspace` and receives
// `inherit_workspace_config` anchored at the workspace root, and the
// required-field check runs after inheritance. A workspace root that carries
// its own `[package]` receives the same inheritance as member `"."`
// (`inherit_as_root_package`). Any other directory is loaded as written.
export struct EffectiveManifest {
    mcpp::manifest::Manifest                manifest;       // after inheritance
    std::optional<mcpp::manifest::Manifest> workspace;      // set when `member`
    std::filesystem::path                   workspaceRoot;  // empty unless `member`
    bool                                    member = false;
};

export std::expected<EffectiveManifest, std::string>
load_effective_manifest(const std::filesystem::path& dir);

// One declared workspace member, with the identity its own manifest states.
//
// #725: `-p, --package <NAME>` promises a package (SPEC-001's `(namespace,
// name)`), so resolving it needs each member's OWN declaration, not only the
// directory `[workspace] members` names it with.
export struct WorkspaceMember {
    std::string            memberPath;  // as written in [workspace] members
    std::filesystem::path  dir;         // rootDir / memberPath
    std::string            namespace_;  // "" when undeclared, or unreadable
    std::string            name;        // "" when the manifest could not be
                                        // read -- such a member still matches
                                        // by directory or path (step 3 below)
};

// A member's qualified name the way SPEC-001 spells one: `<namespace>.<name>`.
// Meaningless (and not attempted by the resolver below) when the member
// declares no namespace -- SPEC-001 §3.1: an unnamespaced package's bare name
// already IS its full identity, so there is no separate dotted spelling to
// match against.
export std::string qualified_member_name(const WorkspaceMember& m);

// Every declared member, with its own package identity. Loaded the way a
// member is always loaded (`insideWorkspace = true`, so an omitted
// `package.version` is not refused here); a member whose manifest fails to
// parse keeps an empty name rather than aborting the listing, because `-p`
// still owes an answer about the members that DO parse.
export std::vector<WorkspaceMember>
workspace_members(const mcpp::manifest::Manifest& rootManifest,
                  const std::filesystem::path& rootDir);

// Resolve which member directory a workspace command acts on, for the
// single-member case. Shared by every `-p`/`--package` reader (build, test,
// run, emit, and prepare_build's own root-level switch, #725), so
// `build -p X` and `test -p X` always agree on what X means.
//
// A value is resolved in this order, because the option names a package
// (SPEC-001) and a directory is a fallback spelling docs/07 §5.3 has always
// documented:
//   1. a member's qualified name, `<namespace>.<name>` (only attempted for a
//      member that declares a namespace -- see `qualified_member_name`);
//   2. otherwise, a member's bare package name -- refused, naming every
//      match's qualified name, when two or more members share it;
//   3. otherwise, a member's path as written in `[workspace] members`, or its
//      directory's last segment. Two members sharing a directory basename
//      keep today's first-match selection (a script written against it keeps
//      working), with a warning naming the others and their paths.
// A value that is one member's package name (step 2) and a different
// member's directory (step 3) selects the step-2 member, with a warning
// naming the other member and its path.
//
// Returns:
//   - the member dir   when `package_filter` names a member,
//   - empty path       when no switch applies (not a workspace, or a rooted
//                      workspace with no filter → act on the root package),
//   - error            when the filter names no member, names more than one,
//                      or a *virtual* workspace is addressed with no filter
//                      (the caller must pick a member with -p or fan out with
//                      --workspace).
export std::expected<std::filesystem::path, std::string>
resolve_member_dir(const mcpp::manifest::Manifest& rootManifest,
                   const std::filesystem::path& rootDir,
                   std::string_view package_filter);

// Whether `-p <filter>` names this package itself: `.`, its name, its qualified name, or its directory.
export bool names_package(const mcpp::manifest::Package& package, const std::filesystem::path& dir, std::string_view filter);

// ─── Workspace plans (workspace design 2026-09-29 §15) ──────────────────────
//
// A command on a workspace selects members and plans them under one root: the
// root package of a rooted workspace when it is selected, and otherwise a
// virtual root that holds the values one plan shares. The functions below are
// shared by the command layer, which groups the selected members into plans,
// and by the planner, which builds each plan's root; both read the same list
// of root-position values, so a group and its root cannot disagree about it.

// A selected member's effective manifest: loaded as a member, with the
// workspace's configuration inherited, exactly as the planner loads the member
// it builds.
export std::expected<mcpp::manifest::Manifest, std::string>
load_member_manifest(const mcpp::manifest::Manifest& workspace,
                     const std::filesystem::path& wsRoot,
                     std::string_view memberPath);

// The values of a member's manifest that are one value per plan: the
// toolchain request and the target rows, the C++ standard, the graph-wide
// `[build]` keys (among them `linkage`, which chooses the C runtime every
// object is compiled against), the profiles and the indices. Members whose
// keys are equal are planned together; the key is a canonical string of those
// values and nothing else, so a member's own flags, sources and dependencies
// never separate it from another member.
//
// A conditional row's configuration values (`[target.<sel>.build]
// dialect_cxxflags`, `[target.<sel>.abi]`) count as they evaluate for this
// build (W4): `applies` answers whether a row's selector holds for the target
// the members are planned for, and it is the evaluator prepare uses
// (`cfgpred::matches` over `cfgpred::context_for`). Two members whose rows
// differ only on other targets therefore share a plan; without `applies` no
// row counts.
export std::string root_position_key(
        const mcpp::manifest::Manifest& m,
        const std::function<bool(std::string_view)>& applies = {});

// The root of a plan whose selected members do not include a rooted
// workspace's own package. It carries the root-position values of the first
// selected member, which every member of the plan shares (`root_position_key`),
// the workspace's own tables, and nothing a package owns: no sources, targets,
// dependencies, flags, hooks or build program. Its dependencies are the member
// edges the planner adds.
export mcpp::manifest::Manifest
virtual_workspace_root(const mcpp::manifest::Manifest& workspace,
                       const mcpp::manifest::Manifest& first,
                       const std::filesystem::path& wsRoot);

// The directory a member's products are placed in, below the configuration's
// `bin/` (workspace design 2026-09-29 §5.2): the member's package name, or
// `<namespace>.<name>` when another member of the workspace has the same
// name, or the workspace's own package has a program or a test of it, which is
// a file in `bin/` (mcpp#1176). That package, `"."`, keeps `bin/` itself
// (empty). Decided over the whole workspace, not over one selection, so a
// member's directory is the same whichever command built it.
export std::string product_directory_name(const std::vector<WorkspaceMember>& all,
                                          std::string_view memberPath,
                                          const std::set<std::string>& ownPrograms);

} // namespace mcpp::project

module :private;

import mcpp.ui;
import mcpp.diag;
import mcpp.libs.path_identity;
import mcpp.libs.toml;
import mcpp.pm.dep_spec;   // DefineDisagreement, recorded when workspace and member differ

namespace mcpp::project {

std::string no_project_message() {
    return std::format("{}\n  help: run it in a project, or create one: mcpp new <name>", kNoProject);
}

std::optional<std::filesystem::path> find_manifest_root(std::filesystem::path start) {
    auto p = std::filesystem::absolute(start);
    while (true) {
        if (std::filesystem::exists(p / "mcpp.toml")) return p;
        auto parent = p.parent_path();
        if (parent == p) return std::nullopt;
        p = parent;
    }
}

std::filesystem::path find_workspace_root(const std::filesystem::path& memberRoot) {
    auto p = memberRoot.parent_path();
    while (true) {
        if (std::filesystem::exists(p / "mcpp.toml")) {
            auto rel = std::filesystem::relative(memberRoot, p);
            auto m = mcpp::manifest::load(p / "mcpp.toml");
            if (m && m->workspace.present) {
                // Verify memberRoot is in members list
                for (auto& member : m->workspace.members) {
                    if (rel == std::filesystem::path(member)) return p;
                }
            } else if (!m) {
                // A ROOT THAT DOES NOT LOAD IS STILL THE ROOT (mcpp#1091): its
                // `[workspace] members` read as TOML list this member, so the
                // caller loads it and reports its error. Skipping it made the
                // member a package of its own, refused for what the workspace
                // was to give it (`missing required field 'package.version'`).
                if (auto doc = mcpp::libs::toml::parse_file(p / "mcpp.toml"))
                    if (auto members = doc->get_string_array("workspace.members"))
                        for (auto const& member : *members)
                            if (rel == std::filesystem::path(member)) return p;
            }
        }
        auto parent = p.parent_path();
        if (parent == p) break;
        p = parent;
    }
    return {};
}

void merge_workspace_deps(mcpp::manifest::Manifest& member,
                          const mcpp::manifest::Manifest& workspace,
                          const std::filesystem::path& wsRoot) {
    auto copy_from = [&](mcpp::manifest::DependencySpec& spec,
                         const mcpp::manifest::DependencySpec& wsSpec) {
        spec.version    = wsSpec.version;
        spec.path       = wsSpec.path;
        spec.git        = wsSpec.git;
        spec.gitRev     = wsSpec.gitRev;
        spec.gitRefKind = wsSpec.gitRefKind;
        // The features every member asks of it come first and a member's own
        // follow; `default-features` is the member's when it states one
        // (Cargo's rule). They were not copied, so a feature written in
        // [workspace.dependencies] was dropped without a word (mcpp#797, W2).
        std::vector<std::string> features = wsSpec.features;
        for (auto const& f : spec.features)
            if (std::ranges::find(features, f) == features.end()) features.push_back(f);
        spec.features = std::move(features);
        if (!spec.defaultFeaturesDeclared && wsSpec.defaultFeaturesDeclared) {
            spec.defaultFeatures = wsSpec.defaultFeatures;
            spec.defaultFeaturesDeclared = true;
        }
        if (!spec.tryPrebuilt) spec.tryPrebuilt = wsSpec.tryPrebuilt;
        // Assignable macros travel with the source. The workspace's value is
        // kept when both wrote the macro; a different member value is a
        // disagreement, and the member does not replace the workspace.
        auto defines = wsSpec.defines;
        for (auto const& [name, value] : spec.defines) {
            auto have = defines.find(name);
            if (have == defines.end()) defines.emplace(name, value);
            else if (have->second != value) {
                mcpp::pm::DefineDisagreement d;
                d.macro = name;
                d.workspace = have->second;
                d.member = value;
                d.decision = true;
                d.firstSite = "[workspace.dependencies]";
                spec.defineDisagreements.push_back(std::move(d));
            }
        }
        spec.defines = std::move(defines);
        for (auto const& d : wsSpec.defineDisagreements)
            spec.defineDisagreements.push_back(d);
        for (auto const& e : wsSpec.defineValueErrors)
            spec.defineValueErrors.push_back(e);
        if (!spec.path.empty() && !wsRoot.empty()) {
            std::filesystem::path p(spec.path);
            if (p.is_relative()) {
                spec.path = mcpp::libs::path_identity::key(wsRoot / p);
            }
        }
        spec.inheritWorkspace = false;
    };
    auto merge_map = [&](std::map<std::string, mcpp::manifest::DependencySpec>& deps) {
        for (auto& [name, spec] : deps) {
            if (!spec.inheritWorkspace) continue;
            // Try exact key match first
            auto it = workspace.workspace.dependencies.find(name);
            if (it != workspace.workspace.dependencies.end()) {
                copy_from(spec, it->second);
                continue;
            }
            // Try short name for default-ns deps
            auto shortIt = workspace.workspace.dependencies.find(spec.shortName);
            if (shortIt != workspace.workspace.dependencies.end()) {
                copy_from(spec, shortIt->second);
            }
        }
    };
    merge_map(member.dependencies);
    merge_map(member.devDependencies);
    merge_map(member.buildDependencies);
    for (auto& [feature, deps] : member.featureDeps) merge_map(deps);
    // AND EVERY CONDITIONAL TABLE. `[target.'cfg(...)'.dependencies]` is merged
    // into the maps above only when its predicate holds, which is after this
    // runs; an entry there written `workspace = true` kept its empty version
    // and resolved from the index, so a workspace's git dependency inherited
    // under a target selector became the published version of the same name
    // (measured in mcpp-language-server: `openkal-linux.workspace = true` under
    // `cfg(os = "linux")` resolved openkal-linux 0.17.0 beside a branch of
    // openkal that required another).
    for (auto& c : member.conditionalConfigs) {
        merge_map(c.dependencies);
        merge_map(c.devDependencies);
        merge_map(c.buildDependencies);
        for (auto& [feature, deps] : c.featureDeps) merge_map(deps);
    }
}

bool is_workspace_member(const mcpp::manifest::Manifest& workspace,
                                const std::filesystem::path& wsRoot,
                                const std::filesystem::path& candidate) {
    if (!workspace.workspace.present) return false;
    return std::ranges::any_of(workspace.workspace.members,
                               [&](auto const& m) { return mcpp::libs::path_identity::same(wsRoot / m, candidate); });
}

void inherit_workspace_package(mcpp::manifest::Manifest& member,
                                      const mcpp::manifest::Manifest& workspace) {
    const auto& inh = workspace.workspace.inherited;
    // `standardDeclared` and not `standard != "c++23"`: a member that
    // deliberately pins c++23 under a c++26 workspace must keep it, and that is
    // indistinguishable from the default without the bit.
    if (inh.standardDeclared && !member.package.standardDeclared) {
        // Every reading the parser derives from the key, from the one place that derives them:
        // `cppStandard` once kept the default beside an inherited spelling.
        (void)mcpp::manifest::state_standard(member, inh.standard);
    }
    if (member.package.version.empty())     member.package.version     = inh.version;
    if (member.package.license.empty())     member.package.license     = inh.license;
    if (member.package.description.empty()) member.package.description = inh.description;
    if (member.package.repo.empty())        member.package.repo        = inh.repo;
    if (member.package.authors.empty())     member.package.authors     = inh.authors;
    if (member.package.mcppFloor.empty())   member.package.mcppFloor   = inh.mcppFloor;
}

} // namespace mcpp::project

namespace mcpp::project::detail {

bool lists(std::span<const std::string> names, std::string_view name) {
    return std::ranges::find(names, name) != names.end();
}

// The position reading was used for `table`. A root without `[package]` has
// no other reading of these tables, so every use is reported; a root with one
// reads them as its own package's first, and only a member that actually
// received a value through the old rule is told.
//
// `report` is false where the value received changes nothing in the build: a
// member reached as a dependency of a build whose root is in the same
// workspace, which received the same entries itself (mcpp#797, R5). The use
// is still recorded for `mcpp why compat`.
void warn_position(const mcpp::manifest::Manifest& workspace,
                   const mcpp::manifest::Manifest& member,
                   std::string_view table, bool received, bool report = true) {
    const bool virtualRoot = workspace.package.name.empty();
    if (!virtualRoot && !received) return;
    const auto text = mcpp::pm::compat::position_warning(
        table, virtualRoot ? std::string_view{} : member.package.name);
    mcpp::pm::compat::record_use("workspace-position", workspace.sourcePath.string(),
                                 std::format("[{}] -> {}", table,
                                             virtualRoot ? std::string("every member")
                                                         : member.package.name),
                                 report);
    if (report) mcpp::diag::warning("manifest/workspace-position", text);
}

// `[xlings]` entries and `[target.<sel>.xlings]` rows from `top` and `rows`,
// for a member. The workspace's entries come first and a member's own
// declaration of the same package wins, the "nearer the artifact" rule of
// SPEC-004 §4.5; identity is `(namespace, name)`. Feature-gated entries do
// not travel: a feature belongs to the package that declares it. Neither does
// the emitter's per-platform view (`workspaceByPlatform`), so a published
// member's descriptor states only what the member itself declared. Returns
// whether the member received anything.
//
// TWO PARTS, TWO POSITIONS (mcpp#797, R4). The entries say which payloads a
// package needs and travel in every position (W5). `[xlings.overrides]` says
// where a payload comes from on THIS machine: it belongs to the root of a
// build, and a dependency stating one is refused (`dependency_override_
// refusal`). Copying the workspace's overrides into a member reached as a
// dependency made a workspace's own statement fail its own build.
enum class XlingsPart { Entries, Overrides };

bool merge_xlings(mcpp::manifest::Manifest& member,
                  const mcpp::manifest::XlingsConfig* top,
                  std::span<const mcpp::manifest::ConditionalConfig> rows,
                  XlingsPart part) {
    // `(namespace, name)`, the identity `mcpp.provider.address_set` defines,
    // spelled here from the same parser rather than imported. Importing that
    // module here makes GCC 16.1 fail with an internal compiler error
    // (segmentation fault) at `import mcpp.cli;` in src/main.cpp. Measured.
    auto package_key = [](std::string_view address) {
        const auto e = mcpp::manifest::parse_address(address);
        return (e.ns.empty() ? std::string("xim") : e.ns) + ":" + e.target;
    };
    std::set<std::string> own;
    for (auto const& a : member.xlings.deps) own.insert(package_key(a));
    for (auto const& cc : member.conditionalConfigs)
        for (auto const& a : cc.xlings.deps) own.insert(package_key(a));

    bool received = false;
    // Copies the entries of `from` whose package the member does not declare,
    // with the pin and the tier each address carries.
    auto take = [&](const mcpp::manifest::XlingsConfig& from,
                    mcpp::manifest::XlingsConfig& to) {
        if (part == XlingsPart::Overrides) {
            // `[xlings.overrides]` states where a payload comes from on THIS
            // machine, so a member built as the root of its own build takes
            // the workspace's statement unless it makes its own (mcpp#755).
            for (auto const& [pkg, o] : from.overrides)
                if (to.overrides.try_emplace(pkg, o).second) received = true;
            return;
        }
        std::vector<std::string> taken;
        for (auto const& a : from.deps) {
            if (own.contains(package_key(a))) continue;
            taken.push_back(a);
            const auto target = mcpp::manifest::parse_address(a).target;
            if (auto pin = from.workspace.find(target); pin != from.workspace.end())
                to.workspace.try_emplace(pin->first, pin->second);
            if (auto w = from.depWhen.find(a); w != from.depWhen.end())
                to.depWhen.try_emplace(a, w->second);
            if (from.onRequest.contains(a)) to.onRequest.insert(a);
        }
        received = received || !taken.empty();
        to.deps.insert(to.deps.begin(), taken.begin(), taken.end());
    };
    if (top) take(*top, member.xlings);

    std::vector<mcpp::manifest::ConditionalConfig> taken;
    for (auto const& cc : rows) {
        if (cc.xlings.deps.empty() && cc.xlings.overrides.empty()) continue;
        mcpp::manifest::ConditionalConfig row;
        row.predicate = cc.predicate;
        take(cc.xlings, row.xlings);
        if (!row.xlings.deps.empty() || !row.xlings.overrides.empty())
            taken.push_back(std::move(row));
    }
    member.conditionalConfigs.insert(member.conditionalConfigs.begin(),
                                     std::make_move_iterator(taken.begin()),
                                     std::make_move_iterator(taken.end()));
    return received;
}

// W3 for the tables only a build's root reads: `[workspace.toolchain]`,
// `[workspace.indices]`, `[workspace.profile.<name>]` and the scalar rows of
// `[workspace.target.<triple>]`.
void merge_layer_root_position(mcpp::manifest::Manifest& member,
                               const mcpp::manifest::Manifest& layer,
                               const std::filesystem::path& wsRoot,
                               const std::filesystem::path& wsManifest) {
    // A platform's entry: the member's own for that platform, else the
    // member's own `default`, else the workspace's. The member's `default`
    // is a statement about every platform, so it outranks the workspace's
    // platform entries too.
    auto& tc = member.toolchain;
    if (!tc.byPlatform.contains("default")) {
        for (auto const& [platform, spec] : layer.toolchain.byPlatform) {
            if (tc.byPlatform.contains(platform)) continue;
            tc.byPlatform[platform] = spec;
            if (auto it = layer.toolchain.localByPlatform.find(platform);
                it != layer.toolchain.localByPlatform.end())
                tc.localByPlatform[platform] = it->second;
            if (auto it = layer.toolchain.lineByPlatform.find(platform);
                it != layer.toolchain.lineByPlatform.end())
                tc.lineByPlatform[platform] = it->second;
            if (auto it = layer.toolchain.companionsByPlatform.find(platform);
                it != layer.toolchain.companionsByPlatform.end())
                tc.companionsByPlatform[platform] = it->second;
            tc.fileByPlatform[platform] = wsManifest;
        }
    }
    if (tc.bootstrap.empty() && !layer.toolchain.bootstrap.empty()) {
        tc.bootstrap = layer.toolchain.bootstrap;
        tc.bootstrapLine = layer.toolchain.bootstrapLine;
    }

    for (auto const& [name, idx] : layer.indices) {
        auto [it, inserted] = member.indices.try_emplace(name, idx);
        if (inserted && it->second.is_local() && it->second.path.is_relative())
            it->second.path = (wsRoot / it->second.path).lexically_normal();
    }

    for (auto const& [name, from] : layer.profiles) {
        auto [it, inserted] = member.profiles.try_emplace(name, from);
        if (inserted) continue;
        auto& to = it->second;
        if (!to.optDeclared && from.optDeclared) { to.optLevel = from.optLevel; to.optDeclared = true; }
        if (!to.debugDeclared && from.debugDeclared) {
            to.debug = from.debug; to.debugLines = from.debugLines; to.debugWritten = from.debugWritten;
            to.debugDeclared = true;
        }
        if (!to.ltoDeclared && from.ltoDeclared) { to.lto = from.lto; to.ltoDeclared = true; }
        if (!to.stripDeclared && from.stripDeclared) { to.strip = from.strip; to.stripDeclared = true; }
        if (!to.ndebugDeclared && from.ndebugDeclared) { to.ndebug = from.ndebug; to.ndebugDeclared = true; }
        if (!to.trimPathsDeclared && from.trimPathsDeclared) {
            to.trimPaths = from.trimPaths;
            to.trimPathsDeclared = true;
        }
        if (!to.bmiCutoffDeclared && from.bmiCutoffDeclared) {
            to.bmiCutoff = from.bmiCutoff;
            to.bmiCutoffDeclared = true;
        }
        if (!to.splitDebuginfoDeclared && from.splitDebuginfoDeclared) {
            to.splitDebuginfo = from.splitDebuginfo;
            to.splitDebuginfoDeclared = true;
        }
        if (!to.dependencyLinkageDeclared && from.dependencyLinkageDeclared) {
            to.dependencyLinkage = from.dependencyLinkage;
            to.dependencyLinkageDeclared = true;
        }
        if (!to.dependencyDebugDeclared && from.dependencyDebugDeclared) {
            to.dependencyDebug = from.dependencyDebug;
            to.dependencyDebugDeclared = true;
        }
        to.cflags.insert(to.cflags.begin(), from.cflags.begin(), from.cflags.end());
        to.cxxflags.insert(to.cxxflags.begin(), from.cxxflags.begin(), from.cxxflags.end());
        to.ldflags.insert(to.ldflags.begin(), from.ldflags.begin(), from.ldflags.end());
        to.dialectCxxflags.insert(to.dialectCxxflags.begin(), from.dialectCxxflags.begin(),
                                  from.dialectCxxflags.end());
    }

    for (auto const& [triple, from] : layer.targetOverrides) {
        auto [it, inserted] = member.targetOverrides.try_emplace(triple, from);
        if (inserted) continue;
        auto& to = it->second;
        if (to.toolchain.empty())  to.toolchain = from.toolchain;
        if (to.linkage.empty())    to.linkage = from.linkage;
        if (to.cxxRuntime.empty()) to.cxxRuntime = from.cxxRuntime;
        if (!to.sysrootDeclared && from.sysrootDeclared) {
            to.sysroot = from.sysroot;
            to.sysrootDeclared = true;
            to.sysrootProvides = from.sysrootProvides;
            to.sysrootLine = from.sysrootLine;
        }
        if (to.runUnder.empty()) {
            to.runUnder = from.runUnder;
            to.runUnderLine = from.runUnderLine;
        }
        if (to.minApiLevel == 0)   to.minApiLevel = from.minApiLevel;
        if (to.runner.empty())     to.runner = from.runner;
        for (auto const& [n, argv] : from.namedRunners) to.namedRunners.try_emplace(n, argv);
    }

    // The platform part of `[workspace.target.<sel>]` (SPEC-013 §13): the
    // workspace's tables merge first, so of two tables of one selector the
    // member's wins field by field; between selectors the more specific wins,
    // as for the other keys above. `[host]` is not a workspace table.
    member.platformOverrides.insert(member.platformOverrides.begin(),
                                    layer.platformOverrides.begin(),
                                    layer.platformOverrides.end());
}

} // namespace mcpp::project::detail

namespace mcpp::project {

void inherit_workspace_xlings(mcpp::manifest::Manifest& member,
                                     const mcpp::manifest::Manifest& workspace,
                                     bool reportPosition) {
    static const std::vector<mcpp::manifest::ConditionalConfig> none;
    using detail::XlingsPart;
    if (auto const* layer = workspace.layer.get()) {
        auto const& tables = workspace.workspace.layerTables;
        detail::merge_xlings(member,
                             detail::lists(tables, "xlings") ? &layer->xlings : nullptr,
                             detail::lists(tables, "target") ? layer->conditionalConfigs : none,
                             XlingsPart::Entries);
    }
    // COMPAT(workspace-position): the root's own [xlings] and [target.<sel>.xlings].
    const auto position = mcpp::pm::compat::position_tables(workspace);
    const bool top = detail::lists(position, "xlings");
    const bool rows = detail::lists(position, "target");
    if (!top && !rows) return;
    const bool received = detail::merge_xlings(member, top ? &workspace.xlings : nullptr,
                                               rows ? workspace.conditionalConfigs : none,
                                               XlingsPart::Entries);
    if (top && !workspace.xlings.deps.empty())
        detail::warn_position(workspace, member, "xlings", received, reportPosition);
}

void inherit_workspace_xlings_overrides(mcpp::manifest::Manifest& member,
                                               const mcpp::manifest::Manifest& workspace) {
    static const std::vector<mcpp::manifest::ConditionalConfig> none;
    using detail::XlingsPart;
    // `[workspace.xlings] archives`, a key of the whole run: the member's
    // statement, else the workspace's, its relative directories written
    // against the workspace root.
    auto inherit_archives = [&](const mcpp::manifest::XlingsConfig& from) {
        if (member.xlings.archivesStated || !from.archivesStated) return;
        const auto wsRoot = workspace.sourcePath.parent_path();
        member.xlings.archives.clear();
        for (auto const& d : from.archives) {
            const std::filesystem::path p = d;
            member.xlings.archives.push_back(p.is_absolute() ? d : (wsRoot / p).lexically_normal().string());
        }
        member.xlings.archivesStated = true;
    };
    if (auto const* layer = workspace.layer.get();
        layer && detail::lists(workspace.workspace.layerTables, "xlings"))
        inherit_archives(layer->xlings);
    if (auto const* layer = workspace.layer.get()) {
        auto const& tables = workspace.workspace.layerTables;
        detail::merge_xlings(member,
                             detail::lists(tables, "xlings") ? &layer->xlings : nullptr,
                             detail::lists(tables, "target") ? layer->conditionalConfigs : none,
                             XlingsPart::Overrides);
    }
    // COMPAT(workspace-position)
    const auto position = mcpp::pm::compat::position_tables(workspace);
    const bool top = detail::lists(position, "xlings");
    const bool rows = detail::lists(position, "target");
    if (!top && !rows) return;
    if (top) inherit_archives(workspace.xlings);
    const bool received = detail::merge_xlings(member, top ? &workspace.xlings : nullptr,
                                               rows ? workspace.conditionalConfigs : none,
                                               XlingsPart::Overrides);
    if (top && !workspace.xlings.overrides.empty())
        detail::warn_position(workspace, member, "xlings.overrides", received);
}

void inherit_workspace_layer_rows(mcpp::manifest::Manifest& member,
                                         const mcpp::manifest::Manifest& workspace,
                                         const std::filesystem::path& wsRoot) {
    auto const* layer = workspace.layer.get();
    if (!layer || layer->conditionalConfigs.empty()) return;
    auto anchor = [&](std::vector<std::filesystem::path>& dirs) {
        for (auto& d : dirs)
            if (d.is_relative()) d = (wsRoot / d).lexically_normal();
    };
    std::vector<mcpp::manifest::ConditionalConfig> rows;
    for (auto cc : layer->conditionalConfigs) {
        cc.xlings = {};
        cc.inheritedFrom = workspace.sourcePath.empty() ? wsRoot / "mcpp.toml" : workspace.sourcePath;
        anchor(cc.inputs.includeDirs);
        anchor(cc.inputs.includeDirsAfter);
        anchor(cc.inputs.privateIncludeDirs);
        anchor(cc.linkLibraryDirs);
        rows.push_back(std::move(cc));
    }
    member.conditionalConfigs.insert(member.conditionalConfigs.begin(),
                                     std::make_move_iterator(rows.begin()),
                                     std::make_move_iterator(rows.end()));
}

void inherit_workspace_root_position(mcpp::manifest::Manifest& member,
                                            const mcpp::manifest::Manifest& workspace,
                                            const std::filesystem::path& wsRoot) {
    if (auto const* layer = workspace.layer.get())
        detail::merge_layer_root_position(member, *layer, wsRoot, workspace.sourcePath);
    inherit_workspace_xlings_overrides(member, workspace);
    // COMPAT(workspace-position)
    const auto position = mcpp::pm::compat::position_tables(workspace);
    if (position.empty()) return;
    const auto received = mcpp::pm::compat::inherit_root_position_by_position(
        member, workspace, wsRoot, position);
    for (auto const& table : position) {
        if (table == "xlings") continue;
        detail::warn_position(workspace, member, table, detail::lists(received, table));
    }
}

void inherit_workspace_indices(mcpp::manifest::Manifest& member,
                               const mcpp::manifest::Manifest& workspace,
                               const std::filesystem::path& wsRoot) {
    if (auto const* layer = workspace.layer.get())
        for (auto const& [name, idx] : layer->indices) {
            auto [it, inserted] = member.indices.try_emplace(name, idx);
            if (inserted && it->second.is_local() && it->second.path.is_relative())
                it->second.path = (wsRoot / it->second.path).lexically_normal();
        }
    const std::vector<std::string> indices{"indices"};
    if (!detail::lists(mcpp::pm::compat::position_tables(workspace), "indices")) return;
    const auto received = mcpp::pm::compat::inherit_root_position_by_position(
        member, workspace, wsRoot, indices);
    detail::warn_position(workspace, member, "indices", !received.empty());
}

void inherit_as_root_package(mcpp::manifest::Manifest& root,
                                    const std::filesystem::path& wsRoot,
                                    bool asBuildRoot) {
    if (!root.workspace.present || root.package.name.empty()) return;
    if (root.inheritedAsRootPackage) return;
    root.inheritedAsRootPackage = true;
    const auto workspace = root;
    inherit_workspace_package(root, workspace);
    inherit_workspace_build(root, workspace, wsRoot);
    if (auto const* layer = workspace.layer.get()) {
        static const std::vector<mcpp::manifest::ConditionalConfig> none;
        auto const& tables = workspace.workspace.layerTables;
        detail::merge_layer_root_position(root, *layer, wsRoot, workspace.sourcePath);
        inherit_workspace_layer_rows(root, workspace, wsRoot);
        detail::merge_xlings(root,
                             detail::lists(tables, "xlings") ? &layer->xlings : nullptr,
                             detail::lists(tables, "target") ? layer->conditionalConfigs : none,
                             detail::XlingsPart::Entries);
        if (asBuildRoot)
            detail::merge_xlings(root,
                                 detail::lists(tables, "xlings") ? &layer->xlings : nullptr,
                                 detail::lists(tables, "target") ? layer->conditionalConfigs : none,
                                 detail::XlingsPart::Overrides);
    }
}

void inherit_workspace_config(mcpp::manifest::Manifest& member,
                                     const mcpp::manifest::Manifest& workspace,
                                     const std::filesystem::path& wsRoot) {
    merge_workspace_deps(member, workspace, wsRoot);
    inherit_workspace_root_position(member, workspace, wsRoot);
    inherit_workspace_xlings(member, workspace);
    inherit_workspace_layer_rows(member, workspace, wsRoot);

    // The two halves, each with a second caller of its own: a member reached
    // as a sibling.s `path` dependency needs both, at two different points.
    // (The "still missing after inheritance" refusal is
    //  `workspace_inheritance_error`, called by each site.)
    inherit_workspace_package(member, workspace);
    inherit_workspace_build(member, workspace, wsRoot);
}

void inherit_workspace_build(mcpp::manifest::Manifest& member,
                                    const mcpp::manifest::Manifest& workspace,
                                    const std::filesystem::path& wsRoot) {
    const auto& inh = workspace.workspace.inherited;
    if (!inh.buildPresent) return;
    auto& b = member.buildConfig;
    const auto& w = inh.build;
    {
        auto prepend = [](auto& dst, const auto& src) {
            if (src.empty()) return;
            dst.insert(dst.begin(), src.begin(), src.end());
        };
        prepend(b.cflags,   w.cflags);
        prepend(b.cxxflags, w.cxxflags);
        prepend(b.ldflags,  w.ldflags);
        prepend(b.defines,  w.defines);
        prepend(b.dialectCxxflags, w.dialectCxxflags);
        // Where each inherited value was written, for the diagnostics that
        // name a key (WS3): a word the workspace states is the workspace's.
        for (auto const& [key, src] : {
                 std::pair{"cflags", &w.cflags}, std::pair{"cxxflags", &w.cxxflags},
                 std::pair{"ldflags", &w.ldflags}, std::pair{"defines", &w.defines},
                 std::pair{"dialect_cxxflags", &w.dialectCxxflags}}) {
            if (src->empty()) continue;
            auto& rec = b.inheritedFromWorkspace[key];
            rec.insert(rec.end(), src->begin(), src->end());
        }
        // A RELATIVE INCLUDE DIRECTORY IN THE WORKSPACE MANIFEST WAS WRITTEN
        // AGAINST THE WORKSPACE ROOT, and every member would otherwise resolve
        // it against its own directory.
        //
        // This is #224 for a new key: `[indices].path` and
        // `[workspace.dependencies] path` are anchored for exactly this reason,
        // and a third relative-path key that skipped it would silently point at
        // `<member>/shared/inc` for a directory that lives at
        // `<workspace>/shared/inc`. The failure is a missing header, three
        // members deep, naming neither the manifest that declared it nor the
        // root it was declared against.
        //
        // Anchored rather than refused: an absolute include directory is
        // already accepted by `expandIncludeDirs`, so the anchored form needs
        // no new handling downstream.
        auto anchored = [&](const std::vector<std::filesystem::path>& src) {
            std::vector<std::filesystem::path> out;
            out.reserve(src.size());
            for (auto const& d : src)
                out.push_back(d.is_absolute() ? d
                                              : (wsRoot / d).lexically_normal());
            return out;
        };
        prepend(b.includeDirs,        anchored(w.includeDirs));
        prepend(b.includeDirsAfter,   anchored(w.includeDirsAfter));
        prepend(b.privateIncludeDirs, anchored(w.privateIncludeDirs));
        if (b.cStandard.empty())            b.cStandard            = w.cStandard;
        if (b.linkage.empty())              b.linkage              = w.linkage;
        if (b.target.empty())               b.target               = w.target;
        if (b.cxxRuntime.empty())           b.cxxRuntime           = w.cxxRuntime;
        // The per-role values of `cxx_runtime = { tests, shared }` (mcpp#1091).
        if (b.cxxRuntimeTests.empty())      b.cxxRuntimeTests      = w.cxxRuntimeTests;
        if (b.cxxRuntimeShared.empty())     b.cxxRuntimeShared     = w.cxxRuntimeShared;
        // The keys of the whole run (SPEC-004 §2): the member's statement,
        // else the workspace's.
        if (!b.offline)                     b.offline              = w.offline;
        if (!b.allowHostToolsStated && w.allowHostToolsStated) {
            b.allowHostTools = w.allowHostTools;
            b.allowHostToolsStated = true;
        }
        if (b.dependencyLinkage.empty())    b.dependencyLinkage    = w.dependencyLinkage;
        if (b.macosDeploymentTarget.empty())
            b.macosDeploymentTarget = w.macosDeploymentTarget;
        if (b.iosDeploymentTarget.empty())
            b.iosDeploymentTarget = w.iosDeploymentTarget;
    }
}

std::optional<std::string> workspace_inheritance_error(
    const mcpp::manifest::Manifest& member,
    const std::filesystem::path& memberDir) {
    auto missing = [&](std::string_view field, std::string_view wsKey)
        -> std::optional<std::string> {
        return std::format(
            "{}: missing required field '{}', and the workspace root does not "
            "supply it either.\n"
            "       Declare it in the member, or once for every member:\n"
            "\n"
            "         [workspace.package]\n"
            "         {} = \"...\"",
            (memberDir / "mcpp.toml").string(), field, wsKey);
    };
    if (member.package.name.empty())
        return std::format("{}: missing required field 'package.name'. "
                           "A workspace cannot supply it: members do not share "
                           "a name.", (memberDir / "mcpp.toml").string());
    if (member.package.version.empty()) return missing("package.version", "version");
    return std::nullopt;
}

std::optional<std::string>
unresolved_workspace_dependency_error(const mcpp::manifest::Manifest& m,
                                      const std::filesystem::path& manifestDir) {
    auto first = [](const std::map<std::string, mcpp::manifest::DependencySpec>& deps)
        -> std::optional<std::string> {
        for (auto const& [name, spec] : deps)
            if (spec.inheritWorkspace) return name;
        return std::nullopt;
    };
    std::optional<std::string> name;
    std::string table;
    if ((name = first(m.dependencies)))           table = "dependencies";
    else if ((name = first(m.devDependencies)))   table = "dev-dependencies";
    else if ((name = first(m.buildDependencies))) table = "build-dependencies";
    for (auto it = m.featureDeps.begin(); !name && it != m.featureDeps.end(); ++it)
        if ((name = first(it->second))) table = std::format("feature-deps.{}", it->first);
    for (auto it = m.conditionalConfigs.begin(); !name && it != m.conditionalConfigs.end(); ++it) {
        const std::string at = std::format("target.{}", it->predicate);
        if ((name = first(it->dependencies)))           table = at + ".dependencies";
        else if ((name = first(it->devDependencies)))   table = at + ".dev-dependencies";
        else if ((name = first(it->buildDependencies))) table = at + ".build-dependencies";
    }
    if (!name) return std::nullopt;
    return std::format(
        "{}: [{}] {} = {{ workspace = true }}, but no workspace declares '{}'.\n"
        "       `workspace = true` is resolved against the [workspace.dependencies] "
        "of the workspace whose `members` list this package.\n"
        "       fix: list this package in that workspace's [workspace] members, "
        "or state the dependency's version, path or git source here.",
        (manifestDir / "mcpp.toml").string(), table, *name, *name);
}

std::expected<EffectiveManifest, std::string>
load_effective_manifest(const std::filesystem::path& dir) {
    const auto manifestPath = dir / "mcpp.toml";
    const auto wsRoot = find_workspace_root(std::filesystem::absolute(dir));
    if (wsRoot.empty()) {
        auto m = mcpp::manifest::load(manifestPath);
        if (!m) return std::unexpected(m.error().format());
        // A workspace root that is a package takes its own
        // [workspace.dependencies] as the planner's member "." does
        // (`load_member_manifest`); they were not merged here, so a reader of
        // the root's effective manifest saw `x.workspace = true` with no source.
        if (m->workspace.present) {
            const auto workspace = *m;
            merge_workspace_deps(*m, workspace, std::filesystem::absolute(dir));
        }
        inherit_as_root_package(*m, std::filesystem::absolute(dir));
        return EffectiveManifest{ std::move(*m), std::nullopt, {}, false };
    }
    auto m = mcpp::manifest::load(manifestPath, {.insideWorkspace = true});
    if (!m) return std::unexpected(m.error().format());
    auto ws = mcpp::manifest::load(wsRoot / "mcpp.toml");
    if (!ws) return std::unexpected(ws.error().format());
    inherit_workspace_config(*m, *ws, wsRoot);
    if (auto bad = workspace_inheritance_error(*m, dir))
        return std::unexpected(*bad);
    return EffectiveManifest{ std::move(*m), std::move(*ws), wsRoot, true };
}

std::string qualified_member_name(const WorkspaceMember& m) {
    return m.namespace_.empty() ? m.name : m.namespace_ + "." + m.name;
}

std::vector<WorkspaceMember>
workspace_members(const mcpp::manifest::Manifest& rootManifest,
                  const std::filesystem::path& rootDir) {
    std::vector<WorkspaceMember> out;
    out.reserve(rootManifest.workspace.members.size());
    for (auto& mp : rootManifest.workspace.members) {
        WorkspaceMember wm;
        wm.memberPath = mp;
        wm.dir = rootDir / mp;
        if (auto mm = mcpp::manifest::load(wm.dir / "mcpp.toml", {.insideWorkspace = true})) {
            wm.namespace_ = mm->package.namespace_;
            wm.name       = mm->package.name;
        }
        out.push_back(std::move(wm));
    }
    return out;
}

bool names_package(const mcpp::manifest::Package& package, const std::filesystem::path& dir, std::string_view filter) {
    if (package.name.empty() || filter.empty()) return false;
    if (filter == "." || filter == package.name) return true;
    if (!package.namespace_.empty() && filter == std::format("{}.{}", package.namespace_, package.name)) return true;
    const std::filesystem::path stated{filter};
    return stated.is_absolute() && mcpp::libs::path_identity::same(stated, dir);
}

std::expected<std::filesystem::path, std::string>
resolve_member_dir(const mcpp::manifest::Manifest& rootManifest,
                   const std::filesystem::path& rootDir,
                   std::string_view package_filter) {
    if (!rootManifest.workspace.present) return std::filesystem::path{};
    // "." and the rooted workspace's own package name select that package
    // (workspace design 2026-09-29 §7.1): it is a member of every command
    // that acts on the whole workspace, and `-p` names it like any other.
    if (names_package(rootManifest.package, rootDir, package_filter)) return rootDir;
    if (package_filter.empty()) {
        if (rootManifest.package.name.empty()) {
            return std::unexpected(std::string(
                "virtual workspace: specify -p <member> or --workspace"));
        }
        return std::filesystem::path{};  // rooted workspace, no filter → root
    }

    auto members = workspace_members(rootManifest, rootDir);

    // A directory stated in full is neither a name nor a path within the workspace: it names the
    // member whose directory it reaches.
    if (const std::filesystem::path stated{package_filter}; stated.is_absolute()) {
        namespace identity = mcpp::libs::path_identity;
        for (auto const& m : members)
            if (identity::same(stated, m.dir)) return m.dir;
    }

    // Step 1: the qualified name. Unique by construction (SPEC-001 §3.3 asks
    // a single index to keep `(namespace, name)` unique; two workspace
    // members sharing one is a manifest defect this resolver does not
    // adjudicate), so the first hit is taken without a warning.
    for (auto const& m : members)
        if (!m.namespace_.empty() && qualified_member_name(m) == package_filter)
            return m.dir;

    // Step 2: the bare package name, ignoring namespace.
    std::vector<std::size_t> byName;
    for (std::size_t i = 0; i < members.size(); ++i)
        if (!members[i].name.empty() && members[i].name == package_filter)
            byName.push_back(i);
    if (byName.size() > 1) {
        std::string names;
        for (auto i : byName)
            names += (names.empty() ? "" : ", ") + qualified_member_name(members[i]);
        return std::unexpected(std::format(
            "-p '{}' is ambiguous: it is the package name of {} members ({}). "
            "Write the qualified name (<namespace>.<name>) to select one.",
            package_filter, byName.size(), names));
    }

    // Step 3: the directory path or basename `[workspace] members` writes.
    // The path is compared as a path, so `./modules/base/`, and on Windows
    // `modules\base`, name the member written `modules/base`.
    auto as_path = [](std::string_view s) {
        auto p = std::filesystem::path(s).lexically_normal();
        return (!p.has_filename() && p.has_parent_path()) ? p.parent_path() : p;
    };
    const auto filterPath = as_path(package_filter);
    std::vector<std::size_t> byPath;
    for (std::size_t i = 0; i < members.size(); ++i) {
        auto basename = members[i].dir.filename().string();
        if (basename == package_filter || as_path(members[i].memberPath) == filterPath)
            byPath.push_back(i);
    }

    if (byName.size() == 1) {
        const auto& picked = members[byName.front()];
        if (!byPath.empty() && byPath.front() != byName.front()) {
            const auto& other = members[byPath.front()];
            mcpp::diag::warning("manifest", std::format(
                "-p '{}' is the package name of member '{}' ({}) and also the "
                "directory of member '{}' ({}); the package is selected. Write "
                "'{}' to select the other member.",
                package_filter, picked.memberPath, qualified_member_name(picked),
                other.memberPath, qualified_member_name(other), other.memberPath));
        }
        return picked.dir;
    }

    if (!byPath.empty()) {
        if (byPath.size() > 1) {
            std::string others;
            for (std::size_t k = 1; k < byPath.size(); ++k)
                others += std::format("{}'{}'", others.empty() ? "" : ", ",
                                      members[byPath[k]].memberPath);
            mcpp::diag::warning("manifest", std::format(
                "-p '{}' matches more than one member's directory; '{}' is "
                "selected (the first listed in [workspace] members). Also "
                "matched: {}.",
                package_filter, members[byPath.front()].memberPath, others));
        }
        return members[byPath.front()].dir;
    }

    std::string list;
    for (auto const& m : members) {
        auto label = m.name.empty() ? std::string("?")
                   : (m.namespace_.empty() ? m.name
                                            : std::format("{} ({})", m.name,
                                                          qualified_member_name(m)));
        list += std::format("\n  {} at '{}'", label, m.memberPath);
    }
    return std::unexpected(std::format(
        "workspace member '{}' not found. [workspace] members:{}",
        package_filter, list));
}

std::expected<mcpp::manifest::Manifest, std::string>
load_member_manifest(const mcpp::manifest::Manifest& workspace,
                     const std::filesystem::path& wsRoot,
                     std::string_view memberPath) {
    const auto dir = wsRoot / std::string(memberPath);
    if (memberPath == ".") {
        auto m = workspace;
        merge_workspace_deps(m, workspace, wsRoot);
        inherit_as_root_package(m, wsRoot);
        return m;
    }
    if (!std::filesystem::exists(dir / "mcpp.toml"))
        return std::unexpected(std::format(
            "workspace member '{}' has no mcpp.toml", memberPath));
    auto mm = mcpp::manifest::load(dir / "mcpp.toml", {.insideWorkspace = true});
    if (!mm) return std::unexpected(std::format(
        "workspace member '{}': {}", memberPath, mm.error().format()));
    // A relative `[indices].path` the member declares was written in the
    // member's directory. The plan's root is the workspace root, so the path
    // is anchored here, and two members that write the same relative path
    // for different trees have different root-position keys.
    for (auto& [_, idx] : mm->indices)
        if (idx.is_local() && idx.path.is_relative())
            idx.path = (dir / idx.path).lexically_normal();
    inherit_workspace_config(*mm, workspace, wsRoot);
    if (auto bad = workspace_inheritance_error(*mm, dir)) return std::unexpected(*bad);
    return std::move(*mm);
}

std::string root_position_key(
        const mcpp::manifest::Manifest& m,
        const std::function<bool(std::string_view)>& applies) {
    std::string s;
    auto field = [&](std::string_view name, std::string_view value) {
        s += name; s += '='; s += value; s += '\x1f';
    };
    auto list = [&](std::string_view name, const std::vector<std::string>& values) {
        s += name; s += '=';
        for (auto const& v : values) { s += v; s += '\x1e'; }
        s += '\x1f';
    };
    for (auto const& [platform, spec] : m.toolchain.byPlatform)
        field("toolchain." + platform, spec);
    for (auto const& [triple, e] : m.targetOverrides) {
        // A row with no scalar written (a `[target.<sel>.build]`-only header)
        // states no configuration; a row whose selector does not hold for
        // this build's target is not this build's.
        const bool written = !e.toolchain.empty() || !e.linkage.empty() || !e.cxxRuntime.empty()
            || e.sysrootDeclared || e.minApiLevel != 0 || !e.runner.empty()
            || !e.namedRunners.empty() || !e.runUnder.empty();
        if (!written || (applies && !applies(triple))) continue;
        field("target." + triple + ".toolchain", e.toolchain);
        field("target." + triple + ".linkage", e.linkage);
        field("target." + triple + ".cxx_runtime", e.cxxRuntime);
        field("target." + triple + ".sysroot", e.sysroot);
        list("target." + triple + ".sysroot.provides", e.sysrootProvides);
        list("target." + triple + ".run_under", e.runUnder);
        field("target." + triple + ".min_api", std::to_string(e.minApiLevel));
        list("target." + triple + ".runner", e.runner);
        for (auto const& [name, argv] : e.namedRunners)
            list("target." + triple + ".runners." + name, argv);
    }
    // The platform rows (SPEC-013 §4.5). A row that asks which platform is
    // selected cannot be decided before the platform is, so it always counts.
    for (auto const& o : m.platformOverrides) {
        if (applies && !applies(o.selector) && o.selector.find("platform") == std::string::npos)
            continue;
        field("platform", mcpp::manifest::platform::identity(o));
    }
    if (m.hostPlatform.platformSet) field("host.platform", mcpp::manifest::platform::identity(m.hostPlatform));
    field("standard", m.package.standard);
    auto const& b = m.buildConfig;
    auto dialect = b.dialectCxxflags;
    auto abiThreads = b.abiThreadsDeclared ? (b.abiThreads ? "1" : "0") : "-";
    std::string abiExceptions = b.abiExceptionsDeclared
        ? (b.abiExceptions ? "1" + b.abiExceptionsModel : "0") : "-";
    // `abi longjmp` joins the key WHERE IT IS DECLARED, and only there: this
    // key is a cross-version contract -- a project's plan stays current for an
    // engine of another release reading it -- so a project that does not state
    // the member keeps the key it had, and one that states it has a key an
    // engine that cannot read the member never wrote.
    std::string abiLongjmp = b.abiLongjmpDeclared ? b.abiLongjmpModel : std::string{};
    if (applies)
        for (auto const& cc : m.conditionalConfigs) {
            if (cc.dialectCxxflags.empty() && !cc.abiThreadsDeclared
                && !cc.abiExceptionsDeclared && !cc.abiLongjmpDeclared)
                continue;
            if (!applies(cc.predicate)) continue;
            dialect.insert(dialect.end(), cc.dialectCxxflags.begin(), cc.dialectCxxflags.end());
            if (cc.abiThreadsDeclared) abiThreads = cc.abiThreads ? "1" : "0";
            if (cc.abiExceptionsDeclared) abiExceptions = cc.abiExceptions ? "1" + cc.abiExceptionsModel : "0";
            if (cc.abiLongjmpDeclared) abiLongjmp = cc.abiLongjmpModel;
        }
    list("dialect_cxxflags", dialect);
    field("cxx_runtime", b.cxxRuntime);
    field("cxx_runtime_tests", b.cxxRuntimeTests);
    field("cxx_runtime_shared", b.cxxRuntimeShared);
    field("static_stdlib", b.staticStdlib ? "1" : "0");
    field("linkage", b.linkage);
    field("dependency_linkage", b.dependencyLinkage);
    field("target", b.target);
    field("macos_deployment_target", b.macosDeploymentTarget);
    field("ios_deployment_target", b.iosDeploymentTarget);
    field("abi_threads", abiThreads);
    field("abi_exceptions", abiExceptions);
    if (!abiLongjmp.empty()) field("abi_longjmp", abiLongjmp);
    field("accel", b.accel);
    field("bmi_schedule", b.bmiSchedule);
    // Joined where stated, as `abi longjmp` is: a project that states none keeps
    // the key an earlier engine wrote.
    if (!b.batchFetch.empty()) field("batch_fetch", b.batchFetch);
    if (!b.planLocks.empty()) field("plan_locks", b.planLocks);
    if (!b.lockWait.empty()) field("lock_wait", b.lockWait);
    if (!b.reproducibility.empty()) field("reproducibility", b.reproducibility);
    field("private_fragment", b.privateFragment);
    field("jobs", b.jobs);
    field("memory_threshold", b.memoryThreshold);
    field("cache", b.cacheMode);
    field("allow_host_libs", b.allowHostLibs ? "1" : "0");
    // The keys of the whole run (SPEC-004 §9 items 21, 22): a plan states its
    // root's, so members that differ in one are not one plan.
    field("offline", b.offline ? (*b.offline ? "1" : "0") : "-");
    list("allow_host_tools", b.allowHostToolsStated ? b.allowHostTools : std::vector<std::string>{"-"});
    field("platform_dependencies", b.platformDependencies);
    field("default_profile", b.defaultProfile);
    list("runner", b.runner);
    for (auto const& [name, r] : b.namedRunners)
        list("runners." + name + (r.longLived ? ".long" : ""), r.argv);
    field("run_exclusive", b.runExclusive ? "1" : "0");
    for (auto const& [name, pr] : m.profiles) {
        field("profile." + name, std::format("{}/{}/{}/{}/{}", pr.optLevel,
              pr.debug ? (pr.debugLines ? "lines" : "1") : "0", pr.lto ? 1 : 0, pr.strip ? 1 : 0,
              pr.dependencyLinkageDeclared ? pr.dependencyLinkage : std::string("-")));
        if (pr.dependencyDebugDeclared) field("profile." + name + ".dependency_debug", pr.dependencyDebug);
        list("profile." + name + ".cflags", pr.cflags);
        list("profile." + name + ".cxxflags", pr.cxxflags);
        list("profile." + name + ".ldflags", pr.ldflags);
        list("profile." + name + ".dialect_cxxflags", pr.dialectCxxflags);
    }
    for (auto const& [name, idx] : m.indices)
        field("index." + name, std::format("{}#{}#{}#{}#{}", idx.url, idx.rev, idx.tag,
                                            idx.branch, idx.path.generic_string()));
    for (auto const& [cap, pin] : m.capabilityPins) field("cap." + cap, pin);
    for (auto const& [tool, pin] : m.toolOverrides) field("tool." + tool, pin);
    return s;
}

mcpp::manifest::Manifest
virtual_workspace_root(const mcpp::manifest::Manifest& workspace,
                       const mcpp::manifest::Manifest& first,
                       const std::filesystem::path& wsRoot) {
    mcpp::manifest::Manifest v;
    v.sourcePath = wsRoot / "mcpp.toml";
    v.package.name = "workspace";
    v.package.version = "0.0.0";
    v.package.virtualRoot = true;
    v.package.standard = first.package.standard;
    v.package.standardDeclared = first.package.standardDeclared;
    v.language.standard = first.language.standard;
    v.cppStandard = first.cppStandard;
    v.toolchain = first.toolchain;
    v.targetOverrides = first.targetOverrides;
    v.platformOverrides = first.platformOverrides;
    v.hostPlatform = first.hostPlatform;
    v.indices = first.indices;
    v.profiles = first.profiles;
    v.capabilityPins = first.capabilityPins;
    v.toolOverrides = first.toolOverrides;
    v.workspace = workspace.workspace;
    v.xlings.subos = workspace.xlings.subos;
    v.xlings.subosDeclared = workspace.xlings.subosDeclared;
    // Where a payload comes from is a root-position statement, received from
    // `[workspace.xlings.overrides]` as the tables above are (mcpp#797, R4).
    v.xlings.overrides = first.xlings.overrides;
    v.xlings.archives = first.xlings.archives;
    v.xlings.archivesStated = first.xlings.archivesStated;
    auto& b = v.buildConfig;
    auto const& f = first.buildConfig;
    b.offline = f.offline;
    b.allowHostTools = f.allowHostTools;
    b.allowHostToolsStated = f.allowHostToolsStated;
    b.sourcesDeclared = true;
    b.runner = f.runner;
    b.namedRunners = f.namedRunners;
    b.runExclusive = f.runExclusive;
    b.jobs = f.jobs;
    b.bmiSchedule = f.bmiSchedule;
    b.batchFetch = f.batchFetch;
    b.planLocks = f.planLocks;
    b.lockWait = f.lockWait;
    b.reproducibility = f.reproducibility;
    b.privateFragment = f.privateFragment;
    b.accel = f.accel;
    b.staticStdlib = f.staticStdlib;
    b.cxxRuntime = f.cxxRuntime;
    b.cxxRuntimeTests = f.cxxRuntimeTests;
    b.cxxRuntimeShared = f.cxxRuntimeShared;
    b.target = f.target;
    b.dialectCxxflags = f.dialectCxxflags;
    b.abiThreads = f.abiThreads;
    b.abiThreadsDeclared = f.abiThreadsDeclared;
    b.abiExceptions = f.abiExceptions;
    b.abiExceptionsModel = f.abiExceptionsModel;
    b.abiExceptionsDeclared = f.abiExceptionsDeclared;
    b.abiLongjmpModel = f.abiLongjmpModel;
    b.abiLongjmpDeclared = f.abiLongjmpDeclared;
    b.allowHostLibs = f.allowHostLibs;
    b.macosDeploymentTarget = f.macosDeploymentTarget;
    b.iosDeploymentTarget = f.iosDeploymentTarget;
    b.defaultProfile = f.defaultProfile;
    b.linkage = f.linkage;
    b.dependencyLinkage = f.dependencyLinkage;
    b.cacheMode = f.cacheMode;
    b.platformDependencies = f.platformDependencies;
    // The member's conditional configuration rows, as rows: prepare evaluates
    // them against the target exactly as it would on the member, so a
    // `[target.<sel>.build] dialect_cxxflags` or `[target.<sel>.abi]` the
    // member declares (or inherits) reaches the build when the member is
    // planned under a virtual root (#786). Nothing a package owns travels.
    for (auto const& cc : first.conditionalConfigs) {
        if (cc.dialectCxxflags.empty() && !cc.abiThreadsDeclared
            && !cc.abiExceptionsDeclared && !cc.abiLongjmpDeclared)
            continue;
        mcpp::manifest::ConditionalConfig row;
        row.predicate = cc.predicate;
        row.dialectCxxflags = cc.dialectCxxflags;
        row.abiThreads = cc.abiThreads;
        row.abiThreadsDeclared = cc.abiThreadsDeclared;
        row.abiExceptions = cc.abiExceptions;
        row.abiExceptionsModel = cc.abiExceptionsModel;
        row.abiExceptionsDeclared = cc.abiExceptionsDeclared;
        row.abiLongjmpModel = cc.abiLongjmpModel;
        row.abiLongjmpDeclared = cc.abiLongjmpDeclared;
        v.conditionalConfigs.push_back(std::move(row));
    }
    return v;
}

std::string product_directory_name(const std::vector<WorkspaceMember>& all,
                                   std::string_view memberPath,
                                   const std::set<std::string>& ownPrograms) {
    if (memberPath == ".") return {};
    auto it = std::ranges::find_if(all, [&](const WorkspaceMember& m) {
        return m.memberPath == memberPath;
    });
    if (it == all.end() || it->name.empty()) {
        std::string s(memberPath);
        for (auto& c : s) if (c == '/' || c == '\\') c = '.';
        return s;
    }
    // Compared without case: a Windows or macOS file system gives two names
    // that differ only in case one directory.
    auto folded = [](std::string v) {
        for (auto& c : v) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return v;
    };
    const auto name = folded(it->name);
    const bool shared = std::ranges::count(all, name, [&](const WorkspaceMember& m) { return folded(m.name); }) > 1
                     || std::ranges::contains(ownPrograms, name, folded);
    return shared ? qualified_member_name(*it) : it->name;
}

} // namespace mcpp::project

