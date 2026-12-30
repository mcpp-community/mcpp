// mcpp.pm.resolver — turn a SemVer constraint into a concrete version,
// using the package's xpkg lua descriptor as the version inventory.
//
// WHAT THIS RETURNS IS AN INDEX KEY, NOT A RENDERING (mcpp#363)
//
// The resolved string flows into the xlings wire address, the store directory
// and mcpp.lock, so it must be a key the index literally holds. This function
// used to return `parsed[i].str()` — the parsed numbers re-rendered — which
// cannot reproduce `1.92.8-docking` (prerelease), `b10069` (not a number) or
// `25.0.4.7.1` (five segments, truncated to four). The literal was already in
// hand and was thrown away. It now travels alongside the order, and
// `version_req` is only ever asked to SORT.
//
// Part of the package-management subsystem refactor (PR-R4 in
// `.agents/docs/2026-05-08-pm-subsystem-architecture.md`), originally
// pulled out of `cli.cppm` verbatim.
//
// The descriptor is reached through `mcpp.pm.index_route`, never through a
// bare `Fetcher`. A `Fetcher` only ever reads the shared registry, so while
// these functions took one, a dependency served by a project
// `[indices]` entry resolved fine as an exact version and then failed the
// moment the same dependency carried a SemVer constraint — candidate
// selection could see the package, version resolution could not (#308).
//
// Implementation note: `resolve_semver` is **not** declared inline on
// purpose. Inlining it across modules makes every importer
// (cli.cppm, ...) instantiate `std::_Vector_base<vr::Version>`'s
// destructor locally. With musl-gcc 15.1's libstdc++ that triggers
// `undefined reference to std::_Vector_base<...>::_Vector_impl::~_Vector_impl()`
// at link time. Single-definition-point sidesteps the bug.

export module mcpp.pm.resolver;

import std;
import mcpp.toolchain.platform;
import mcpp.pm.index_route;

export namespace mcpp::pm {

// xpkg.lua's `xpm.<key>` uses these names. (Distinct from
// `kCurrentPlatform` in cli.cppm, which is the [toolchain] table key —
// "macos" vs "macosx".)
inline const std::string_view kXpkgPlatform = mcpp::toolchain::platform::xpkg_platform();

// Returns true if `v` is a SemVer constraint (caret, tilde, range, glob,
// `*`, or empty) rather than a literal exact version. Empty counts as
// "constraint" so callers re-resolve via the index — bare `1.2.3` is
// treated as exact for back-compat with pre-SemVer pinning workflows;
// users opt into resolution by writing `^1.2.3` etc.
bool is_version_constraint(std::string_view v);

// ─── Namespace-aware overloads (canonical, 0.0.10+) ─────────────────

// Resolve a SemVer constraint against the index entry's available
// versions. Returns the chosen exact version string, or an error
// message. Uses structured (ns, shortName) for index lookup.
std::expected<std::string, std::string>
resolve_semver(std::string_view ns, std::string_view shortName,
               std::string_view constraint,
               const mcpp::pm::IndexRoute& route,
               const mcpp::toolchain::platform::PlatformKey& platform);

// THE COMMAND LINE'S `<package>@<version>` (design 2026-11-21, offline and
// toolchain defaults §3.9), as xlings and a toolchain spec read it: the written
// prefix -- the segments written are equal, finer ones any, the highest of the
// keys that match (`@1.19.0` selects 1.19.0.2, `@16` the newest 16.x);
// `@=<version>` one key exactly; `@<operator>...` (`^`, `~`, `>=`, ...) the
// manifest's requirement grammar. A manifest's version string is not this:
// resolve_semver reads it.
std::expected<std::string, std::string>
resolve_cli_selection(std::string_view ns, std::string_view shortName,
                      std::string_view written,
                      const mcpp::pm::IndexRoute& route,
                      const mcpp::toolchain::platform::PlatformKey& platform);

// Try to AND-merge two version constraints and resolve to a single
// concrete version satisfying both. Uses structured (ns, shortName).
std::expected<std::string, std::string>
try_merge_semver(std::string_view ns, std::string_view shortName,
                 std::string_view a,
                 std::string_view b,
                 const mcpp::pm::IndexRoute& route,
                 const mcpp::toolchain::platform::PlatformKey& platform);

// ─── Legacy overloads (COMPAT(internal:legacy-resolver-api)) ─────────────────────

std::expected<std::string, std::string>
resolve_semver(std::string_view name,
               std::string_view constraint,
               const mcpp::pm::IndexRoute& route);

std::expected<std::string, std::string>
try_merge_semver(std::string_view name,
                 std::string_view a,
                 std::string_view b,
                 const mcpp::pm::IndexRoute& route);

} // namespace mcpp::pm

module :private;

import mcpp.manifest;
import mcpp.pm.compat;
import mcpp.pm.dep_spec;
import mcpp.version_req;
import mcpp.xpkg_version;   // the command line's `@`: the written prefix

namespace mcpp::pm {

bool is_version_constraint(std::string_view v) {
    // One definition, in the module that owns the requirement grammar. This
    // name is kept because it is what the package-manager side reads as.
    return mcpp::version_req::is_constraint(v);
}

// ─── Namespace-aware resolve_semver (canonical, 0.0.10+) ─────────────

std::expected<std::string, std::string>
resolve_semver(std::string_view ns, std::string_view shortName,
               std::string_view constraint,
               const mcpp::pm::IndexRoute& route,
               const mcpp::toolchain::platform::PlatformKey& platform)
{
    namespace vr = mcpp::version_req;
    auto qname = mcpp::pm::compat::qualified_name(ns, shortName);

    auto luaContent = route.read(mcpp::pm::DependencyCoordinate{
        .namespace_ = std::string(ns), .shortName = std::string(shortName) });
    if (!luaContent) {
        // `mcpp index update` is only advice worth giving when the shared
        // registry (or a not-yet-cloned git index) is what would have answered.
        // A project `[indices] path = …` is whatever the user has on disk, and
        // telling them to refresh it sends them nowhere.
        auto* idx = route.find_for({ .namespace_ = std::string(ns), .shortName = std::string(shortName) });
        const bool refreshable = !idx || idx->is_builtin() || !idx->is_local();
        return std::unexpected(std::format(
            "dependency '{}' has SemVer constraint '{}' but no readable index "
            "entry for it{}",
            qname, constraint,
            refreshable ? " — run `mcpp index update` first" : ""));
    }

    auto entries = mcpp::manifest::list_xpkg_version_entries(*luaContent, platform);

    // An exact constraint naming a published key IS the answer, before any
    // parsing. Two things depend on this short-circuit:
    //
    //   * `= pre-v0.0.5` has to work. It is the documented remedy the
    //     unorderable-key error below hands out, and it reaches here through
    //     try_merge_semver (which canonicalises a literal pin to `=<literal>`).
    //     Routing it through the SemVer grammar would reject the very form the
    //     error message just told the user to write.
    //   * `= 1.0.0+a` has to select `1.0.0+a`. SemVer excludes build metadata
    //     from precedence, so comparing by order alone makes it ambiguous with
    //     `1.0.0+b` — while the two literals are not ambiguous at all.
    //
    // Aliases are eligible here: pinning `latest` or `25.0.4` exactly is a
    // legitimate address, and only RANGE selection has to ignore pointers.
    //
    // The `=` prefix is REQUIRED, and the guard is load-bearing rather than
    // decorative. A bare `1.2.3` is caret-default in this grammar (see
    // version_req.cppm), so matching it literally here would turn every
    // `dep = "1.2.3"` into an exact pin the moment the index happens to publish
    // that key — silently disabling `^`. Callers never send a bare literal
    // (`prepare`, `index_refresh` and `mcpp add` all gate on
    // `is_version_constraint`, and `try_merge_semver` canonicalises a literal
    // pin to `=<literal>`), but that invariant lives in the callers, so this
    // function refuses to depend on it.
    if (constraint.starts_with('=')) {
        auto exact = constraint.substr(1);
        while (!exact.empty() && (exact.front() == ' ' || exact.front() == '\t'))
            exact.remove_prefix(1);
        while (!exact.empty() && (exact.back() == ' ' || exact.back() == '\t'))
            exact.remove_suffix(1);
        if (!exact.empty() && exact != "*")
            for (auto const& e : entries)
                if (e.version == exact) return e.version;
    }

    auto req = vr::parse_req(constraint);
    if (!req) {
        return std::unexpected(std::format(
            "dependency '{}': invalid version constraint '{}': {}",
            qname, constraint, req.error()));
    }

    if (entries.empty()) {
        return std::unexpected(std::format(
            "dependency '{}': index entry has no versions for platform '{}'",
            qname, platform.key()));
    }

    // Split the published keys three ways. The LITERAL travels with the order:
    // what this function returns has to be a key the index actually holds, and
    // no rendering of the parsed numbers can promise that (mcpp#363).
    std::vector<std::string> literals;       // candidate keys, index-aligned with `parsed`
    std::vector<vr::Version> parsed;
    std::vector<std::string> unorderable;    // real entries whose key has no order
    std::vector<std::string> aliases;        // `{ ref = "..." }` pointers
    for (auto& e : entries) {
        if (e.alias) { aliases.push_back(e.version); continue; }
        auto v = vr::parse_version(e.version);
        if (!v) { unorderable.push_back(e.version); continue; }
        literals.push_back(e.version);
        parsed.push_back(std::move(*v));
    }

    auto join = [](const std::vector<std::string>& v) {
        std::string s;
        for (auto& x : v) { if (!s.empty()) s += ", "; s += x; }
        return s;
    };
    // "Pin it exactly" is the whole remedy for an unorderable key, so the hint
    // carries a line the user can paste.
    auto pin_hint = [&](const std::vector<std::string>& keys) {
        return std::format(
            "\n  These keys are not ordered versions, so no range can address "
            "them — pin one exactly:\n    {} = \"{}\"",
            qname, keys.front());
    };

    if (parsed.empty()) {
        // Blaming the index for having "no valid versions" is what this used to
        // do, and it is false: `khistory` publishes exactly one release, keyed
        // `pre-v0.0.5`, which is perfectly installable — just not by a range.
        if (!unorderable.empty()) {
            return std::unexpected(std::format(
                "dependency '{}': constraint '{}' cannot be resolved. The index "
                "publishes [{}]{}",
                qname, constraint, join(unorderable), pin_hint(unorderable)));
        }
        if (!aliases.empty()) {
            return std::unexpected(std::format(
                "dependency '{}': the index entry for platform '{}' has only "
                "alias versions [{}] and no release to point at",
                qname, platform.key(), join(aliases)));
        }
        return std::unexpected(std::format(
            "dependency '{}': index entry has no versions for platform '{}'",
            qname, platform.key()));
    }

    auto best = vr::choose_all(*req, parsed);
    if (best.empty()) {
        auto msg = std::format(
            "dependency '{}': constraint '{}' matches none of: [{}]",
            qname, constraint, join(literals));
        if (!unorderable.empty())
            msg += std::format("\n  (also published, but not orderable: [{}]){}",
                               join(unorderable), pin_hint(unorderable));
        // A PRE-RELEASE OF A VERSION THE RANGE ADMITS (mcpp#370). A range
        // reaches a pre-release only when it names one of the same version
        // (version_req), so no `*` and no `^0.0` reaches a package whose one
        // key is `0.0.0-651a425`, and the list above then shows a key that
        // reads as if it had to match. The cause is stated for the highest
        // such key, with the pin that reaches it. A key the range sees and
        // excludes, or one whose release it excludes as well, is an ordinary
        // miss and gets no line.
        std::optional<std::size_t> held;
        for (std::size_t i = 0; i < parsed.size(); ++i) {
            if (!parsed[i].isPrerelease() || vr::prerelease_visible(*req, parsed[i])) continue;
            auto release = parsed[i];
            release.prerelease.clear();
            if (vr::matches(*req, release) && (!held || parsed[*held] < parsed[i])) held = i;
        }
        if (held)
            msg += std::format(
                "\n  {0} is a pre-release, which a range matches only when it names "
                "a pre-release of the same version"
                "\n  help: pin it exactly: {1} = \"{0}\"",
                literals[*held], qname);
        return std::unexpected(msg);
    }
    if (best.size() > 1) {
        // Distinct keys that compare equal — build metadata (`1.0.0+a` vs
        // `1.0.0+b`), which SemVer excludes from precedence. They are two
        // different tarballs with two different hashes, and nothing in the
        // ordering can say which one was meant. Choosing "the larger literal"
        // would be a guess wearing determinism's clothes, and picking by
        // whichever line came first in the descriptor (the old behaviour) makes
        // a cosmetic reordering of the index change what gets built.
        std::vector<std::string> tied;
        for (auto i : best) tied.push_back(literals[i]);
        return std::unexpected(std::format(
            "dependency '{}': constraint '{}' matches {} versions that compare "
            "EQUAL: [{}]. They differ only in build metadata, which SemVer "
            "excludes from precedence, so mcpp cannot tell which one you want "
            "— pin one exactly:\n    {} = \"{}\"",
            qname, constraint, tied.size(), join(tied), qname, tied.front()));
    }
    return literals[best.front()];
}

std::expected<std::string, std::string>
resolve_cli_selection(std::string_view ns, std::string_view shortName,
                      std::string_view written,
                      const mcpp::pm::IndexRoute& route,
                      const mcpp::toolchain::platform::PlatformKey& platform)
{
    namespace xv = mcpp::xpkg_version;
    auto qname = mcpp::pm::compat::qualified_name(ns, shortName);
    const bool exact = written.starts_with('=');
    const bool requirement = !exact
        && (written.empty() || std::string_view("^~<>*").find(written.front()) != std::string_view::npos
            || written.find_first_of(" ,") != std::string_view::npos);
    if (requirement) return resolve_semver(ns, shortName, written, route, platform);

    auto lua = route.read(mcpp::pm::DependencyCoordinate{
        .namespace_ = std::string(ns), .shortName = std::string(shortName) });
    if (!lua) return resolve_semver(ns, shortName, exact ? written : std::format("={}", written),
                                    route, platform);   // its message names the missing entry
    std::vector<std::string> keys, names;   // ordered versions; every key, aliases included
    for (auto const& e : mcpp::manifest::list_xpkg_version_entries(*lua, platform)) {
        names.push_back(e.version);
        if (!e.alias) keys.push_back(e.version);
    }
    // A name that is no version (`latest`) has no prefix: it addresses its key.
    if (!exact && !xv::parse(written))
        if (std::ranges::find(names, written) != names.end()) return std::string(written);
    auto join = [](const std::vector<std::string>& v) {
        std::string out;
        for (auto const& x : v) out += (out.empty() ? "" : ", ") + x;
        return out;
    };
    // The keys a written version names by prefix, highest first.
    auto finer = [&](std::string_view prefix) {
        std::vector<std::string> out;
        auto range = xv::parse_range(prefix);
        for (auto const& k : keys)
            if (auto v = xv::parse(k); v && range && xv::satisfies(*v, *range)) out.push_back(k);
        std::ranges::sort(out, [](const std::string& a, const std::string& b) {
            auto va = xv::parse(a), vb = xv::parse(b);
            return va && vb && xv::compare(*va, *vb) == std::strong_ordering::greater;
        });
        return out;
    };
    if (exact) {
        auto key = written.substr(1);
        if (std::ranges::find(keys, key) != keys.end()) return std::string(key);
        if (auto f = finer(key); !f.empty())
            return std::unexpected(std::format(
                "'{}@={}': {} is published as {}: @{} selects {}, @={} pins one",
                qname, key, key, join(f), key, f.front(), f.back()));
        return std::unexpected(std::format("dependency '{}': '@={}' matches none of: [{}]", qname, key, join(keys)));
    }
    if (auto f = finer(written); !f.empty()) return f.front();
    return std::unexpected(std::format("dependency '{}': '@{}' matches none of: [{}] (a written "
                                       "version selects the keys it is a prefix of)",
                                       qname, written, join(keys)));
}

// ─── Namespace-aware try_merge_semver (canonical, 0.0.10+) ───────────

std::expected<std::string, std::string>
try_merge_semver(std::string_view ns, std::string_view shortName,
                 std::string_view a,
                 std::string_view b,
                 const mcpp::pm::IndexRoute& route,
                 const mcpp::toolchain::platform::PlatformKey& platform)
{
    // Each request by itself: `a` is what several consumers asked, joined, and a
    // literal version among them is exact there as it is alone (read as a whole,
    // `0.4.26,^0.4.7` made the first a caret, and 0.4.27 answered it).
    //
    // A request asked twice is asked once. The failure that prevents is silent and
    // total: `=pre-v0.0.5,=pre-v0.0.5` routes an unorderable key through the SemVer
    // grammar, which rejects the very form the unorderable-key error tells users to
    // write.
    std::vector<std::string> requests;
    for (const auto part : std::views::split(std::format("{},{}", a, b), ',')) {
        auto piece = std::string_view(part);
        while (piece.starts_with(' ')) piece.remove_prefix(1);
        while (piece.ends_with(' ')) piece.remove_suffix(1);
        if (piece.empty() || piece == "*") continue;
        auto request = (is_version_constraint(piece) ? "" : "=") + std::string(piece);
        if (!std::ranges::contains(requests, request)) requests.push_back(std::move(request));
    }
    std::string merged;
    for (const auto& request : requests) merged += (merged.empty() ? "" : ",") + request;
    return resolve_semver(ns, shortName, merged.empty() ? "*" : merged, route, platform);
}

// ─── Legacy overloads (COMPAT(internal:legacy-resolver-api)) ─────────────────────

std::expected<std::string, std::string>
resolve_semver(std::string_view name,
               std::string_view constraint,
               const mcpp::pm::IndexRoute& route)
{
    auto resolved = mcpp::pm::compat::resolve_package_name(name, "");
    // Legacy overload: no target is threaded through it, so it names the host
    // axis explicitly rather than inheriting a silent default (#254).
    return resolve_semver(resolved.namespace_, resolved.shortName,
                          constraint, route,
                          mcpp::toolchain::platform::HostPlatform::current());
}

std::expected<std::string, std::string>
try_merge_semver(std::string_view name,
                 std::string_view a,
                 std::string_view b,
                 const mcpp::pm::IndexRoute& route)
{
    auto resolved = mcpp::pm::compat::resolve_package_name(name, "");
    // Legacy overload — see the resolve_semver note above.
    return try_merge_semver(resolved.namespace_, resolved.shortName,
                            a, b, route,
                            mcpp::toolchain::platform::HostPlatform::current());
}

} // namespace mcpp::pm
