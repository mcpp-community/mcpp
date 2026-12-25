// mcpp.pm.dep_spec — package-management subsystem: dependency data model.
//
// Owns `DependencySpec` and the default-namespace constant. Pure value
// types — no IO, no parsing here. Parsing currently lives in
// `mcpp.manifest`; a follow-up PR-R5 will move the `[dependencies]` /
// `[dev-dependencies]` parsing here, alongside the namespaced subtable
// + flat + legacy-dotted forms already established in PR-A.
//
// See `.agents/docs/2026-05-08-pm-subsystem-architecture.md` for the
// full pm/ subsystem layout.

export module mcpp.pm.dep_spec;

import std;

export namespace mcpp::pm {

struct DependencyCoordinate {
    std::string namespace_;
    std::string shortName;

    auto operator<=>(const DependencyCoordinate&) const = default;
};

// One value written for an assignable macro (design 2026-12-08): a TOML
// integer, a TOML string, or `false`, the macro left undefined (mcpp#1096;
// the value of a macro whose declaration's default is `false`). Equality is
// the merge, and undefined is a value like any other. `true` is a feature;
// a floating literal is a string the author writes.
struct DefineValue {
    bool         integer = false;
    std::int64_t integerValue = 0;
    std::string  text;
    bool         undefined = false;
    bool operator==(const DefineValue&) const = default;
};

// The workspace and a member both wrote one macro, and the values differ.
// Reported when the edge is a decision; the member does not replace the
// workspace.
struct DefineDisagreement {
    std::string macro;
    DefineValue workspace;
    DefineValue member;
    // A decision disagreement is `define-decision`. Two requests of one
    // library edge are `define-conflict`.
    bool        decision = true;
    std::string firstSite;
    std::string secondSite;
};

// How a value is written in a diagnostic (SPEC-004 §8.2): an integer bare, a
// string quoted. The compile line carries the rendered word, suffix included.
std::string shown(const DefineValue& v) {
    if (v.undefined) return "false";
    return v.integer ? std::to_string(v.integerValue) : std::format("\"{}\"", v.text);
}

// The one sentence of two decisions that differ (`define-decision`), said by
// the build and by publishing. A site the record leaves empty is `site`: the
// consumer of the edge in a build, the member being published.
std::string decision_refusal(const DefineDisagreement& d, std::string_view site) {
    const auto first  = d.firstSite.empty()  ? std::string(site) : d.firstSite;
    const auto second = d.secondSite.empty() ? std::string(site) : d.secondSite;
    return std::format(
        "[define-decision] {} is decided as {} by {} and {} by {}\n"
        "       the two decisions are one value",
        d.macro, shown(d.workspace), first, shown(d.member), second);
}

// One declared dependency. Path-based deps refer to a sibling mcpp package
// on disk; version-based deps come from a registry; git-based deps clone
// a remote at a fixed ref.
struct DependencySpec {
    // xpkg-style namespace. Defaults to `kDefaultNamespace` ("mcpp") for
    // the root index. Carried alongside the existing fully-qualified name
    // (which the dependencies map keys on) so callers that want the
    // structured form — registry lookup, lockfile entries, error
    // messages — can pull it out without re-splitting strings.
    std::string                 namespace_;     // "mcpp" / "mcpplibs" / ...
    std::string                 shortName;      // package name without namespace prefix
    std::string                 version;        // "0.0.1" / "^1.2" / "" (req string)
    std::string                 path;           // filesystem path, or empty
    std::string                 git;            // "https://..." or empty
    std::string                 gitRev;         // commit / tag / branch (any one)
    std::string                 gitRefKind;     // "rev" / "tag" / "branch" (for clarity)
    std::string                 visibility = "public"; // public / private / interface
    // #519 — "static" | "shared" | "" (no request). How the consumer wants
    // this dependency to arrive in its images.
    //
    // HONOURED ONLY ON THE PROJECT'S EDGES -- the root's, and those of the
    // members of its workspace a build holds (mcpp#1122) -- and that is a
    // supply-chain property rather than a simplification. A form is a
    // whole-image decision: if a dependency four levels down could impose one,
    // any package at any depth could change how the final program is laid out
    // without its author saying so — the same reasoning that kept `reexport`
    // from riding the default-public `visibility` edge. A middle package that
    // genuinely must be a single shared copy says so on ITS OWN target
    // (`kind = "shared"`), which is a constraint rather than a request.
    std::string                 linkage;
    std::vector<std::string>    features;       // requested feature set (long-form dep spec)
    // WHICH FEATURES OF THE CONSUMER ASK FOR IT, where not every graph of the
    // consumer does: written by no manifest, by the resolution as it merges
    // `[feature-deps.<f>]` and forwards (`f = ["dep/feature"]`) into the
    // consumer's one table (mcpp#1134). `askedBy`: a requested feature and the
    // consumer's features that request it; one that the entry itself requests
    // is absent. `broughtBy`: the features that bring the entry; empty for one
    // that `[dependencies]` holds.
    std::map<std::string, std::vector<std::string>> askedBy;
    std::vector<std::string>    broughtBy;
    // Assignable macros this edge writes (design 2026-12-08). A table of
    // macro name to one integer or one string. An edge of the root, of a
    // selected member, or of `[workspace.dependencies]` is a decision; any
    // other edge is a request. Unwritten names do not join the merge.
    std::map<std::string, DefineValue> defines;
    std::vector<DefineDisagreement>    defineDisagreements;
    // A `defines` entry that is not an integer and not a string. The build
    // records `define-value` from these; the manifest still loads.
    std::vector<std::string>           defineValueErrors;
    // #355: HOST tools this consumer wants from the dependency — the names of
    // its `kind = "bin"` targets. Requesting one makes mcpp build that target
    // for the BUILD MACHINE (never the --target triple) and hand its path to
    // build.mcpp as MCPP_DEP_<PKG>_BIN_<TOOL>.
    //
    // Declared here, on the dependency edge, rather than in build.mcpp: asking
    // for an extra artifact from the graph is a graph-level request, and the
    // graph stays statically analysable (lockfile / LSP / audit). It is also
    // where the industry converged — vcpkg's `"host": true`, Conan's
    // `tool_requires`, xmake's `add_deps(..., {host = true})`, Cargo's
    // `[build-dependencies]` — all put it on the consumer's edge.
    //
    // Empty by default: the cost (e.g. protobuf's libprotoc is ~157 extra TUs)
    // is paid by the consumer, so nothing is built unless someone asks.
    std::vector<std::string>    tools;
    // mcpp#711: programs of the dependency that this consumer SHIPS -- the
    // names of its `kind = "bin"` targets, built for the consumer's TARGET and
    // profile as link units of the consumer's own plan, beside its programs in
    // `bin/`. The counterpart of `tools` (built for the build machine, in a
    // nested sub-build): a GUI that carries its updater executable wants the
    // updater for the machine the GUI runs on. An edge that names artifacts
    // takes the dependency's programs and not its code: nothing of the
    // package is linked into the consumer through this edge.
    std::vector<std::string>    artifacts;
    // `host-module`: the build program uses this dependency's LIBRARY -- its
    // public modules are importable from build.mcpp, its public headers are
    // visible, and its objects are linked (mcpp#797; SPEC-004 §12). The name is
    // older than the meaning: it was written when only a lib-root module was
    // compiled for the host, and a key in published descriptors is never
    // renamed (SPEC-004 §5.2).
    //
    // In `[build-dependencies]` it defaults to true unless the edge lists
    // `tools` or `artifacts`, so `hostModuleDeclared` tells the default from a
    // statement. In `[dependencies]` it is the compatibility reading
    // `host-module-in-dependencies`: the entry is read as a build dependency.
    //
    // The library is compiled in the build program's dependency graph, the
    // same plan that compiles build.mcpp, so a BMI and the program importing it
    // come from one flag producer by construction (the reason the old
    // shared-compile path existed).
    bool                        hostModule = false;
    bool                        hostModuleDeclared = false;
    // #359: re-export everything this edge provides at BUILD time — the tools
    // above, the host module above, and the dependency's directory — to this
    // package's own consumers, transitively.
    //
    // This is what lets a library stand up a toolchain on its user's behalf:
    // `grpc` declares protoc + the codegen rule with `reexport = true`, and the
    // user writes one dependency line instead of four. It is the knob vcpkg's
    // `"host": true` and Conan's `tool_requires` have no equivalent of.
    //
    // Default FALSE, and deliberately NOT reusing the edge's `visibility`:
    // visibility already defaults to "public", so riding it would mean any
    // dependency at any depth could push entries into its consumer's tool
    // namespace without saying so. That is a supply-chain property, not a
    // convenience, so it must be written down. (The initial design proposed
    // riding public edges on the analogy that `include_dirs` are private by
    // default — they are not: prepare.cppm copies privateBuild.includeDirs
    // into publicUsage unconditionally. Only build.mcpp-INJECTED include dirs
    // are private-only.)
    bool                        reexport = false;
    // Written by no manifest: the platform added this edge for a layer the
    // graph lacked (SPEC-013 §7.2), so every build of the target adds its own,
    // and a package `mcpp pack` writes does not carry it (SPEC-014 §4.8).
    bool                        platformSupplied = false;
    // `override = true` (design 2026-11-10 supplement, T2): this declaration
    // answers every request for the package in the graph its table governs
    // ([dependencies]: the build's and the tests'; [dev-dependencies]: the
    // tests'; [build-dependencies]: the build programs'), whatever version a
    // dependency asks for. Honoured on the root's edges and on
    // [workspace.dependencies]; a library that writes it is told it is
    // ignored, as `linkage` is a root's alone.
    bool                        override_ = false;
    // design 2026-11-02 (part 3) §14: a patched dependency is another
    // library. `patches` are unified diffs applied in order to the verified
    // source; the edge's dependency becomes the VARIANT (package, version,
    // patch set), with a source tree, a build and a cache of its own. Each path
    // is absolute here --- the reader resolves it against the directory of the
    // manifest that declared it, so the patch belongs to the package that
    // carries it --- and `patchesDigest` names the set: the SHA-256 over each
    // patch's own SHA-256, in order (empty for no patches). Version and git
    // edges only: a `path` dependency is a tree its consumer already owns.
    std::vector<std::string>    patches;
    std::string                 patchesDigest;
    // How the lock writes a patch (SPEC-020 §10) depends on how its manifest wrote it and on where
    // that manifest lives: `patchesDeclared` holds each path as the manifest spelled it (relative
    // or absolute), in the order of `patches`, and `patchesOrigin` the directory of the manifest
    // that declared them, absolute. Empty when the spec was not read from a manifest.
    std::vector<std::string>    patchesDeclared;
    std::string                 patchesOrigin;
    // `patch_root` (mcpp#911 G8): the directory the patches name their files
    // from, relative to the package's root (the directory of its resolved
    // manifest); empty: that root.
    std::string                 patchRoot;
    // `embed = true`: the dependency's sources (as its description selects
    // them, less `exclude`) are compiled INTO this consumer with the
    // consumer's flags and the dependency's include directories and macros,
    // and the dependency is not built as a library of its own. The embedder is
    // the dependency's supplier in every program it is in; other edges to the
    // same package there take its interface only. `exclude` (globs relative to
    // the dependency's root) is allowed only with `embed`.
    bool                        embed = false;
    std::vector<std::string>    exclude;
    bool                        defaultFeatures = true; // consumer opt-out: `default-features = false`
    bool                        defaultFeaturesDeclared = false;
    // `try-prebuilt` (SPEC-004): take the package, and those it needs, prebuilt where the index
    // names one that serves this build. Unstated: what the package it is reached from says.
    std::optional<bool>         tryPrebuilt;
    // A member edge (workspace design 2026-09-29 §15): the edge from a
    // workspace plan's root to a selected member. It puts the member in the
    // graph and links nothing into the root, as an `artifacts` edge does.
    // Written by the engine only; no manifest spells it.
    bool                        workspaceMember = false;
                                                        // suppresses the dep's own [features].default seed
                                                        // (Cargo parity). Explicit `features = [...]` still apply.
    // Canonical dependency parsing writes exactly one coordinate. Kept as a
    // vector for lock/source compatibility with already-materialized legacy
    // manifests during the migration release.
    std::vector<DependencyCoordinate> candidates;

    bool                        inheritWorkspace = false;  // .workspace = true
    bool                        legacyDottedKey = false;   // parsed from legacy "ns.name" flat key
    // The quoted key cannot be written otherwise: a package and a package of
    // its namespace in one table (`mcpplibs.mtest`, `mcpplibs.mtest.gtest`),
    // whose unquoted keys would make one name both a value and a table.
    bool                        quotingRequired = false;
    // One-release migration marker for the former unquoted dotted-selector
    // search (`capi.lua` tried mcpplibs.capi before capi). New exact selectors
    // written as namespace subtables never set this bit.
    bool                        legacyCandidateSearch = false;
    // The selector was written WITHOUT a namespace (`gtest = "1.15.2"`), so
    // `namespace_` above is the substituted default rather than something the
    // author wrote. Only such a selector is eligible for the one-release
    // bare-name fallback: `mcpplibs.gtest` states an identity and must miss.
    bool                        namespaceOmitted = false;
    // The table that declared this edge, spelled as its TOML header:
    // `[dependencies]`, `[target.'cfg(env = "android")'.dependencies]`,
    // `[feature-deps.gpu]`. A conditional declaration replaces an
    // unconditional one on the rows its selector matches, so which table a
    // resolved edge came from is a fact the resolution record states rather
    // than one a reader reconstructs. Empty for an edge the parser did not
    // create (a synthesised or xpkg-derived dependency).
    std::string                 declaredIn;

    bool isPath()    const { return !path.empty(); }
    bool isGit()     const { return !git.empty(); }
    bool isVersion() const { return !isPath() && !isGit() && !version.empty(); }
};

// Default namespace for selectors written without an explicit one. Bare
// `cmdline = "0.0.2"` becomes exactly `(mcpplibs, cmdline)`.
inline constexpr std::string_view kDefaultNamespace = "mcpplibs";

// The `compat` namespace holds upstream-library wrappers (compat.zlib,
// compat.gtest, …). It must be selected explicitly; the constant remains
// centralized for filename/store compatibility helpers.
inline constexpr std::string_view kCompatNamespace = "compat";

// The release in which a namespace-omitted selector stops reaching `compat`
// and the namespace-less discovery rung. Named once so the warning text, the
// docs and the removal commit cannot drift apart.
inline constexpr std::string_view kBareNameFallbackRemovedIn = "2026.9";

} // namespace mcpp::pm
