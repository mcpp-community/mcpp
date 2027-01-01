// mcpp.pm.compat.registry - every deprecated spelling or reading a user can
// write, in one table.
//
// docs/51 states that `mcpp.toml` keys are additive: an existing key keeps its
// meaning. A reading that is to be removed is an exception to that promise,
// and the exceptions are exactly the rows of `kDeprecations`. Each row states
// the release that deprecated the reading (`since`) and the CalVer month from
// which it is removed (`floor`). Everything a user sees about a deprecation is
// derived from the row:
//
//   the warning        deprecation_clause(): "deprecated since mcpp <since>
//                      and removed from mcpp <floor>"
//   `mcpp why compat`  record_use() collects each use with its location
//   docs/51            .github/tools/check_compat_registry.py checks that the
//                      table in docs/51 (en and zh) lists every row
//   the code           every `COMPAT(<id>)` marker names a row, and every row
//                      has a marker (the same tool)
//   the removal        tests/unit/test_pm_compat.cpp fails once MCPP_VERSION
//                      reaches a row's floor, naming the id
//
// A COMPAT marker of the form `COMPAT(internal:<topic>)` names engine-internal
// compatibility that no manifest can spell (legacy index file names, older
// call signatures). It is not a promise to anyone and has no row. It lives in
// src/compat/, each module stating the release it reads since and the one it
// goes with; the markers elsewhere are a baseline that only shrinks
// (.github/tools/compat_internal_baseline.txt, checked by the same tool).

export module mcpp.pm.compat.registry;

import std;

export namespace mcpp::pm::compat {

struct Deprecation {
    std::string_view id;         // stable, kebab-case; the marker's argument
    std::string_view since;      // the first release that warns
    std::string_view floor;      // CalVer `YYYY.M`: absent from every release >= floor
    std::string_view what;       // the reading, as a noun phrase
    std::string_view canonical;  // what to write instead
    std::string_view domain;     // the diagnostic domain of the warning
    std::string_view docs;       // where the reading and its replacement are described
};

// The month from which the deprecated readings are removed, the same for every
// row: a removal comes at most once a year (2026.12.31.2; the rows had named
// three months of 2027). docs/51 requires at least two whole calendar months
// between `since` and `floor`; a row deprecated later than that names a later one.
inline constexpr std::string_view kRemovalFloor = "2028.1";

inline constexpr Deprecation kDeprecations[] = {
    {
        "workspace-position", "2026.10.10.1", kRemovalFloor,
        "a workspace root's own [toolchain], [indices], [profile.<name>], "
        "[target.<triple>] scalars or [xlings] reaching members by position",
        "[workspace.toolchain], [workspace.indices], [workspace.profile.<name>], "
        "[workspace.target.<selector>], [workspace.xlings]",
        "manifest/workspace-position", "docs/07-workspace.md",
    },
    {
        "host-module-in-dependencies", "2026.10.11.1", kRemovalFloor,
        "a [dependencies] entry that asks for `host-module = true` or for a "
        "feature declaring `rule_module`, read as a build dependency",
        "the same entry in [build-dependencies]",
        "manifest/deprecated", "docs/05-dependencies.md",
    },
    {
        "plugin-imports-from-build-dependencies", "2026.10.11.1", kRemovalFloor,
        "a build plugin's library importing a package it lists in its own "
        "[build-dependencies] with `host-module = true`",
        "the package in the plugin's [dependencies]",
        "manifest/deprecated", "docs/31-authoring-a-rule-package.md",
    },
    {
        "abi-capability", "2026.10.26.1", kRemovalFloor,
        "an `abi:` runtime capability (`abi:glibc`, `abi:libc=<c>`, "
        "`abi:cxxstdlib=<c++>`), read as a requirement on a target-side layer",
        "requires = [\"mcpp:c-abi=<impl>\"] or [\"mcpp:c++-abi=<impl>\"]",
        "manifest/deprecated", "docs/22-target-side.md",
    },
    {
        "undeclared-cxx-runtime", "2026.10.26.1", kRemovalFloor,
        "a C++ runtime other than the build's own, named on its link line or needed "
        "by a library the line names, that no package declares",
        "requires = [{ layer = \"mcpp:c++-abi=<impl>\", visibility = \"private\" }] "
        "in the package that needs it",
        "manifest/deprecated", "docs/22-target-side.md",
    },
    {
        "pack-universal", "2026.10.30.1", kRemovalFloor,
        "`[pack] universal`: `true` refused, `false` ignored -- a pack's targets are its legs",
        "[pack] targets = [\"openkal\"] (every architecture), or one --target",
        "manifest/deprecated", "docs/10-pack-and-release.md",
    },
    {
        "platform-universal", "2026.10.30.1", kRemovalFloor,
        "a platform's `[platform] universal`, ignored -- a pack's targets are its legs",
        "nothing in the platform; the pack names its targets (`--target openkal`)",
        "manifest/deprecated", "docs/35-platforms.md",
    },
    {
        "quoted-dotted-dependency-key", "2026.11.8.1", kRemovalFloor,
        "a quoted dependency key with dots (`\"mcpplibs.cmdline\" = \"0.0.2\"`): one TOML key, "
        "read as the selector its dots spell; not where it is the only spelling of a package "
        "beside its parent or child (docs/05)",
        "the selector unquoted, `mcpplibs.cmdline = \"0.0.2\"`",
        "manifest/deprecated", "docs/05-dependencies.md",
    },
    {
        "ambiguous-contract-name", "2026.11.21.1", kRemovalFloor,
        "a build program's question (`dep_dir`, `dep_linkage`, `dep_bin`, `xpkg_dir`) by a name "
        "whose contract variable several dependencies or payloads answer, answered by the first",
        "the exact spelling: a qualified name, or `xpkg_dir(\"<ns>\", \"<name>\")`; where no "
        "spelling tells them apart, one of the packages renamed",
        "build-program/deprecated", "docs/30-build-mcpp.md",
    },
    {
        "reopened-dotted-table", "2026.11.27.1", kRemovalFloor,
        "a table that a `[header]` reopens after dotted keys defined it (`[dependencies.compat]` "
        "after `compat.libpng = ...` under `[dependencies]`), which TOML 1.0 refuses",
        "the header's entries as dotted keys of the table they extend, `compat.zlib = ...`; "
        "the next `mcpp add` to that table writes them so",
        "manifest/deprecated", "docs/05-dependencies.md",
    },
    {
        "implicit-default-environment", "2026.11.27.1", kRemovalFloor,
        "for a project that states no environment, the union of what the machine's default environment "
        "has installed: its libraries on the run-time search path and the link's `--sysroot`, its `bin` "
        "on a test's PATH outside Windows",
        "a dependency on the package that provides the library or tool, or `[xlings] subos = \"default\"` "
        "to state the shared environment",
        "manifest/deprecated", "docs/23-the-project-environment.md",
    },
    {
        "unmatched-exact-export", "2026.11.27.1", kRemovalFloor,
        "an `exports` entry without a wildcard that names a symbol the shared image does not define, "
        "dropped from the published set without a word",
        "the name the image defines (its mangled form for a C++ name, or the function declared "
        "`extern \"C\"`), or the entry under the [target.<selector>] that defines it",
        "manifest/deprecated", "docs/04-mcpp-toml.md",
    },
    {
        "path-dependency-by-name", "2026.12.20.1", kRemovalFloor,
        "a bare dependency key (`i18n = { path = ... }`) whose `path` or `git` manifest declares a "
        "namespace other than the default one, taken by the name it shares with the declared identity",
        "the key as the identity the manifest declares, `<namespace>.<name> = { path = ... }`",
        "manifest/deprecated", "docs/05-dependencies.md",
    },
    {
        "config-xlings-binary", "2026.12.20.1", kRemovalFloor,
        "`[xlings] binary` in config.toml, an xlings program run against mcpp's registry "
        "(the registry is written by the libxlings mcpp links)",
        "[xlings] provider = \"xlings\" with [xlings] home = \"<its home>\", or "
        "`mcpp self init --provider xlings`",
        "config/deprecated", "docs/25-home-indices-and-store.md",
    },
    {
        "vendored-xlings-env", "2026.12.20.1", kRemovalFloor,
        "the environment variable MCPP_VENDORED_XLINGS, an xlings program run instead of mcpp's own",
        "MCPP_XLINGS_PROVIDER=xlings with MCPP_XLINGS_HOME=<its home>",
        "config/deprecated", "docs/25-home-indices-and-store.md",
    },
    {
        "std-in-file-flags", "2026.12.22.3", kRemovalFloor,
        "a `-std=` among the `cxxflags` of a `flags = [{ glob = ... }]` entry, which sets the level of "
        "single files beside the one the build states for them",
        "[package] standard = \"<level>\" (`standard` in a descriptor): the level of every unit of the "
        "package that neither provides nor imports a module",
        "manifest/deprecated", "docs/04-mcpp-toml.md",
    },
    {
        "no-universal-flag", "2026.10.30.1", kRemovalFloor,
        "`mcpp pack --no-universal`, which a pack of one target no longer needs (refused with a "
        "target set)",
        "--target <arch>-<os> (one leg)",
        "manifest/deprecated", "docs/10-pack-and-release.md",
    },
};

// The row named `id`, or null.
inline const Deprecation* find_deprecation(std::string_view id) {
    for (auto const& d : kDeprecations)
        if (d.id == id) return &d;
    return nullptr;
}

// "deprecated since mcpp 2026.10.10.1 and removed from mcpp 2028.1"
inline std::string deprecation_clause(const Deprecation& d) {
    return std::format("deprecated since mcpp {} and removed from mcpp {}", d.since, d.floor);
}

// The `(year, month)` of a version or of a floor: the first two dot-separated
// numbers, a four-digit year and a month 1-12. Both are CalVer, so their order
// is the order of these pairs; anything else (a SemVer string) has none.
inline std::optional<std::pair<int, int>> calver_month(std::string_view v) {
    int parts[2] = {0, 0};
    for (int i = 0; i < 2; ++i) {
        const auto dot = v.find('.');
        const auto head = v.substr(0, dot);
        if (head.empty()) return std::nullopt;
        auto [p, ec] = std::from_chars(head.data(), head.data() + head.size(), parts[i]);
        if (ec != std::errc{} || p != head.data() + head.size()) return std::nullopt;
        if (i == 0 && dot == std::string_view::npos) return std::nullopt;
        v = dot == std::string_view::npos ? std::string_view{} : v.substr(dot + 1);
    }
    if (parts[0] < 1000 || parts[0] > 9999 || parts[1] < 1 || parts[1] > 12) return std::nullopt;
    return std::pair{parts[0], parts[1]};
}

// Whether a release of `version` is at or past the floor of `d`.
inline bool past_floor(const Deprecation& d, std::string_view version) {
    auto v = calver_month(version), f = calver_month(d.floor);
    return v && f && *v >= *f;
}

// ── Uses of a deprecated reading in this process (`mcpp why compat`) ──────

struct DeprecationUse {
    std::string id;
    std::string where;    // the manifest that wrote it
    std::string detail;   // the table, key or entry, as the warning names it
    bool        warned = false;   // false: in a manifest the user cannot edit
    // What to write for THIS use, where the reader states it (the key itself,
    // unquoted). Empty: the registry row's `canonical`, an example.
    std::string instead;
};

// Recorded by every reader that applies a deprecated reading, warned or not.
void record_use(std::string_view id, std::string where, std::string detail, bool warned,
                std::string instead = {});
// Every use recorded so far, de-duplicated, in the order first seen.
std::vector<DeprecationUse> recorded_uses();

}  // namespace mcpp::pm::compat

namespace mcpp::pm::compat {

namespace {
std::mutex& uses_mutex() { static std::mutex m; return m; }
std::vector<DeprecationUse>& uses_store() { static std::vector<DeprecationUse> v; return v; }
}  // namespace

void record_use(std::string_view id, std::string where, std::string detail, bool warned,
                std::string instead) {
    std::lock_guard lock(uses_mutex());
    auto& v = uses_store();
    for (auto& u : v)
        if (u.id == id && u.where == where && u.detail == detail) {
            u.warned = u.warned || warned;
            if (u.instead.empty()) u.instead = std::move(instead);
            return;
        }
    v.push_back({std::string(id), std::move(where), std::move(detail), warned, std::move(instead)});
}

std::vector<DeprecationUse> recorded_uses() {
    std::lock_guard lock(uses_mutex());
    return uses_store();
}

}  // namespace mcpp::pm::compat
