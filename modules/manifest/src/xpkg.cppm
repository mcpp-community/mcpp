// mcpp.manifest:xpkg — parse the `mcpp = {}` segment of xpkg .lua
// descriptors (tiny Lua-subset reader; we never execute Lua).

export module mcpp.manifest.xpkg;

import mcpp.manifest.types;
import mcpp.manifest.cfg_selector;
import std;
import mcpp.pm.dep_spec;
import mcpp.pm.dependency_selector;
import mcpp.toolchain.platform;
import mcpp.targetside;
import mcpp.version_req;
import mcpp.libs.json_fields;
import mcpp.libs.toml;
import mcpp.manifest.xlings_tools;

export namespace mcpp::manifest {

// M6.x: `mcpp` field in xpkg.lua may be either:
//   - a string (path to mcpp.toml inside the extracted tarball, glob-able)
//   - a table (inline Form B descriptor)
// extract_mcpp_field discriminates and returns the right kind.
struct McppField {
    enum Kind { Absent, StringPath, TableBody } kind = Absent;
    std::string                 value;   // glob path (StringPath) or table body (TableBody)
};
McppField extract_mcpp_field(std::string_view luaContent);
// One entry of an xpkg .lua's `xpm.<platform>` table.
//
// `alias` marks `["25.0.4"] = { ref = "25.0.4.7.1" }` — a POINTER at another
// entry, not a release of its own. mcpp had no notion of this (mcpp#363): every
// quoted key counted as a version, so `jdk-temurin`'s candidate set was
// {latest, 25.0.4, 25.0.4+7} where two of the three point at the third. That
// produced a precedence TIE between an alias and its own target, and for
// `jdk-corretto` (`["25.0.4"] = { ref = "25.0.4.7.1" }`) a range constraint
// resolved to a five-segment key truncated to four — an address that does not
// exist. Aliases stay exactly addressable; they are simply not candidates when
// a RANGE is doing the choosing.
struct XpkgVersionEntry {
    std::string version;          // the literal key, as written
    bool        alias = false;    // entry carries `ref = "..."`
    std::string sha256;           // payload digest when declared at entry level
    // `mcpp_prebuilt`: the xim package (`xim:grpc@1.83.0`) built from this
    // version; empty where the entry names none.
    std::string prebuilt;
    // The packaging revision of this version's payload (xpkg V2 `revision`),
    // 0 when the entry states none or states something that is not a
    // non-negative integer -- the reference implementation's reading. None when
    // the version's value is written in a form this reader does not read, so
    // that no caller takes the absence for revision 0: the installer, which runs
    // the descriptor, records the real one.
    std::optional<int> revision = 0;
    // The version's value is a form this reader does not read (`mcpp xpkg
    // parse` reports it); `revision` is then none and `sha256` empty.
    bool        unread = false;
};

// Extract the version entries for `platform` (e.g. "linux", "macosx",
// "windows") from an xpkg .lua's xpm.<platform> = { ["X.Y.Z"] = {...}, ... }.
// Only TOP-LEVEL keys of the platform table are returned: an entry's own body
// is skipped, so a nested `["GLOBAL"] = "…"` mirror key inside a version's
// `url` table can never be mistaken for a version.
// Returns an empty vector if the platform table is missing or has no entries.
std::vector<XpkgVersionEntry>
list_xpkg_version_entries(std::string_view luaContent,
                          const mcpp::toolchain::platform::PlatformKey& platform);

// WHAT A PLATFORM REFERENCE NAMES WRONG: a block that refers to a platform
// xpm has no table for, or a chain of references that returns to a platform
// it passed. Both end the chain for every reader, the installer included, so
// the referring platform silently holds only what it declares; a lint
// (`mcpp xpkg parse`) refuses them. One sentence each, empty when none.
std::vector<std::string> xpkg_platform_reference_problems(std::string_view luaContent);

// The per-platform blocks the `mcpp` segment states, in its order.
std::vector<std::string> xpkg_platform_blocks(std::string_view luaContent);

// WHAT A PLATFORM LEAVES OUT BY HAVING A BLOCK OF ITS OWN. A platform without one reads
// another's (SPEC-013 §14), and from the day it has one it reads that one alone. These are
// the keys of the block it read before which its own does not mention: nothing else shows
// that they are gone. A key the platform needs nothing of is written empty.
struct XpkgBlockOmission { std::string own, borrowed; std::vector<std::string> keys; };
std::vector<XpkgBlockOmission> xpkg_block_omissions(std::string_view luaContent);

// Keys only, aliases included — the shape every caller that just wants to show
// or existence-check the published versions wants.
std::vector<std::string>
list_xpkg_versions(std::string_view luaContent,
                   const mcpp::toolchain::platform::PlatformKey& platform);

// THE PACKAGES A DESCRIPTOR'S PAYLOAD RUNS WITH on `platform`
// (`xpm.<platform>.deps`): its `runtime` list when the table splits `build`
// from `runtime`, else the list itself, as written (`xim:binutils@2.42.1`,
// `xim:glibc@>=2.39`). The companions of a toolchain -- the binutils a GCC
// assembles and links with, the kernel headers its C library includes -- are
// the versions its payload declares here, not whichever the store holds
// (design 2026-11-21, offline and toolchain defaults §3.5). Empty when the
// platform's table has no `deps`.
std::vector<std::string>
xpkg_runtime_deps(std::string_view luaContent,
                  const mcpp::toolchain::platform::PlatformKey& platform);

// Union of per-OS version-key lists, semver-descending, deduplicated — the
// display shape behind `mcpp add` suggestions and `mcpp search` (#487). See
// the definition for the ordering rules applied to unparsable keys.
std::vector<std::string> merge_xpkg_versions_desc(
    const std::vector<std::vector<std::string>>& perPlatform);

// The same, for a whole descriptor: every OS table `xpkg_platforms` names,
// merged. The axis lives in one place so a fourth OS does not need a sweep to
// find the call sites that only knew three.
std::vector<std::string> all_xpkg_versions_desc(std::string_view luaContent);

// THE CATALOGUE FIELDS OF A DESCRIPTOR, for `mcpp search --format json`
// (design 2026-10-26 §5.6): what an editor's library browser shows next to the
// versions. Read from the text of the `package` table's own keys, as the
// version reader above reads its tables: a descriptor that states neither
// yields empty fields, never an error.
struct XpkgCatalogFields {
    std::vector<std::string> licenses;
    std::string              repo;
};
XpkgCatalogFields xpkg_catalog_fields(std::string_view luaContent);

// How many versions a display line shows before truncating (#487). The full
// list is one `mcpp search --all-versions` away; a hint only has to prove the
// package is alive.
inline constexpr std::size_t kVersionsShown = 3;

// "1.0.0, 0.9.0, ..." from an already-descending list. `keep` bounds it and the
// ellipsis marks truncation, so a shortened line cannot be read as "these are
// all of them" — the one place that decides it, for every caller that shows
// versions. Empty in, empty out.
std::string join_versions_desc(const std::vector<std::string>& versions,
                               std::size_t keep = kVersionsShown);
// Extract the `namespace` field from an xpkg .lua's `package = { ... }` block.
// Returns empty string if the field is absent (legacy descriptors).
std::string extract_xpkg_namespace(std::string_view luaContent);
// Extract the `name` field from an xpkg .lua's `package = { ... }` block.
// Returns empty string if the field is absent.
std::string extract_xpkg_name(std::string_view luaContent);
// Canonical package identity — the unified (ns, name) model (design doc §4.2).
//
// A package's identity is a 2-tuple: `ns` is a hierarchical namespace path
// (sub-namespaces, dotted: `compat`, `a.b.c`), `name` is a single atomic
// segment. Surface spellings (dotted name, embedded prefix, missing namespace)
// all normalize to this tuple. Normalization:
//   1. If `declaredNs` is empty, inherit `indexDefaultNs` (owning-index ns).
//   2. Fully-qualified name: if `declaredName` already starts with `ns.`, it is
//      the FQN; otherwise FQN = `ns.declaredName` (or just `declaredName` when
//      there is no namespace at all).
//   3. Split the FQN on its LAST dot: prefix → `ns`, final segment → `name`.
struct XpkgIdentity {
    std::string ns;
    std::string name;
    bool operator==(const XpkgIdentity&) const = default;
};
XpkgIdentity canonical_xpkg_identity(std::string_view declaredNs,
                                     std::string_view declaredName,
                                     std::string_view indexDefaultNs = {});
// `package.{namespace,name}` as an xpkg .lua writes them, each empty when absent.
XpkgIdentity xpkg_declared_identity(std::string_view luaContent);
// Convenience: the canonical identity of an xpkg .lua, read from its declared
// `package.{namespace,name}`. Empty `name` field → empty identity.
XpkgIdentity canonical_xpkg_identity_from_lua(std::string_view luaContent,
                                              std::string_view indexDefaultNs = {});
// Identity gate: does this xpkg .lua actually DECLARE the package the caller
// asked for? Compares the descriptor's declared `package.{name,namespace}`
// against the requested (ns, shortName) coordinate. This is the invariant that
// makes filename-based lookup safe — a file found by a candidate filename is
// only accepted when it *is* the requested package, so a bare `zlib.lua` from a
// foreign index never satisfies a request for `compat.zlib`.
//
// A descriptor that declares no `name` is accepted (cannot verify → lenient).
// `allowLegacyBareDefault` governs only the default-namespace case: whether a
// no-namespace descriptor whose bare name matches counts as the default-ns
// package (preserves legacy bare-named mcpplibs descriptors).
//
// `indexDefaultNs` is the namespace OWNED BY the index the descriptor was found
// in. When the read is scoped to a single known index (e.g. a `[indices]` local
// path index owns namespace `local-dev`), a descriptor that declares no
// namespace inherits the index's — so `tinycfg.lua` (name only) in the
// `local-dev` index matches a request for `(local-dev, tinycfg)`. Empty for
// multi-index scans where the owning index isn't known per-file (the builtin
// global scan); see the design doc §4.1.
bool xpkg_lua_identity_matches(std::string_view luaContent,
                               std::string_view ns,
                               std::string_view shortName,
                               bool allowLegacyBareDefault = true,
                               std::string_view indexDefaultNs = {});
// The same of what a descriptor is known to declare.
bool xpkg_identity_matches(const XpkgIdentity& declared,
                           std::string_view ns,
                           std::string_view shortName,
                           bool allowLegacyBareDefault = true,
                           std::string_view indexDefaultNs = {});
// INV-NAME (SPEC-001 §3.2) — `package.name` is a SINGLE ATOMIC SEGMENT. All
// hierarchy belongs in `package.namespace`, which is the dotted path.
//
//     accepted  namespace = "chriskohlhoff", name = "asio"
//     accepted  namespace = "mcpplibs.capi", name = "lua"
//     refused   namespace = "mcpplibs",      name = "capi.lua"   (short name has a dot)
//
// Why it matters: identity is the pair (namespace, name), and xlings addresses
// packages as `<effectiveNamespace>:<package.name>` with the LITERAL name. A
// `name` carrying dots the namespace does not account for describes a package
// whose namespace nobody declared — mcpp refuses to guess where the split
// belongs rather than silently inventing one (which the old
// split-on-last-dot normalization did).
//
// ACCEPTED, NOT A VIOLATION — the legacy fully-qualified spelling:
//
//     namespace = "compat", name = "compat.zlib"     → short name "zlib"
//
// Descriptors written before SPEC-001 repeat the namespace inside `name`. They
// stay installable (the literal name is what the index is keyed by either way),
// so the check strips that prefix before judging. Only what remains has to be
// atomic. Cases that return nullopt:
//   • no `name`                          → cannot verify (gate's lenient stance)
//   • short name has no '.'              → conforming
//   • legacy `<ns>.<atomic>` spelling     → conforming (compat)
//
// Returns a ready-to-display diagnostic body on violation, nullopt otherwise.
std::optional<std::string>
xpkg_name_form_violation(std::string_view declaredNs,
                         std::string_view declaredName);
// Convenience: read `package.{namespace,name}` from a descriptor and apply
// `xpkg_name_form_violation`.
std::optional<std::string>
xpkg_name_form_violation_from_lua(std::string_view luaContent);
// The address xlings is asked to install (SPEC-001 §6):
// `<effectiveNamespace>:<literal package.name>`, or the bare literal name for a
// namespace-less package.
//
// WHY THIS IS ONE FUNCTION — the rule it enforces is "the descriptor the
// identity gate accepted supplies BOTH halves of the address". Deriving the
// name from the descriptor while taking the namespace from the request is what
// made an explicitly selected `compat` descriptor uninstallable when request
// and descriptor identity drifted: the wire target went out as
// `mcpplibs:gtest`, which no index is keyed by. The old spelling
// only ever worked because the literal `name` happened to read `compat.gtest`,
// so a hardcoded `compat.<short>` retry caught it.
//
// `requestNs` is the coordinate the caller resolved the dependency to. It is
// used in exactly two places: as the `indexDefaultNs` a descriptor that
// declares no namespace inherits, and as the whole address when there is no
// descriptor to read.
//
//   luaContent declares a namespace  → ns = descriptor's effective namespace
//   luaContent declares none         → ns = requestNs (index-default inheritance)
//   no luaContent / no `name`        → historical derivation, byte-for-byte:
//                                      name = requestNs.empty()
//                                           ? shortName : "<requestNs>.<shortName>"
//                                      so a descriptor that could not be read
//                                      fails exactly where it used to.
struct XpkgWireAddress {
    std::string ns;       // effective namespace ("" = namespace-less package)
    std::string name;     // LITERAL package.name — the index's wire key
    std::string target;   // "<ns>:<name>", or "<name>" when ns is empty
    bool operator==(const XpkgWireAddress&) const = default;
};
XpkgWireAddress xpkg_wire_address(std::string_view luaContent,
                                  std::string_view requestNs,
                                  std::string_view shortName);
// Resolve the lib-root path for a manifest:
//   1. `[lib].path` if explicitly set (cargo-style override),
//   2. otherwise the convention `src/<package-tail>.cppm`, where
//      `<package-tail>` is the last `.`-segment of [package].name
//      (e.g. `mcpplibs.tinyhttps` → `src/tinyhttps.cppm`).
// The returned path is relative to the package root unless the user
// passed an absolute path in `[lib].path`.
// Synthesize a Manifest from an xpkg .lua file's `mcpp = {}` segment.
// Used when a fetched dep has no source/mcpp.toml — the index entry's
// `mcpp = {}` workaround block carries the missing build info.
//
// The resulting Manifest is in-memory only; sourcePath is set to the
// supplied package name + version so error messages can refer to it.
//
// `platform` selects which per-OS section (linux/macosx/windows) is spliced
// into the parse. It is REQUIRED and axis-typed (#254): the per-OS sections
// carry sources, flags, deps and the xpm asset table, so a package compiled
// into the user's build must be spliced for the TARGET, while a host tool
// wants the HOST. Before #254 this defaulted to a compile-time host
// constant, which silently gave cross builds the wrong leg.
//
// TargetPlatform::for_lint_of() is the seam behind `mcpp xpkg parse
// --all-os`, which validates the sections a build never reads (they are
// skip-tabled, so a typo in the `windows` block is otherwise invisible on
// linux CI).
std::expected<Manifest, ManifestError>
synthesize_from_xpkg_lua(std::string_view luaContent,
                         std::string_view packageName,
                         std::string_view packageVersion,
                         const mcpp::toolchain::platform::PlatformKey& platform);

// mcpp#237: the mcpp-segment key vocabulary is a CLOSED whitelist (the parse
// loop's else-if chain). An unrecognised key is collected into
// `Manifest::xpkgUnknownKeys` and silently skipped — historically only `mcpp
// xpkg parse` surfaced it, so a descriptor written with `dependencies = {...}`
// (the real key is `deps`) built with the dependency silently dropped and NO
// diagnostic. `closest_known_xpkg_key` maps an unknown key back to its most
// likely intended key (well-known confusables like dependencies→deps, plus a
// small edit-distance fallback for typos); returns "" when nothing is close.
// The build-time warning that consumes it lives at the descriptor-adoption
// sites in prepare.cppm (which owns the ui layer) — the loud-failure principle
// (0.0.97 closed-grammar guard) extended to the xpkg build path.
std::string closest_known_xpkg_key(std::string_view unknownKey);
} // namespace mcpp::manifest

namespace mcpp::manifest {

// mcpp#237: the closed vocabulary of mcpp-segment keys — MUST stay in sync with
// the else-if chain in the parse loop below (any `key == "X"` handled there).
// Kept as one array so the did-you-mean suggester speaks the same vocabulary
// the parser accepts.
inline constexpr std::string_view kKnownXpkgKeys[] = {
    "cflags", "c_standard", "cxxflags", "defines", "deps", "features", "flags",
    "generated_files", "import_std", "include_dirs", "include_dirs_after", "lib",
    "private_include_dirs",
    "language", "ldflags",
    "linux", "macosx", "modules", "provides", "requires", "runtime",
    "scan_overrides",
    "schema", "sources", "standard", "target_cfg", "targets", "windows",
    "xlings", "feature-xlings",
    "license_files", "agent_skill_doc", "metadata",
    // The per-platform blocks of the rows that read their own (design
    // 2026-10-29 §5.1): the Web, Apple's phones, ok images, bare metal.
    "android", "emscripten", "ios", "openkal", "none",
};

// The keys of a segment's per-platform blocks: the three systems and the rows
// that read a block of their own (TargetPlatform::for_os).
inline constexpr std::string_view kDescriptorPlatformKeys[] = {
    "linux", "macosx", "windows", "android", "emscripten", "ios", "openkal", "none",
};

// Well-known confusables an edit-distance metric cannot bridge (the intended
// key is spelled very differently from what the user wrote).
inline constexpr std::pair<std::string_view, std::string_view> kXpkgKeyAliases[] = {
    { "dependencies", "deps" },
    { "dependency",   "deps" },
    // `requires` USED TO REDIRECT HERE and no longer does: it is a key in its
    // own right now, the symmetric half of `provides`. A redirect for a key that
    // exists is unreachable — `closest_known_xpkg_key` is consulted only for
    // UNKNOWN keys — and leaving it would be a claim this file no longer makes.
    // #296: `defines` is a real key now (package-level bare macros). Only the
    // singular misspelling needs redirecting, and it points at `defines` — the
    // old redirect to `flags` predates the key existing.
    { "define",       "defines" },
    { "feature",      "features" },
    { "source",       "sources" },
    { "target",       "targets" },
    { "include",      "include_dirs" },
    { "include_dir",  "include_dirs" },
    { "include_after",     "include_dirs_after" },
    { "include_dir_after", "include_dirs_after" },
};

std::string closest_known_xpkg_key(std::string_view unknownKey) {
    for (auto const& [wrong, right] : kXpkgKeyAliases)
        if (unknownKey == wrong) return std::string(right);

    // Small Levenshtein for single/double typos of a real key.
    auto edit_distance = [](std::string_view a, std::string_view b) {
        std::vector<std::size_t> prev(b.size() + 1), cur(b.size() + 1);
        for (std::size_t j = 0; j <= b.size(); ++j) prev[j] = j;
        for (std::size_t i = 1; i <= a.size(); ++i) {
            cur[0] = i;
            for (std::size_t j = 1; j <= b.size(); ++j) {
                std::size_t sub = prev[j - 1] + (a[i - 1] == b[j - 1] ? 0 : 1);
                cur[j] = std::min({ sub, prev[j] + 1, cur[j - 1] + 1 });
            }
            std::swap(prev, cur);
        }
        return prev[b.size()];
    };
    std::string_view best;
    std::size_t bestDist = 3;   // require distance ≤ 2 to suggest anything
    for (auto known : kKnownXpkgKeys) {
        auto d = edit_distance(unknownKey, known);
        if (d < bestDist) { bestDist = d; best = known; }
    }
    return std::string(best);
}


// =====================================================================
//  synthesize_from_xpkg_lua — parse mcpp = {} segment from an xpkg .lua
// =====================================================================
//
//  Scope: tiny Lua-subset reader specialised for our `mcpp = { ... }`
//  workaround block. We don't run real Lua; we just locate the mcpp
//  table and read a short list of typed fields out of it.

namespace {

std::expected<mcpp::pm::DependencySelector, ManifestError>
parse_xpkg_dependency_selector(std::string_view spelling,
                               const std::filesystem::path& sourcePath)
{
    auto parsed = mcpp::pm::parse_package_selector(spelling);
    if (!parsed) {
        return std::unexpected(ManifestError{
            parsed.error().message, sourcePath, 0, 0});
    }
    auto coordinate = mcpp::pm::normalize_package_selector(*parsed);
    return mcpp::pm::make_direct_dependency_selector(
        coordinate.namespace_, coordinate.shortName, spelling);
}

struct LuaCursor {
    std::string_view text;
    std::size_t      pos = 0;

    bool eof() const { return pos >= text.size(); }
    char peek() const { return pos < text.size() ? text[pos] : '\0'; }

    void skip_ws_and_comments() {
        while (!eof()) {
            char c = peek();
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == ',' || c == ';') {
                ++pos;
            } else if (c == '-' && pos + 1 < text.size() && text[pos + 1] == '-') {
                // Block comment --[[…]] / --[=[…]=] spans lines; otherwise
                // line comment to end of line.
                if (long_bracket_level_at(pos + 2) >= 0) {
                    pos += 2;
                    (void)read_long_bracket();
                } else {
                    while (!eof() && peek() != '\n') ++pos;
                }
            } else {
                break;
            }
        }
    }

    bool consume(char c) {
        skip_ws_and_comments();
        if (peek() == c) { ++pos; return true; }
        return false;
    }

    // Lua long-bracket support ([[…]], [=[…]=], …). Returns the level
    // (number of '=' between the brackets) if `at` starts a long-bracket
    // opening, -1 otherwise.
    int long_bracket_level_at(std::size_t at) const {
        if (at >= text.size() || text[at] != '[') return -1;
        std::size_t i = at + 1;
        int level = 0;
        while (i < text.size() && text[i] == '=') { ++level; ++i; }
        return (i < text.size() && text[i] == '[') ? level : -1;
    }

    // True when the next value token is a string in either spelling
    // (quoted or long-bracket). Skips leading ws/comments like read_string.
    bool at_string_start() {
        skip_ws_and_comments();
        return peek() == '"' || peek() == '\'' ||
               long_bracket_level_at(pos) >= 0;
    }

    // Read a long-bracket string; caller ensured `pos` is at an opening.
    // Content is verbatim (no escape processing); per Lua semantics a
    // newline immediately after the opening bracket is skipped.
    std::string read_long_bracket() {
        int level = long_bracket_level_at(pos);
        if (level < 0) return {};
        pos += 2 + static_cast<std::size_t>(level);   // consume [=*[
        if (pos < text.size() && (text[pos] == '\n' || text[pos] == '\r')) {
            char first = text[pos++];
            if (pos < text.size() && (text[pos] == '\n' || text[pos] == '\r') &&
                text[pos] != first)
                ++pos;                                 // \r\n / \n\r pair
        }
        std::string close = "]" + std::string(static_cast<std::size_t>(level), '=') + "]";
        auto end = text.find(close, pos);
        std::string out;
        if (end == std::string_view::npos) {           // unterminated
            out.assign(text.substr(pos));
            pos = text.size();
        } else {
            out.assign(text.substr(pos, end - pos));
            pos = end + close.size();
        }
        return out;
    }

    std::string read_string() {
        skip_ws_and_comments();
        if (long_bracket_level_at(pos) >= 0) return read_long_bracket();
        if (peek() != '"' && peek() != '\'') return {};
        char q = text[pos++];
        std::string out;
        while (!eof() && peek() != q) {
            if (peek() == '\\' && pos + 1 < text.size()) {
                ++pos;
                char e = text[pos++];
                switch (e) {
                    case 'n':  out.push_back('\n'); break;
                    case 't':  out.push_back('\t'); break;
                    case 'r':  out.push_back('\r'); break;
                    case '"':  out.push_back('"');  break;
                    case '\'': out.push_back('\''); break;
                    case '\\': out.push_back('\\'); break;
                    default:   out.push_back(e);
                }
            } else {
                out.push_back(text[pos++]);
            }
        }
        if (!eof()) ++pos;     // closing quote
        return out;
    }

    std::string read_ident() {
        skip_ws_and_comments();
        std::string out;
        while (!eof() && (std::isalnum(static_cast<unsigned char>(peek())) ||
                          peek() == '_'))
        {
            out.push_back(text[pos++]);
        }
        return out;
    }

    // Read either a bare ident or `["string"]`.
    std::string read_key() {
        skip_ws_and_comments();
        if (peek() == '[') {
            ++pos;
            auto s = read_string();
            skip_ws_and_comments();
            if (peek() == ']') ++pos;
            return s;
        }
        return read_ident();
    }

    // Read a Lua barewordy value: number/true/false/nil up to delimiter.
    std::string read_bareword() {
        skip_ws_and_comments();
        std::string out;
        while (!eof() && !std::isspace(static_cast<unsigned char>(peek())) &&
               peek() != ',' && peek() != '}' && peek() != ';')
        {
            out.push_back(text[pos++]);
        }
        return out;
    }

    // Skip an entire balanced { ... } block, string-aware.
    void skip_table() {
        if (!consume('{')) return;
        int depth = 1;
        while (!eof() && depth > 0) {
            char c = peek();
            if (c == '"' || c == '\'') {
                read_string();
                continue;
            } else if (c == '[' && long_bracket_level_at(pos) >= 0) {
                (void)read_long_bracket();
                continue;
            } else if (c == '-' && pos + 1 < text.size() && text[pos+1] == '-') {
                if (long_bracket_level_at(pos + 2) >= 0) {
                    pos += 2;
                    (void)read_long_bracket();
                } else {
                    while (!eof() && peek() != '\n') ++pos;
                }
                continue;
            } else if (c == '{') { ++depth; ++pos; }
            else if (c == '}') { --depth; ++pos; }
            else { ++pos; }
        }
    }

    // Read and consume a balanced { ... } block, returning the inner text.
    std::string read_table_body() {
        if (!consume('{')) return {};
        auto start = pos;
        int depth = 1;
        while (!eof() && depth > 0) {
            char c = peek();
            if (c == '"' || c == '\'') {
                read_string();
                continue;
            }
            if (c == '[' && long_bracket_level_at(pos) >= 0) {
                (void)read_long_bracket();
                continue;
            }
            if (c == '-' && pos + 1 < text.size() && text[pos + 1] == '-') {
                if (long_bracket_level_at(pos + 2) >= 0) {
                    pos += 2;
                    (void)read_long_bracket();
                } else {
                    while (!eof() && peek() != '\n') ++pos;
                }
                continue;
            }
            if (c == '{') {
                ++depth;
                ++pos;
                continue;
            }
            if (c == '}') {
                --depth;
                if (depth == 0) {
                    auto end = pos;
                    ++pos;
                    return std::string(text.substr(start, end - start));
                }
                ++pos;
                continue;
            }
            ++pos;
        }
        return {};
    }
};

// The entries of a table body in its order: TAKE is called with each key, the cursor
// at its value, and says whether to go on. A value it did not read is passed over.
template <class Take>
void each_entry(std::string_view body, Take&& take) {
    LuaCursor cur { body };
    while (cur.skip_ws_and_comments(), !cur.eof()) {
        const auto key = cur.read_key();
        if (key.empty()) { ++cur.pos; continue; }
        if (!cur.consume('=')) continue;
        cur.skip_ws_and_comments();
        const auto value = cur.pos;
        if (!take(key, cur)) return;
        if (cur.pos != value) continue;
        if (cur.peek() == '{') cur.skip_table();
        else if (cur.at_string_start()) (void)cur.read_string();
        else (void)cur.read_bareword();
    }
}

std::string top_level_table_body_for_key(std::string_view body, std::string_view wantedKey) {
    std::string out;
    each_entry(body, [&](std::string_view key, LuaCursor& cur) {
        if (key == wantedKey) out = cur.read_table_body();
        return key != wantedKey;
    });
    return out;
}

std::vector<std::string> top_level_keys(std::string_view body) {
    std::vector<std::string> out;
    each_entry(body, [&](std::string_view key, LuaCursor&) { out.emplace_back(key); return true; });
    return out;
}

// The value at the cursor as JSON text: a table whose first entry has a key is an
// object, another an array.
std::string lua_value_as_json(LuaCursor& cur) {
    auto quoted = [](std::string_view s) { return "\"" + mcpp::libs::json_fields::escaped(s) + "\""; };
    if (cur.at_string_start()) return quoted(cur.read_string());
    if (!cur.consume('{')) {
        const auto word = cur.read_bareword();
        return word.empty() || word == "nil" ? "null" : word;
    }
    std::string out;
    bool object = false;
    for (bool first = true; !cur.consume('}') && !cur.eof(); first = false) {
        const auto at = cur.pos;
        const auto key = cur.read_key();
        const bool keyed = !key.empty() && cur.consume('=');
        if (!keyed) cur.pos = at;
        if (first) object = keyed;
        if (!first) out += ",";
        if (object) out += quoted(key) + ":";
        const auto value = cur.pos;
        out += lua_value_as_json(cur);
        if (cur.pos == value) break;   // no value: the text is no Lua
    }
    return object ? "{" + out + "}" : "[" + out + "]";
}

// The value at the cursor as mcpp.toml's reader gives one, for a table that both files state.
mcpp::libs::toml::Value lua_value_as_toml(LuaCursor& cur) {
    if (cur.at_string_start()) return cur.read_string();
    if (!cur.consume('{')) {
        const auto word = cur.read_bareword();
        if (word == "true" || word == "false") return word == "true";
        std::int64_t number = 0;
        const auto [end, failed] = std::from_chars(word.data(), word.data() + word.size(), number);
        if (failed == std::errc{} && end == word.data() + word.size()) return number;
        return {};
    }
    mcpp::libs::toml::Table table;
    mcpp::libs::toml::Array array;
    while (!cur.consume('}') && !cur.eof()) {
        const auto at = cur.pos;
        const auto key = cur.read_key();
        const bool keyed = !key.empty() && cur.consume('=');
        if (!keyed) cur.pos = at;
        const auto value = cur.pos;
        auto read = lua_value_as_toml(cur);
        if (cur.pos == value) break;   // no value: the text is no Lua
        if (keyed) table.insert_or_assign(key, std::move(read));
        else array.push_back(std::move(read));
    }
    if (table.empty() && !array.empty()) return array;
    return table;
}

// `xlings` of a segment: `[xlings]` of a manifest, as far as a package of an index states one ---
// the packages its build uses. The environment and the overrides are a project's.
std::expected<void, std::string>
read_descriptor_xlings(const mcpp::libs::toml::Value& value, XlingsConfig& out) {
    if (!value.is_table()) return std::unexpected("`xlings` must be a table");
    for (auto const& [key, packages] : value.as_table()) {
        if ((key != "dependencies" && key != "workspace") || !packages.is_table())
            return std::unexpected(std::format("`xlings` of an index descriptor states `dependencies`, a table of "
                                               "package = version; it does not take '{}'", key));
        if (!out.table.empty() && out.table != key)
            return std::unexpected("`xlings.dependencies` and `xlings.workspace` are one table under two names; "
                                   "write every entry under `xlings.dependencies`");
        out.table = key;
        if (auto r = read_xlings_packages(packages.as_table(), std::format("xlings.{}", key), out); !r) return r;
    }
    return {};
}

// The non-negative integer bound to `wantedKey` at the top level of `body`,
// or 0: `revision = 1` reads 1, and a string, a negative or a fractional value
// reads as absent.
int top_level_nonneg_int_for_key(std::string_view body, std::string_view wantedKey) {
    LuaCursor cur { body };
    cur.skip_ws_and_comments();
    while (!cur.eof()) {
        auto key = cur.read_key();
        if (key.empty()) {
            cur.skip_ws_and_comments();
            if (cur.eof()) break;
            ++cur.pos;
            continue;
        }
        cur.skip_ws_and_comments();
        if (!cur.consume('=')) {
            cur.skip_ws_and_comments();
            continue;
        }
        cur.skip_ws_and_comments();
        if (cur.peek() == '{') { cur.skip_table(); cur.skip_ws_and_comments(); continue; }
        if (cur.at_string_start()) { (void)cur.read_string(); cur.skip_ws_and_comments(); continue; }
        const auto word = cur.read_bareword();
        if (key == wantedKey) {
            if (word.empty() || word.size() > 9
                || !std::ranges::all_of(word, [](char c) { return c >= '0' && c <= '9'; }))
                return 0;
            return std::stoi(std::string(word));
        }
        cur.skip_ws_and_comments();
    }
    return 0;
}

std::string top_level_string_value_for_key(std::string_view body, std::string_view wantedKey) {
    std::string out;
    each_entry(body, [&](std::string_view key, LuaCursor& cur) {
        const bool here = key == wantedKey && cur.at_string_start();
        if (here) out = cur.read_string();
        return !here;
    });
    return out;
}

// Strip Lua line comments (`-- ...\n`) and string contents from text,
// replacing them with spaces of the same length so positions are
// preserved. This is a simple-but-correct way to make the scanner
// in extract_mcpp_segment_body() ignore comments and strings without
// re-implementing a full Lua tokenizer.
std::string strip_lua_comments_and_strings(std::string_view text) {
    std::string out(text.size(), ' ');
    std::size_t i = 0;
    // Long-bracket opening at `at`? Returns level (count of '='), else -1.
    auto lb_level = [&](std::size_t at) -> int {
        if (at >= text.size() || text[at] != '[') return -1;
        std::size_t k = at + 1;
        int level = 0;
        while (k < text.size() && text[k] == '=') { ++level; ++k; }
        return (k < text.size() && text[k] == '[') ? level : -1;
    };
    // Blank [begin,end) preserving newlines for line-number fidelity.
    auto blank = [&](std::size_t begin, std::size_t end) {
        for (std::size_t d = begin; d < end && d < text.size(); ++d)
            out[d] = (text[d] == '\n') ? '\n' : ' ';
    };
    while (i < text.size()) {
        char c = text[i];
        // Comment: block (--[[…]] / --[=[…]=]) spans lines; else line comment.
        if (c == '-' && i + 1 < text.size() && text[i+1] == '-') {
            if (int lvl = lb_level(i + 2); lvl >= 0) {
                std::string close = "]" + std::string(static_cast<std::size_t>(lvl), '=') + "]";
                auto end = text.find(close, i + 2 + 2 + static_cast<std::size_t>(lvl));
                std::size_t stop = (end == std::string_view::npos)
                                 ? text.size() : end + close.size();
                blank(i, stop);
                i = stop;
                continue;
            }
            while (i < text.size() && text[i] != '\n') {
                out[i] = ' ';
                ++i;
            }
            continue;
        }
        // Long-bracket string: keep delimiters, blank content (it may
        // contain braces that would corrupt the structural depth count).
        if (int lvl = lb_level(i); lvl >= 0) {
            std::size_t openLen = 2 + static_cast<std::size_t>(lvl);
            for (std::size_t d = 0; d < openLen; ++d) out[i + d] = text[i + d];
            std::string close = "]" + std::string(static_cast<std::size_t>(lvl), '=') + "]";
            auto end = text.find(close, i + openLen);
            if (end == std::string_view::npos) {
                blank(i + openLen, text.size());
                i = text.size();
            } else {
                blank(i + openLen, end);
                for (std::size_t d = 0; d < close.size(); ++d) out[end + d] = text[end + d];
                i = end + close.size();
            }
            continue;
        }
        // String literal
        if (c == '"' || c == '\'') {
            char q = c;
            out[i] = c;        // keep opening quote so structure-aware search still sees it
            ++i;
            while (i < text.size() && text[i] != q) {
                if (text[i] == '\\' && i + 1 < text.size()) {
                    out[i]   = ' ';
                    out[i+1] = ' ';
                    i += 2;
                    continue;
                }
                out[i] = (text[i] == '\n') ? '\n' : ' ';
                ++i;
            }
            if (i < text.size()) {
                out[i] = q;     // closing quote
                ++i;
            }
            continue;
        }
        out[i] = c;
        ++i;
    }
    return out;
}

// Locate the body of `mcpp = { ... }` and return the inner content (no
// surrounding braces). Returns empty string if not found.
// M6.x: locate the `mcpp = ...` field at top level of an xpkg.lua and
// classify it as either a table body or a string path. Operates on a
// comment-/string-stripped copy so literal "mcpp = ..." inside Lua
// comments doesn't false-match.
McppField extract_mcpp_field_impl(std::string_view raw_text) {
    auto sanitized = strip_lua_comments_and_strings(raw_text);
    std::string_view text { sanitized };

    std::size_t p = 0;
    while ((p = text.find("mcpp", p)) != std::string_view::npos) {
        bool word_start = (p == 0 || (!std::isalnum(static_cast<unsigned char>(text[p-1]))
                                       && text[p-1] != '_'));
        if (!word_start) { ++p; continue; }
        std::size_t q = p + 4;
        if (q < text.size() && (std::isalnum(static_cast<unsigned char>(text[q])) ||
                                text[q] == '_')) { ++p; continue; }
        while (q < text.size() && (text[q] == ' ' || text[q] == '\t')) ++q;
        if (q >= text.size() || text[q] != '=') { ++p; continue; }
        ++q;
        while (q < text.size() && (text[q] == ' ' || text[q] == '\t' ||
                                    text[q] == '\n' || text[q] == '\r')) ++q;
        if (q >= text.size()) { ++p; continue; }

        // Discriminate: { → table body, " → string path
        if (text[q] == '{') {
            ++q;
            std::size_t body_start = q;
            int depth = 1;
            while (q < text.size() && depth > 0) {
                char c = text[q];
                if (c == '{') ++depth;
                else if (c == '}') {
                    --depth;
                    if (depth == 0) {
                        return McppField{
                            McppField::TableBody,
                            std::string(raw_text.substr(body_start, q - body_start))};
                    }
                }
                ++q;
            }
            return {};
        }
        if (text[q] == '"') {
            // string literal — but the sanitizer blanks string contents, so
            // re-locate the same `"..."` in raw_text and take its body.
            // Find the opening `"` at offset q in raw_text (offsets align
            // because sanitizer keeps positions).
            std::size_t s = q;
            if (s >= raw_text.size() || raw_text[s] != '"') { ++p; continue; }
            ++s;
            std::string val;
            while (s < raw_text.size() && raw_text[s] != '"') {
                if (raw_text[s] == '\\' && s + 1 < raw_text.size()) {
                    char nc = raw_text[s + 1];
                    switch (nc) {
                        case 'n': val.push_back('\n'); break;
                        case 't': val.push_back('\t'); break;
                        case '"': val.push_back('"');  break;
                        case '\\': val.push_back('\\'); break;
                        default: val.push_back(nc);
                    }
                    s += 2;
                } else {
                    val.push_back(raw_text[s++]);
                }
            }
            return McppField{ McppField::StringPath, std::move(val) };
        }
        ++p;
    }
    return {};
}

// Backward-compat: old API; prefer extract_mcpp_field for new callers.
std::string extract_mcpp_segment_body(std::string_view raw_text) {
    auto f = extract_mcpp_field_impl(raw_text);
    return f.kind == McppField::TableBody ? std::move(f.value) : std::string{};
}

} // namespace

McppField extract_mcpp_field(std::string_view luaContent) {
    return extract_mcpp_field_impl(luaContent);
}

std::string extract_xpkg_namespace(std::string_view luaContent) {
    auto packageBody = top_level_table_body_for_key(luaContent, "package");
    if (packageBody.empty()) return {};
    return top_level_string_value_for_key(packageBody, "namespace");
}

std::string extract_xpkg_name(std::string_view luaContent) {
    auto packageBody = top_level_table_body_for_key(luaContent, "package");
    if (packageBody.empty()) return {};
    return top_level_string_value_for_key(packageBody, "name");
}

XpkgIdentity canonical_xpkg_identity(std::string_view declaredNs,
                                     std::string_view declaredName,
                                     std::string_view indexDefaultNs) {
    // Step 1 — effective namespace: a descriptor that declares no namespace
    // inherits the namespace of the index it lives in. Matches xlings'
    // `effectiveNamespace` (its issue-381 design §2.2), so mcpp and xlings
    // agree on what a descriptor's namespace IS.
    std::string ns(declaredNs.empty() ? indexDefaultNs : declaredNs);
    std::string name(declaredName);

    // Step 2 — the short name. `namespace` owns the hierarchy and `name` is a
    // single atomic segment (SPEC-001 §2), so the identity is simply the two
    // declared fields. The only transformation is stripping a legacy
    // fully-qualified spelling: descriptors written before SPEC-001 repeat the
    // namespace inside `name` (`namespace="compat", name="compat.zlib"`), and
    // that prefix is not part of the short name.
    //
    // NOTE — this deliberately no longer splits on the LAST dot. That old rule
    // inferred a namespace the descriptor never declared: `namespace="a"` with
    // `name="a.b.c"` silently became `(a.b, c)`. Identity is now exactly what
    // the descriptor says; a `name` that still carries dots after the legacy
    // prefix is rejected by `xpkg_name_form_violation` instead of being
    // reinterpreted here.
    if (!ns.empty()) {
        std::string prefix = ns + ".";
        if (name.starts_with(prefix) && name.size() > prefix.size()) {
            name = name.substr(prefix.size());
        }
    }
    return XpkgIdentity{ std::move(ns), std::move(name) };
}

XpkgIdentity xpkg_declared_identity(std::string_view luaContent) {
    const auto package = top_level_table_body_for_key(luaContent, "package");
    return {top_level_string_value_for_key(package, "namespace"), top_level_string_value_for_key(package, "name")};
}

XpkgIdentity canonical_xpkg_identity_from_lua(std::string_view luaContent,
                                              std::string_view indexDefaultNs) {
    const auto declared = xpkg_declared_identity(luaContent);
    if (declared.name.empty()) return {};
    return canonical_xpkg_identity(declared.ns, declared.name, indexDefaultNs);
}

bool xpkg_lua_identity_matches(std::string_view luaContent,
                               std::string_view ns,
                               std::string_view shortName,
                               bool allowLegacyBareDefault,
                               std::string_view indexDefaultNs) {
    return xpkg_identity_matches(xpkg_declared_identity(luaContent), ns, shortName, allowLegacyBareDefault,
                                 indexDefaultNs);
}

bool xpkg_identity_matches(const XpkgIdentity& declared,
                           std::string_view ns,
                           std::string_view shortName,
                           bool allowLegacyBareDefault,
                           std::string_view indexDefaultNs) {
    if (declared.name.empty()) return true;   // no declared name → cannot verify, accept

    // Reduce the descriptor to its canonical (ns, name) tuple (design doc §4.2),
    // then match per the unified model.
    auto id = canonical_xpkg_identity(declared.ns, declared.name, indexDefaultNs);

    // The single atomic name must equal the requested short name in every mode.
    if (id.name != shortName) return false;

    // Discovery (empty request ns, e.g. `mcpp new --template X`): the caller
    // derives the namespace from the descriptor, so a name match is enough.
    if (ns.empty()) return true;

    // Namespace omission has already normalized to the one default namespace.
    // A `compat` package is a different identity and must be selected
    // explicitly. A legacy no-namespace descriptor is admitted only under the
    // compatibility flag because old default-index descriptors omitted ns.
    if (ns == kDefaultNamespace) {
        return id.ns == kDefaultNamespace
            || (allowLegacyBareDefault && id.ns.empty());
    }

    // Qualified request (concrete namespace: compat, xim, a custom/nested ns):
    // exact namespace equality. Cross-namespace collisions are structurally
    // impossible — a foreign `(xim, zlib)` never equals `(compat, zlib)`.
    return id.ns == ns;
}

XpkgWireAddress xpkg_wire_address(std::string_view luaContent,
                                  std::string_view requestNs,
                                  std::string_view shortName)
{
    XpkgWireAddress addr;

    // The literal `name` is the wire key — never a value mcpp re-derives.
    auto literal = luaContent.empty() ? std::string{}
                                      : extract_xpkg_name(luaContent);
    if (!literal.empty()) {
        addr.name = std::move(literal);
        // A descriptor that declares no namespace inherits the one owned by the
        // index it was found in, which at this seam is the request coordinate —
        // the same rule `xpkg_lua_identity_matches` used to accept it.
        addr.ns = extract_xpkg_namespace(luaContent);
        if (addr.ns.empty()) addr.ns = std::string(requestNs);
    } else {
        // No descriptor (index not synced yet): keep the historical derivation
        // so the failure stays where it was rather than moving earlier.
        addr.ns   = std::string(requestNs);
        addr.name = requestNs.empty()
            ? std::string(shortName)
            : std::format("{}.{}", requestNs, shortName);
    }

    addr.target = addr.ns.empty()
        ? addr.name
        : std::format("{}:{}", addr.ns, addr.name);
    return addr;
}

std::optional<std::string>
xpkg_name_form_violation(std::string_view declaredNs,
                         std::string_view declaredName)
{
    if (declaredName.empty()) return std::nullopt;   // cannot verify → lenient

    // Legacy fully-qualified spelling: `namespace="compat", name="compat.zlib"`.
    // Descriptors written before SPEC-001 look like this and remain installable
    // (the literal name is what the index is keyed by, either way), so accept
    // them — but only when the remainder is a single atomic segment.
    std::string_view shortName = declaredName;
    if (!declaredNs.empty()) {
        std::string prefix = std::string(declaredNs) + ".";
        if (declaredName.starts_with(prefix) &&
            declaredName.size() > prefix.size()) {
            shortName = declaredName.substr(prefix.size());
        }
    }

    if (shortName.find('.') == std::string_view::npos) return std::nullopt;

    // What's left carries dots that `namespace` does not account for. Identity
    // is (namespace, name) where `namespace` is the dotted path and `name` is
    // ONE segment (SPEC-001 §2/§3.2), so the hierarchy has to move into
    // `namespace` — mcpp will not guess where the split belongs.
    auto lastDot = shortName.rfind('.');
    auto suggestedNsTail = shortName.substr(0, lastDot);
    auto suggestedShort  = shortName.substr(lastDot + 1);
    std::string suggestedNs = declaredNs.empty()
        ? std::string(suggestedNsTail)
        : std::string(declaredNs) + "." + std::string(suggestedNsTail);

    return std::format(
        "package.name must be a single atomic segment — the hierarchy belongs "
        "in package.namespace\n"
        "         namespace = \"{}\"\n"
        "         name      = \"{}\"          <-- short name \"{}\" still carries a '.'\n"
        "       Identity is (namespace, name): `namespace` is the dotted path,\n"
        "       `name` is ONE segment. Move the depth into the namespace:\n"
        "         namespace = \"{}\"\n"
        "         name      = \"{}\"",
        declaredNs, declaredName, shortName, suggestedNs, suggestedShort);
}

std::optional<std::string>
xpkg_name_form_violation_from_lua(std::string_view luaContent)
{
    const auto declared = xpkg_declared_identity(luaContent);
    return xpkg_name_form_violation(declared.ns, declared.name);
}

namespace {
std::vector<XpkgVersionEntry>
entries_of_first_block(std::string_view luaContent,
                       const mcpp::toolchain::platform::PlatformKey& platformAxis);
}

// THE ARTIFACT THAT IS ONE FOR EVERY TARGET (mcpp#911 G6; SPEC-016 §7). A target
// reads the blocks its row names; when the descriptor has none of them, a
// version whose artifact is the same in every block it has -- the source archive
// of a package built from source -- is the target's too, and its versions are
// those. A prebuilt payload differs per block and stays the block's.
std::vector<XpkgVersionEntry>
list_xpkg_version_entries(std::string_view luaContent,
                          const mcpp::toolchain::platform::PlatformKey& platformAxis) {
    auto direct = entries_of_first_block(luaContent, platformAxis);
    if (!direct.empty()) return direct;
    std::vector<std::vector<XpkgVersionEntry>> blocks;
    for (auto key : mcpp::toolchain::platform::xpkg_platforms) {
        auto one = entries_of_first_block(luaContent,
            mcpp::toolchain::platform::TargetPlatform::with_keys({std::string(key)}));
        if (!one.empty()) blocks.push_back(std::move(one));
    }
    if (blocks.empty()) return direct;
    std::vector<XpkgVersionEntry> out;
    for (auto const& e : blocks.front()) {
        const bool same = std::ranges::all_of(blocks, [&](auto const& b) {
            auto it = std::ranges::find(b, e.version, &XpkgVersionEntry::version);
            return it != b.end() && it->alias == e.alias && it->sha256 == e.sha256
                && (e.alias || !e.sha256.empty());
        });
        if (same) out.push_back(e);
    }
    return out;
}

namespace {
// THE STRUCTURE OF A SANITIZED DESCRIPTOR (strip_lua_comments_and_strings):
// comments and string contents are blanks, so a brace or a key found here is
// the descriptor's, and a position here is the same position in the original
// text, where a string's contents are read.
struct LuaScan {
    std::string_view text;

    // The position of `name` written as a key (`name =`) at or after `from`.
    std::size_t word_at_lhs(std::string_view name, std::size_t from) const {
        std::size_t p = from;
        while ((p = text.find(name, p)) != std::string_view::npos) {
            bool word_start = (p == 0 ||
                (!std::isalnum(static_cast<unsigned char>(text[p-1])) && text[p-1] != '_'));
            std::size_t after = p + name.size();
            bool word_end = (after >= text.size() ||
                (!std::isalnum(static_cast<unsigned char>(text[after])) && text[after] != '_'));
            if (!word_start || !word_end) { ++p; continue; }
            std::size_t q = after;
            while (q < text.size() && (text[q] == ' ' || text[q] == '\t' ||
                                       text[q] == '\n' || text[q] == '\r')) ++q;
            if (q < text.size() && text[q] == '=') return p;
            ++p;
        }
        return std::string_view::npos;
    }

    std::size_t open_brace(std::size_t from) const {
        std::size_t q = from;
        while (q < text.size() && text[q] != '{') ++q;
        return q < text.size() ? q : std::string_view::npos;
    }

    // The brace that closes the table opened at `open`.
    std::size_t table_end(std::size_t open) const {
        int depth = 1;
        std::size_t q = open + 1;
        while (q < text.size() && depth > 0) {
            char c = text[q];
            if (c == '{') ++depth;
            else if (c == '}') {
                --depth;
                if (depth == 0) return q;
            }
            ++q;
        }
        return std::string_view::npos;
    }

    // The table `key = { ... }` written directly inside the table [open, end],
    // as its braces; none when the table does not hold it at its own level.
    std::optional<std::pair<std::size_t, std::size_t>>
    table_in(std::string_view key, std::size_t open, std::size_t end) const {
        for (std::size_t from = open + 1; from < end;) {
            const auto at = word_at_lhs(key, from);
            if (at == std::string_view::npos || at >= end) return std::nullopt;
            if (depth_at(open, at) == 1) {
                const auto o = open_brace(at);
                if (o == std::string_view::npos || o >= end) return std::nullopt;
                const auto e = table_end(o);
                if (e == std::string_view::npos || e > end) return std::nullopt;
                return std::pair{o, e};
            }
            from = at + key.size();
        }
        return std::nullopt;
    }

    // `local <name> = { ... }` at the top level of the descriptor, as its braces.
    std::optional<std::pair<std::size_t, std::size_t>> local_table(std::string_view name) const {
        for (std::size_t from = 0;;) {
            const auto at = word_at_lhs(name, from);
            if (at == std::string_view::npos) return std::nullopt;
            std::size_t b = at;
            while (b > 0 && (text[b - 1] == ' ' || text[b - 1] == '\t')) --b;
            const bool declared = b >= 5 && text.substr(b - 5, 5) == "local"
                && (b == 5 || !std::isalnum(static_cast<unsigned char>(text[b - 6])));
            if (declared && depth_at(0, at) == 0) {
                const auto o = open_brace(at);
                std::size_t q = at + name.size();
                while (q < o && (text[q] == ' ' || text[q] == '\t' || text[q] == '\n' || text[q] == '\r' || text[q] == '=')) ++q;
                if (o == std::string_view::npos || q != o) return std::nullopt;
                const auto e = table_end(o);
                if (e == std::string_view::npos) return std::nullopt;
                return std::pair{o, e};
            }
            from = at + name.size();
        }
    }

    // The table `["<key>"] = { ... }` written directly inside [open, end]. The
    // key is read from `original`, where the sanitized text blanked it.
    std::optional<std::pair<std::size_t, std::size_t>>
    keyed_table_in(std::string_view original, std::string_view key, std::size_t open, std::size_t end) const {
        for (std::size_t q = open + 1; q < end; ++q) {
            if (text[q] != '[') continue;
            std::size_t r = q + 1;
            while (r < end && (text[r] == ' ' || text[r] == '\t')) ++r;
            if (r >= end || (text[r] != '"' && text[r] != '\'')) continue;
            const char quote = text[r];
            const std::size_t start = ++r;
            while (r < end && text[r] != quote && text[r] != '\n') ++r;
            if (r >= end || text[r] != quote || original.substr(start, r - start) != key) continue;
            if (depth_at(open, q) != 1) continue;
            std::size_t v = r + 1;
            while (v < end && (text[v] == ' ' || text[v] == '\t' || text[v] == ']' || text[v] == '='
                               || text[v] == '\n' || text[v] == '\r')) ++v;
            if (v >= end || text[v] != '{') return std::nullopt;
            const auto e = table_end(v);
            if (e == std::string_view::npos || e > end) return std::nullopt;
            return std::pair{v, e};
        }
        return std::nullopt;
    }

    // How deep `at` is below the table opened at `open` (1: directly inside it).
    int depth_at(std::size_t open, std::size_t at) const {
        int depth = 0;
        for (std::size_t q = open; q < at; ++q) {
            if (text[q] == '{') ++depth;
            else if (text[q] == '}') --depth;
        }
        return depth;
    }

    // The `xpm = { ... }` table, as its braces.
    std::optional<std::pair<std::size_t, std::size_t>> xpm_table() const {
        const auto xpm_pos = word_at_lhs("xpm", 0);
        if (xpm_pos == std::string_view::npos) return std::nullopt;
        const auto xpm_open = open_brace(xpm_pos);
        if (xpm_open == std::string_view::npos) return std::nullopt;
        const auto xpm_end = table_end(xpm_open);
        if (xpm_end == std::string_view::npos) return std::nullopt;
        return std::pair{xpm_open, xpm_end};
    }

    // `xpm.<platform>`, the platform being the first of the axis's keys the
    // xpm table has a block for.
    std::optional<std::pair<std::size_t, std::size_t>>
    platform_table(const mcpp::toolchain::platform::PlatformKey& platformAxis) const {
        const auto xpm = xpm_table();
        if (!xpm) return std::nullopt;
        for (auto const& key : platformAxis.keys())
            if (auto t = table_in(key, xpm->first, xpm->second)) return t;
        return std::nullopt;
    }

    // THE PLATFORM REFERENCE (xpackage V1; libxpkg 0.0.64): a block that
    // writes `inherits = "<platform>"`, or `ref = "<platform>"`, holds what it
    // does not declare itself from that platform's block -- the versions it
    // lacks, and its `deps` when it has none. One artifact for every system
    // is written once this way. The blocks the axis reads, its own first, then
    // each platform referred to in turn; a reference to a platform xpm has no
    // block for, or back into the chain, ends it, as it does for the
    // installer (`platform_reference_problems` names both to a lint).
    std::vector<std::pair<std::size_t, std::size_t>>
    platform_chain(std::string_view original, const mcpp::toolchain::platform::PlatformKey& platformAxis) const {
        std::vector<std::pair<std::size_t, std::size_t>> chain;
        const auto xpm = xpm_table();
        if (!xpm) return chain;
        std::vector<std::string> seen;
        for (auto const& key : platformAxis.keys())
            if (table_in(key, xpm->first, xpm->second)) { seen.push_back(key); break; }
        while (!seen.empty()) {
            const auto block = table_in(seen.back(), xpm->first, xpm->second);
            if (!block) break;
            chain.push_back(*block);
            const auto parent = referred_platform(original, *block);
            if (parent.empty() || std::ranges::contains(seen, parent)) break;
            seen.push_back(parent);
        }
        return chain;
    }

    // The platform a block refers to, or empty. `inherits` is read first, as
    // the installer reads it.
    std::string referred_platform(std::string_view original, std::pair<std::size_t, std::size_t> block) const {
        const auto body = original.substr(block.first + 1, block.second - block.first - 1);
        auto parent = top_level_string_value_for_key(body, "inherits");
        return parent.empty() ? top_level_string_value_for_key(body, "ref") : parent;
    }
};

std::vector<XpkgVersionEntry>
entries_of_first_block(std::string_view luaContent,
                       const mcpp::toolchain::platform::PlatformKey& platformAxis) {
    // Locate `xpm = { ... <platform> = { ["X.Y.Z"] = {...}, ... } ... }`.
    // We work on a sanitized copy so quoted version keys remain locatable
    // by their offsets in the original text.
    auto sanitized = strip_lua_comments_and_strings(luaContent);
    std::string_view text { sanitized };
    const LuaScan scan{ text };
    std::vector<XpkgVersionEntry> versions;
    auto find_table_end = [&](std::size_t open) { return scan.table_end(open); };

    const auto chain = scan.platform_chain(luaContent, platformAxis);
    if (chain.empty()) return versions;

    // Does this entry body declare `ref = ...` at its own top level? Nested
    // tables are skipped so a `url = { ref = ... }` (no such shape today, but
    // the scanner should not depend on that) cannot make a real release look
    // like a pointer.
    auto entry_is_alias = [&](std::size_t open, std::size_t end) -> bool {
        int depth = 0;
        std::size_t p = open + 1;
        while (p < end) {
            const char c = text[p];
            if (c == '{') { ++depth; ++p; continue; }
            if (c == '}') { --depth; ++p; continue; }
            if (depth == 0 && (c == 'r') &&
                (p == open + 1 ||
                 (!std::isalnum(static_cast<unsigned char>(text[p-1])) && text[p-1] != '_')) &&
                text.compare(p, 3, "ref") == 0) {
                std::size_t after = p + 3;
                const bool word_end = (after >= end ||
                    (!std::isalnum(static_cast<unsigned char>(text[after])) && text[after] != '_'));
                std::size_t w = after;
                while (w < end && (text[w] == ' ' || text[w] == '\t' ||
                                   text[w] == '\n' || text[w] == '\r')) ++w;
                if (word_end && w < end && text[w] == '=') return true;
            }
            ++p;
        }
        return false;
    };

    // Inside platform table: scan for ["X.Y.Z"] = { ... }, skipping each
    // entry's own body so nested bracket keys are not read as versions. A
    // block referred to adds the versions the blocks before it lack.
    for (std::size_t link = 0; link < chain.size(); ++link) {
        const auto [plat_open, plat_end] = chain[link];
        const std::size_t inherited = versions.size();
        auto declared = [&](std::string_view version) {
            return link > 0 && std::ranges::contains(
                std::span(versions).first(inherited), version, &XpkgVersionEntry::version);
        };
        std::size_t q = plat_open + 1;
        while (q < plat_end) {
            if (text[q] != '[') { ++q; continue; }
            std::size_t r = q + 1;
            while (r < plat_end && (text[r] == ' ' || text[r] == '\t')) ++r;
            if (r >= plat_end || (text[r] != '"' && text[r] != '\'')) { ++q; continue; }
            const char quote = text[r];
            ++r;
            const std::size_t key_start = r;
            while (r < plat_end && text[r] != quote && text[r] != '\n') ++r;
            if (r >= plat_end || text[r] != quote) { ++q; continue; }
            XpkgVersionEntry e;
            e.version = std::string(luaContent.substr(key_start, r - key_start));

            // Past the closing quote: `] = <value>`. Only a table value can be an
            // alias, and only a table value has a body worth skipping.
            std::size_t v = r + 1;
            auto skip_blank = [&] {
                while (v < plat_end && (text[v] == ' ' || text[v] == '\t' ||
                                        text[v] == '\n' || text[v] == '\r')) ++v;
            };
            skip_blank();
            if (v < plat_end && text[v] == ']') ++v;
            skip_blank();
            if (v < plat_end && text[v] == '=') ++v;
            skip_blank();
            if (v < plat_end && text[v] == '{') {
                const auto entry_end = find_table_end(v);
                if (entry_end != std::string_view::npos && entry_end <= plat_end) {
                    e.alias = entry_is_alias(v, entry_end);
                    e.sha256 = top_level_string_value_for_key(
                        luaContent.substr(v + 1, entry_end - v - 1), "sha256");
                    e.prebuilt = top_level_string_value_for_key(
                        luaContent.substr(v + 1, entry_end - v - 1), "mcpp_prebuilt");
                    e.revision = top_level_nonneg_int_for_key(
                        luaContent.substr(v + 1, entry_end - v - 1), "revision");
                    if (!declared(e.version)) versions.push_back(std::move(e));
                    q = entry_end + 1;
                    continue;
                }
            }
            // A VERSION STATED THROUGH A LOCAL TABLE (`versions["1.2.1"]`, or the
            // table's own name), a form the index wrote for 28 packages: read
            // through the reference. Before, it read as revision 0 while the
            // installer, which runs the descriptor, recorded 1, and every build
            // reinstalled the package. Any other form is unread, never revision 0.
            e.revision = std::nullopt;
            e.unread = true;
            auto ident = [&](std::size_t at) {
                std::size_t n = at;
                while (n < plat_end && (std::isalnum(static_cast<unsigned char>(text[n])) || text[n] == '_')) ++n;
                return n;
            };
            if (v < plat_end && (std::isalpha(static_cast<unsigned char>(text[v])) || text[v] == '_')) {
                const std::size_t name_end = ident(v);
                std::size_t w = name_end;
                while (w < plat_end && (text[w] == ' ' || text[w] == '\t')) ++w;
                std::optional<std::pair<std::size_t, std::size_t>> body = scan.local_table(text.substr(v, name_end - v));
                std::size_t after = name_end;
                if (body && w < plat_end && text[w] == '[') {
                    std::size_t k = w + 1;
                    while (k < plat_end && (text[k] == ' ' || text[k] == '\t')) ++k;
                    const char quote = k < plat_end ? text[k] : '\0';
                    std::size_t kend = quote == '"' || quote == '\'' ? k + 1 : plat_end;
                    while (kend < plat_end && text[kend] != quote) ++kend;
                    body = kend < plat_end
                        ? scan.keyed_table_in(luaContent, luaContent.substr(k + 1, kend - k - 1), body->first, body->second)
                        : std::nullopt;
                    after = kend + 1;
                }
                if (body) {
                    const auto [o, end] = *body;
                    e.alias = entry_is_alias(o, end);
                    e.sha256 = top_level_string_value_for_key(luaContent.substr(o + 1, end - o - 1), "sha256");
                    e.prebuilt = top_level_string_value_for_key(luaContent.substr(o + 1, end - o - 1), "mcpp_prebuilt");
                    e.revision = top_level_nonneg_int_for_key(luaContent.substr(o + 1, end - o - 1), "revision");
                    e.unread = false;
                }
                if (!declared(e.version)) versions.push_back(std::move(e));
                q = after;
                continue;
            }
            if (!declared(e.version)) versions.push_back(std::move(e));
            q = r + 1;
        }
    }
    return versions;
}
}  // namespace

std::vector<std::string> xpkg_platform_blocks(std::string_view luaContent) {
    auto keys = top_level_keys(extract_mcpp_segment_body(luaContent));
    std::erase_if(keys, [](auto const& key) { return !std::ranges::contains(kDescriptorPlatformKeys, key); });
    return keys;
}

std::vector<XpkgBlockOmission> xpkg_block_omissions(std::string_view luaContent) {
    std::vector<XpkgBlockOmission> out;
    const auto body = extract_mcpp_segment_body(luaContent);
    const auto blocks = xpkg_platform_blocks(luaContent);
    for (auto const& own : blocks) {
        const auto read = mcpp::toolchain::platform::descriptor_keys_for_os(own);
        const auto borrowed = std::ranges::find_if(read, [&](auto const& key) {
            return key != own && std::ranges::contains(blocks, key);
        });
        if (borrowed == read.end()) continue;
        const auto stated = top_level_keys(top_level_table_body_for_key(body, own));
        auto keys = top_level_keys(top_level_table_body_for_key(body, *borrowed));
        std::erase_if(keys, [&](auto const& key) { return std::ranges::contains(stated, key); });
        if (!keys.empty()) out.push_back({ own, *borrowed, std::move(keys) });
    }
    return out;
}

std::vector<std::string> xpkg_platform_reference_problems(std::string_view luaContent) {
    std::vector<std::string> out;
    const auto sanitized = strip_lua_comments_and_strings(luaContent);
    const LuaScan scan{ sanitized };
    const auto xpm = scan.xpm_table();
    if (!xpm) return out;
    for (auto os : mcpp::toolchain::platform::xpkg_platforms) {
        std::vector<std::string> seen{ std::string(os) };
        auto block = scan.table_in(os, xpm->first, xpm->second);
        std::string problem;
        while (block && problem.empty()) {
            const auto parent = scan.referred_platform(luaContent, *block);
            if (parent.empty()) break;
            if (std::ranges::contains(seen, parent))
                problem = std::format("platform '{}' refers to '{}', which refers back to it", seen.back(), parent);
            else if (!(block = scan.table_in(parent, xpm->first, xpm->second)))
                problem = std::format("platform '{}' refers to '{}', which xpm has no table for", seen.back(), parent);
            seen.push_back(parent);
        }
        if (!problem.empty() && !std::ranges::contains(out, problem)) out.push_back(std::move(problem));
    }
    return out;
}

std::vector<std::string>
list_xpkg_versions(std::string_view luaContent,
                   const mcpp::toolchain::platform::PlatformKey& platformAxis) {
    std::vector<std::string> out;
    for (auto& e : list_xpkg_version_entries(luaContent, platformAxis))
        out.push_back(std::move(e.version));
    return out;
}

std::vector<std::string>
xpkg_runtime_deps(std::string_view luaContent,
                  const mcpp::toolchain::platform::PlatformKey& platformAxis) {
    std::vector<std::string> out;
    const auto sanitized = strip_lua_comments_and_strings(luaContent);
    const LuaScan scan{ sanitized };
    // A block without `deps` takes the ones of the block it refers to.
    std::optional<std::pair<std::size_t, std::size_t>> list;
    for (auto const& block : scan.platform_chain(luaContent, platformAxis))
        if ((list = scan.table_in("deps", block.first, block.second))) break;
    if (!list) return out;
    if (auto runtime = scan.table_in("runtime", list->first, list->second)) list = runtime;
    // The strings directly inside the list; a nested table (`build = {...}`)
    // is another list.
    for (std::size_t q = list->first + 1; q < list->second; ++q) {
        const char c = scan.text[q];
        if (c == '{') { q = scan.table_end(q); if (q == std::string_view::npos) break; continue; }
        if (c != '"' && c != '\'') continue;
        const auto close = scan.text.find(c, q + 1);
        if (close == std::string_view::npos || close > list->second) break;
        out.emplace_back(luaContent.substr(q + 1, close - q - 1));
        q = close;
    }
    return out;
}

// #487 — the union view over a descriptor's per-OS version tables, for
// display in `mcpp add` suggestions and `mcpp search`. Sorted
// semver-descending and deduplicated by exact key.
//
// Ordering parses each key with the SemVer grammar; a key that does not parse
// keeps its original text (#363's lesson: an arbitrary index key cannot be
// reproduced from its parsed form), sorts AFTER every parsable key, and orders
// among itself lexicographically. Equal-Version keys written differently
// (e.g. "1.0" vs "1.0.0") keep their first-seen input order.
std::vector<std::string> merge_xpkg_versions_desc(
    const std::vector<std::vector<std::string>>& perPlatform) {
    // Each key parsed once, beside the key, rather than on every comparison:
    // the comparator is called O(n log n) times and the parse is the whole cost.
    std::vector<std::pair<std::string,
                          std::expected<mcpp::version_req::Version, std::string>>> keyed;
    for (const auto& list : perPlatform)
        for (const auto& key : list)
            if (std::ranges::none_of(keyed,
                                     [&](const auto& k) { return k.first == key; }))
                keyed.emplace_back(key, mcpp::version_req::parse_version(key));

    // Parsable keys descend; unparsable ones sort after them, among themselves
    // by their own text (#363: an arbitrary index key cannot be reconstructed
    // from a parsed form, so it is never rewritten). `stable_sort` is what
    // keeps equal-comparing spellings -- `1.0` and `1.0.0` -- in first-seen
    // order, which is the order the platform tables were read in.
    std::ranges::stable_sort(keyed, [](const auto& a, const auto& b) {
        if (a.second && b.second) return *b.second < *a.second;
        if (a.second) return true;
        if (b.second) return false;
        return a.first < b.first;
    });

    std::vector<std::string> out;
    out.reserve(keyed.size());
    for (auto& [key, _] : keyed) out.push_back(std::move(key));
    return out;
}

std::string join_versions_desc(const std::vector<std::string>& versions,
                               std::size_t keep) {
    std::string joined;
    const auto shown = std::min(versions.size(), keep);
    for (std::size_t i = 0; i < shown; ++i) {
        if (i) joined += ", ";
        joined += versions[i];
    }
    if (shown < versions.size()) joined += ", ...";
    return joined;
}

XpkgCatalogFields xpkg_catalog_fields(std::string_view lua) {
    XpkgCatalogFields out;
    // The first `<key> =` at the start of a line (after indentation): the
    // package table's own key, not a word inside a string or a nested table
    // further down, which descriptors indent deeper and place later.
    const auto key_at = [&](std::string_view key) -> std::size_t {
        std::size_t pos = 0;
        while ((pos = lua.find(key, pos)) != std::string_view::npos) {
            std::size_t b = pos;
            while (b > 0 && (lua[b - 1] == ' ' || lua[b - 1] == '\t')) --b;
            std::size_t e = pos + key.size();
            while (e < lua.size() && (lua[e] == ' ' || lua[e] == '\t')) ++e;
            if ((b == 0 || lua[b - 1] == '\n') && e < lua.size() && lua[e] == '=') return e + 1;
            pos += key.size();
        }
        return std::string_view::npos;
    };
    const auto quoted = [&](std::size_t from, std::size_t until, std::vector<std::string>& into) {
        for (std::size_t p = from; p < until && p < lua.size(); ++p) {
            if (lua[p] != '"') continue;
            auto q = lua.find('"', p + 1);
            if (q == std::string_view::npos || q > until) break;
            into.emplace_back(lua.substr(p + 1, q - p - 1));
            p = q;
        }
    };
    if (auto at = key_at("licenses"); at != std::string_view::npos) {
        auto open = lua.find('{', at), close = lua.find('}', at);
        if (open != std::string_view::npos && close != std::string_view::npos && open < close)
            quoted(open, close, out.licenses);
    }
    if (auto at = key_at("repo"); at != std::string_view::npos) {
        std::vector<std::string> one;
        quoted(at, lua.find('\n', at), one);
        if (!one.empty()) out.repo = one.front();
    }
    return out;
}

std::vector<std::string> all_xpkg_versions_desc(std::string_view luaContent) {
    // An alias (`["latest"] = { ref = "..." }`) names a version and is not one:
    // the list says what is published, and the alias's target is in it.
    std::vector<std::vector<std::string>> perPlatform;
    perPlatform.reserve(std::size(mcpp::toolchain::platform::xpkg_platforms));
    for (auto os : mcpp::toolchain::platform::xpkg_platforms) {
        auto& versions = perPlatform.emplace_back();
        for (auto& e : list_xpkg_version_entries(luaContent, mcpp::toolchain::platform::TargetPlatform::for_lint_of(os)))
            if (!e.alias) versions.push_back(std::move(e.version));
    }
    return merge_xpkg_versions_desc(perPlatform);
}

// Parses the `{ { glob = "...", cflags/cxxflags/asmflags/defines = {...} },
// ... }` array-of-tables shape shared by `[build]`-level `flags` and #253's
// `features.<name>.flags` — one entry grammar, two anchoring keys. `ctxLabel`
// names the anchoring key in error messages ("flags" or "features.X.flags").
// The cursor must sit on the opening '{' of the array; on success it is
// consumed past the closing '}'. Parsed entries are appended to `dst`.
static std::optional<ManifestError>
parse_glob_flags_array(LuaCursor& cur, const std::filesystem::path& sourcePath,
                       std::string_view ctxLabel, std::vector<GlobFlags>& dst)
{
    if (!cur.consume('{')) {
        return ManifestError{
            std::format("expected '{{' after `{} =`", ctxLabel), sourcePath, 0, 0};
    }
    cur.skip_ws_and_comments();
    while (!cur.eof() && cur.peek() != '}') {
        if (!cur.consume('{')) {
            return ManifestError{
                std::format("expected '{{' opening a `{}` entry", ctxLabel),
                sourcePath, 0, 0};
        }
        GlobFlags gf;
        cur.skip_ws_and_comments();
        while (!cur.eof() && cur.peek() != '}') {
            auto sub = cur.read_key();
            if (sub.empty()) break;
            if (!cur.consume('=')) {
                return ManifestError{
                    std::format("expected '=' in `{}` entry", ctxLabel),
                    sourcePath, 0, 0};
            }
            cur.skip_ws_and_comments();
            if (sub == "glob") {
                gf.glob = cur.read_string();
                cur.skip_ws_and_comments();
                continue;
            }
            std::vector<std::string>* dstList =
                  sub == "cflags"   ? &gf.cflags
                : sub == "cxxflags" ? &gf.cxxflags
                : sub == "asmflags" ? &gf.asmflags
                : sub == "defines"  ? &gf.defines
                : nullptr;
            if (!dstList) {
                return ManifestError{
                    std::format("unknown {} key '{}' (expected glob/"
                                "cflags/cxxflags/asmflags/defines)", ctxLabel, sub),
                    sourcePath, 0, 0};
            }
            if (!cur.consume('{')) {
                return ManifestError{
                    std::format("expected '{{' after {} entry key '{}'", ctxLabel, sub),
                    sourcePath, 0, 0};
            }
            cur.skip_ws_and_comments();
            while (!cur.eof() && cur.peek() != '}') {
                auto s = cur.read_string();
                if (!s.empty()) dstList->push_back(std::move(s));
                cur.skip_ws_and_comments();
            }
            cur.consume('}');
            cur.skip_ws_and_comments();
        }
        cur.consume('}');
        if (gf.glob.empty()) {
            return ManifestError{
                std::format("`{}` entry is missing its `glob` key", ctxLabel),
                sourcePath, 0, 0};
        }
        dst.push_back(std::move(gf));
        cur.skip_ws_and_comments();
    }
    cur.consume('}');
    return std::nullopt;
}

std::expected<Manifest, ManifestError>
synthesize_from_xpkg_lua(std::string_view luaContent,
                         std::string_view packageName,
                         std::string_view packageVersion,
                         const mcpp::toolchain::platform::PlatformKey& platform)
{
    auto body = extract_mcpp_segment_body(luaContent);
    if (body.empty()) {
        return std::unexpected(ManifestError{
            std::format(
                "package '{}' has no `mcpp = {{}}` segment in its index entry "
                "and the source has no mcpp.toml — cannot derive a manifest.",
                packageName),
            std::format("xpkg-lua of {}@{}", packageName, packageVersion),
            0, 0});
    }
    // The first of the axis's keys the segment has a table for (design
    // 2026-10-29 §5.1): a target reads the blocks its row names, in order, and
    // never the build machine's.
    for (auto const& osKey : platform.keys())
        if (auto platformBody = top_level_table_body_for_key(body, osKey);
            !platformBody.empty()) {
            body += "\n";
            body += platformBody;
            break;
        }

    Manifest m;
    m.sourcePath  = std::format("xpkg-lua://{}@{}", packageName, packageVersion);
    m.package.name    = std::string(packageName);
    m.package.version = std::string(packageVersion);
    // What the entry says of the package, as `[package]' says it in a manifest. A list of several licences states no
    // expression that joins them.
    m.package.description = top_level_string_value_for_key(top_level_table_body_for_key(luaContent, "package"), "description");
    if (auto fields = xpkg_catalog_fields(luaContent); true) {
        m.package.repo = std::move(fields.repo);
        if (fields.licenses.size() == 1) m.package.license = std::move(fields.licenses.front());
    }
    m.package.standard = "c++23";
    m.language.standard   = "c++23";
    m.language.modules    = true;
    m.language.importStd  = true;

    std::string stated;   // `standard`
    std::vector<mcpp::libs::toml::Value> featureTools;   // `feature-xlings`, read once the features are
    LuaCursor cur { body };
    cur.skip_ws_and_comments();

    while (!cur.eof()) {
        cur.skip_ws_and_comments();
        if (cur.eof()) break;
        auto key = cur.read_key();
        if (key.empty()) {
            cur.skip_ws_and_comments();
            if (cur.eof()) break;
            ++cur.pos;            // unknown char — advance and retry
            continue;
        }
        cur.skip_ws_and_comments();
        if (!cur.consume('=')) {
            return std::unexpected(ManifestError{
                std::format("malformed mcpp segment near key '{}'", key),
                m.sourcePath, 0, 0});
        }
        cur.skip_ws_and_comments();

        if      (key == "language") {
            auto v = cur.read_string();
            if (!v.empty()) {
                m.language.standard = v;
                m.package.standard = v;
                // The second of the two parse paths that must fill this, per
                // Package::standardDeclared. It is set for the same reason it
                // is set in toml.cppm — the key was present — and NOT as a
                // statement that the package requires that level: a descriptor
                // generator writes `language` for every package, including C
                // libraries with `import_std = false`. Consumers that need
                // "the author asked for it" must additionally scope to
                // author-owned manifests.
                m.package.standardDeclared = true;
            }
        }
        // As `[package] standard`: the level of the package's own units. `language`, which nearly
        // every descriptor carries as a generated line, keeps its reading beside it.
        else if (key == "standard") { stated = cur.read_string(); }
        else if (key == "import_std") {
            auto v = cur.read_bareword();
            m.language.importStd = (v == "true");
        }
        // `lib = "<path>"` (mcpp#797): the interface root, as `[lib] path` states it
        // in a manifest. Relative to the version directory; `*/` stands for the
        // archive's wrapping directory, as in `sources`.
        else if (key == "lib") {
            auto v = cur.read_string();
            if (v.empty())
                return std::unexpected(ManifestError{
                    "expected a path string after `lib =`", m.sourcePath, 0, 0});
            m.lib.path = v;
        }
        else if (key == "modules") {
            // `{ "a", "b", ... }`
            if (!cur.consume('{')) {
                return std::unexpected(ManifestError{
                    "expected '{' after `modules =`", m.sourcePath, 0, 0});
            }
            cur.skip_ws_and_comments();
            while (!cur.eof() && cur.peek() != '}') {
                auto s = cur.read_string();
                if (!s.empty()) m.modules.exports_.push_back(std::move(s));
                cur.skip_ws_and_comments();
            }
            cur.consume('}');
        }
        else if (key == "license_files") {
            // design 2026-11-16 §4.3: the package's license files, globs
            // relative to its root.
            if (!cur.consume('{')) {
                return std::unexpected(ManifestError{
                    "expected '{' after `license_files =`", m.sourcePath, 0, 0});
            }
            std::vector<std::string> files;
            cur.skip_ws_and_comments();
            while (!cur.eof() && cur.peek() != '}') {
                auto s = cur.read_string();
                if (!s.empty()) files.push_back(std::move(s));
                cur.skip_ws_and_comments();
            }
            cur.consume('}');
            m.package.licenseFiles = std::move(files);
        }
        else if (key == "agent_skill_doc") {
            // design 2026-12-06 §4.6.1: the package's sheet, relative to the
            // payload's root: a path, or `{ path = "...", lines = N }`.
            std::string path;
            std::optional<std::size_t> lines;
            cur.skip_ws_and_comments();
            if (cur.peek() == '{') {
                auto body = cur.read_table_body();
                LuaCursor tc { body };
                tc.skip_ws_and_comments();
                while (!tc.eof()) {
                    auto sub = tc.read_key();
                    tc.skip_ws_and_comments();
                    if (sub.empty() || !tc.consume('=')) {
                        return std::unexpected(ManifestError{
                            "agent_skill_doc: a path, or a table of `path` and `lines`", m.sourcePath, 0, 0});
                    }
                    if (sub == "path") path = tc.read_string();
                    else if (sub == "lines") {
                        const auto n = tc.read_bareword();
                        std::size_t v = 0;
                        auto [end, ec] = std::from_chars(n.data(), n.data() + n.size(), v);
                        if (ec != std::errc{} || end != n.data() + n.size() || v == 0)
                            return std::unexpected(ManifestError{
                                "agent_skill_doc: `lines` is a whole number above 0", m.sourcePath, 0, 0});
                        lines = v;
                    } else {
                        return std::unexpected(ManifestError{std::format(
                            "agent_skill_doc: unknown key '{}'; the table states `path` and `lines`", sub),
                            m.sourcePath, 0, 0});
                    }
                    tc.skip_ws_and_comments();
                    tc.consume(',');
                    tc.skip_ws_and_comments();
                }
            } else {
                path = cur.read_string();
            }
            if (auto problem = agent_skill_doc_problem(path); !problem.empty())
                return std::unexpected(ManifestError{std::format("agent_skill_doc: {}", problem), m.sourcePath, 0, 0});
            m.package.agentSkillDoc = std::move(path);
            m.package.agentSkillDocLines = lines;
        }
        else if (key == "sources") {
            if (!cur.consume('{')) {
                return std::unexpected(ManifestError{
                    "expected '{' after `sources =`", m.sourcePath, 0, 0});
            }
            cur.skip_ws_and_comments();
            while (!cur.eof() && cur.peek() != '}') {
                auto s = cur.read_string();
                if (!s.empty()) {
                    m.modules.sources.push_back(s);
                    m.buildConfig.sources.push_back(std::move(s));   // M5.0 mirror
                    // The descriptor said `sources`, so record that it did.
                    // Harmless today — this synthesiser never runs
                    // apply_defaults_and_infer, and it REFUSES a descriptor with
                    // no sources at all — but leaving the flag false here means
                    // an xpkg manifest that ever reached that function would
                    // have its explicit list replaced by the default glob.
                    m.buildConfig.sourcesDeclared = true;
                }
                cur.skip_ws_and_comments();
            }
            cur.consume('}');
        }
        else if (key == "include_dirs") {
            // M5.0: shipped headers exposed to dependents AND used by this
            // package's own compile (mcpp's symmetric include_dirs semantics).
            if (!cur.consume('{')) {
                return std::unexpected(ManifestError{
                    "expected '{' after `include_dirs =`", m.sourcePath, 0, 0});
            }
            cur.skip_ws_and_comments();
            while (!cur.eof() && cur.peek() != '}') {
                auto s = cur.read_string();
                if (!s.empty()) m.buildConfig.includeDirs.emplace_back(s);
                cur.skip_ws_and_comments();
            }
            cur.consume('}');
        }
        else if (key == "private_include_dirs") {
            // Of `include_dirs`, the entries that stop at the package
            // boundary. See BuildInputs::privateIncludeDirs.
            if (!cur.consume('{')) {
                return std::unexpected(ManifestError{
                    "expected '{' after `private_include_dirs =`",
                    m.sourcePath, 0, 0});
            }
            cur.skip_ws_and_comments();
            while (!cur.eof() && cur.peek() != '}') {
                auto s = cur.read_string();
                if (!s.empty()) m.buildConfig.privateIncludeDirs.emplace_back(s);
                cur.skip_ws_and_comments();
            }
            cur.consume('}');
        }
        else if (key == "include_dirs_after") {
            // #249: header dirs searched AFTER the toolchain's system dirs
            // (-idirafter). Use for extracted-tarball roots that contain
            // files shadowing standard headers on case-insensitive
            // filesystems (ffmpeg's VERSION vs libc++'s <version>).
            if (!cur.consume('{')) {
                return std::unexpected(ManifestError{
                    "expected '{' after `include_dirs_after =`", m.sourcePath, 0, 0});
            }
            cur.skip_ws_and_comments();
            while (!cur.eof() && cur.peek() != '}') {
                auto s = cur.read_string();
                if (!s.empty()) m.buildConfig.includeDirsAfter.emplace_back(s);
                cur.skip_ws_and_comments();
            }
            cur.consume('}');
        }
        else if (key == "provides" || key == "requires") {
            // Package-level capabilities (Feature System v2 S3): this package
            // satisfies the listed abstract capability names for any dependent
            // that `requires` them. `{ "blas", "lapack", ... }`.
            //
            // `requires` is the symmetric half: what this package needs a
            // target-side layer to resolve to. Both arrays serve the same two
            // populations — names under the reserved `mcpp:` prefix are layers
            // the engine acts on, everything else belongs to the feature system.
            auto* dst = (key == "provides") ? &m.provides : &m.requires_;
            if (!cur.consume('{')) {
                return std::unexpected(ManifestError{
                    std::format("expected '{{' after `{} =`", key),
                    m.sourcePath, 0, 0});
            }
            cur.skip_ws_and_comments();
            while (!cur.eof() && cur.peek() != '}') {
                // A `requires` entry may be a table, `{ layer = "...",
                // visibility = "private" }` (design 2026-10-26 §6.3): the same
                // two members the TOML form takes, read the same way.
                if (key == "requires" && cur.peek() == '{') {
                    cur.consume('{');
                    std::string layer, visibility = "public";
                    cur.skip_ws_and_comments();
                    while (!cur.eof() && cur.peek() != '}') {
                        auto k = cur.read_key();
                        cur.skip_ws_and_comments();
                        if (!cur.consume('='))
                            return std::unexpected(ManifestError{
                                "expected '=' in a `requires` entry", m.sourcePath, 0, 0});
                        auto v = cur.read_string();
                        if (k == "layer") layer = std::move(v);
                        else if (k == "visibility") visibility = std::move(v);
                        else
                            return std::unexpected(ManifestError{std::format(
                                "`requires`: `{}` is not a member of a requirement; the members "
                                "are `layer` and `visibility`", k), m.sourcePath, 0, 0});
                        cur.skip_ws_and_comments();
                        cur.consume(',');
                        cur.skip_ws_and_comments();
                    }
                    cur.consume('}');
                    if (visibility == "private") {
                        if (!layer.starts_with("mcpp:c++-abi="))
                            return std::unexpected(ManifestError{std::format(
                                "`requires`: visibility = \"private\" is for `mcpp:c++-abi=<impl>` "
                                "only, and `{}` is another layer [requires-private-layer]", layer),
                                m.sourcePath, 0, 0});
                        m.privateRequires.push_back(std::move(layer));
                    } else if (!layer.empty()) {
                        m.requires_.push_back(std::move(layer));
                    }
                } else {
                    auto s = cur.read_string();
                    if (!s.empty()) dst->push_back(std::move(s));
                }
                cur.skip_ws_and_comments();
                cur.consume(',');
                cur.skip_ws_and_comments();
            }
            cur.consume('}');
        }
        else if (key == "generated_files") {
            // `{ ["relative/path"] = "contents", ... }`
            if (!cur.consume('{')) {
                return std::unexpected(ManifestError{
                    "expected '{' after `generated_files =`", m.sourcePath, 0, 0});
            }
            cur.skip_ws_and_comments();
            while (!cur.eof() && cur.peek() != '}') {
                auto path = cur.read_key();
                if (path.empty()) break;
                cur.skip_ws_and_comments();
                if (!cur.consume('=')) {
                    return std::unexpected(ManifestError{
                        "expected '=' in `generated_files` entry", m.sourcePath, 0, 0});
                }
                auto content = cur.read_string();
                m.buildConfig.generatedFiles.emplace(path, std::move(content));
                cur.skip_ws_and_comments();
            }
            cur.consume('}');
        }
        else if (key == "flags") {
            // `{ { glob = "...", cflags = {...}, cxxflags = {...},
            //     asmflags = {...}, defines = {...} }, ... }` — per-glob
            // compile flags (G4), same ordered data model as mcpp.toml's
            // [build] flags array. Lua array-of-tables preserves order.
            // Entry grammar shared with features.<name>.flags (#253).
            if (auto err = parse_glob_flags_array(
                    cur, m.sourcePath, "flags", m.buildConfig.globFlags)) {
                return std::unexpected(std::move(*err));
            }
        }
        else if (key == "target_cfg") {
            // `{ ["cfg(...)"] = { cflags = {...}, cxxflags = {...},
            //    ldflags = {...}, sources = {...} }, ... }` — deferred
            // platform-conditional build config (L1), the same data model as
            // mcpp.toml's [target.'cfg(...)'.build]. Evaluated against the
            // RESOLVED target in prepare_build (root and dependency alike),
            // so arch-gated sources (x86 .asm) work under cross builds.
            if (!cur.consume('{')) {
                return std::unexpected(ManifestError{
                    "expected '{' after `target_cfg =`", m.sourcePath, 0, 0});
            }
            cur.skip_ws_and_comments();
            while (!cur.eof() && cur.peek() != '}') {
                auto pred = cur.read_key();
                if (pred.empty()) break;
                if (!cur.consume('=') || !cur.consume('{')) {
                    return std::unexpected(ManifestError{
                        std::format("expected `= {{` after target_cfg entry '{}'", pred),
                        m.sourcePath, 0, 0});
                }
                ConditionalConfig cc;
                cc.predicate = pred;
                cur.skip_ws_and_comments();
                while (!cur.eof() && cur.peek() != '}') {
                    auto sub = cur.read_key();
                    if (sub.empty()) break;
                    // #258: per-glob flags reach conditional sections through
                    // the same entry grammar `flags` uses at the top level.
                    if (sub == "flags") {
                        if (!cur.consume('=')) {
                            return std::unexpected(ManifestError{
                                std::format("expected `=` after target_cfg '{}'.flags",
                                            pred),
                                m.sourcePath, 0, 0});
                        }
                        if (auto err = parse_glob_flags_array(
                                cur, m.sourcePath,
                                std::format("target_cfg.{}.flags", pred),
                                cc.inputs.globFlags)) {
                            return std::unexpected(std::move(*err));
                        }
                        cur.skip_ws_and_comments();
                        continue;
                    }
                    std::vector<std::string>* dst =
                          sub == "cflags"   ? &cc.inputs.cflags
                        : sub == "cxxflags" ? &cc.inputs.cxxflags
                        : sub == "ldflags"  ? &cc.inputs.ldflags
                        : sub == "sources"  ? &cc.inputs.sources
                        : sub == "defines"  ? &cc.inputs.defines
                        : nullptr;
                    // Unknown sub-keys stay a HARD ERROR here. The shared
                    // BuildInputs parser must not be read as licence to relax
                    // a grammar that was already closed (mcpp.toml's own
                    // unknown-key policy is a separate question — #263).
                    std::vector<std::filesystem::path>* pathDst =
                          sub == "include_dirs"       ? &cc.inputs.includeDirs
                        : sub == "private_include_dirs" ? &cc.inputs.privateIncludeDirs
                        : sub == "include_dirs_after" ? &cc.inputs.includeDirsAfter
                        : nullptr;
                    if (!dst && !pathDst) {
                        return std::unexpected(ManifestError{
                            std::format("unknown target_cfg key '{}' (expected "
                                        "cflags/cxxflags/ldflags/sources/defines/"
                                        "flags/include_dirs/private_include_dirs/"
                                        "include_dirs_after)", sub),
                            m.sourcePath, 0, 0});
                    }
                    if (!cur.consume('=') || !cur.consume('{')) {
                        return std::unexpected(ManifestError{
                            std::format("expected `= {{` after target_cfg '{}'.{}",
                                        pred, sub),
                            m.sourcePath, 0, 0});
                    }
                    cur.skip_ws_and_comments();
                    while (!cur.eof() && cur.peek() != '}') {
                        auto s = cur.read_string();
                        if (!s.empty()) {
                            if (dst) dst->push_back(std::move(s));
                            else     pathDst->emplace_back(std::move(s));
                        }
                        cur.skip_ws_and_comments();
                    }
                    cur.consume('}');
                    cur.skip_ws_and_comments();
                }
                cur.consume('}');
                // The same question the mcpp.toml reader asks, asked the same
                // way. This list omitted `privateIncludeDirs`, which this loop
                // fills.
                if (!mcpp::manifest::is_empty(cc))
                    m.conditionalConfigs.push_back(std::move(cc));
                cur.skip_ws_and_comments();
            }
            cur.consume('}');
            // The order the mcpp.toml reader gives them: a more specific
            // selector applies later (SPEC-004 §3.1.1, #728).
            mcpp::manifest::cfg::order_by_specificity(m.conditionalConfigs);
        }
        else if (key == "targets") {
            // `{ ["name"] = { kind = "lib" }, ... }`
            if (!cur.consume('{')) {
                return std::unexpected(ManifestError{
                    "expected '{' after `targets =`", m.sourcePath, 0, 0});
            }
            cur.skip_ws_and_comments();
            while (!cur.eof() && cur.peek() != '}') {
                auto tname = cur.read_key();
                if (tname.empty()) { cur.skip_ws_and_comments(); break; }
                cur.skip_ws_and_comments();
                if (!cur.consume('=')) break;
                cur.skip_ws_and_comments();
                if (!cur.consume('{')) break;

                Target t;
                t.name = tname;
                t.kind = Target::Library;     // default
                cur.skip_ws_and_comments();
                while (!cur.eof() && cur.peek() != '}') {
                    auto sub = cur.read_key();
                    cur.skip_ws_and_comments();
                    if (!cur.consume('=')) break;
                    cur.skip_ws_and_comments();
                    if (sub == "kind") {
                        auto k = cur.read_string();
                        if      (k == "lib" || k == "library")     t.kind = Target::Library;
                        else if (k == "bin" || k == "binary")      t.kind = Target::Binary;
                        else if (k == "shared" || k == "dylib"
                              || k == "so" || k == "shlib")        t.kind = Target::SharedLibrary;
                        // #622 A3: a descriptor's target can be `app` too --
                        // read exactly like `mcpp.toml` (`toml.cppm`), so a
                        // Form B package can publish an application.
                        else if (k == "app" || k == "application") t.kind = Target::Application;
                    } else if (sub == "linkage") {
                        // #642 E1: the library's default form, read exactly as
                        // `mcpp.toml` reads it; validated below, once `kind` is
                        // known whichever order the two were written in.
                        t.linkageDefault = cur.read_string();
                        t.linkageDeclaredBy = std::format(
                            "targets.{} linkage = \"{}\"", tname, t.linkageDefault);
                    } else if (sub == "main") {
                        t.main = cur.read_string();
                    } else if (sub == "soname") {
                        t.soname = cur.read_string();
                    } else if (sub == "windows_auto_export") {
                        auto raw = cur.read_bareword();
                        if (raw != "true" && raw != "false")
                            return std::unexpected(ManifestError{
                                std::format("targets.{}.windows_auto_export must be a boolean", tname),
                                m.sourcePath, 0, 0});
                        t.windowsAutoExport = raw == "true";
                        t.windowsAutoExportDeclared = true;
                    } else if (sub == "required_features") {
                        // #355: without this, a Form B descriptor could not
                        // express the cost gate that makes an optional host
                        // tool affordable — e.g. compat.protobuf's `protoc`
                        // needs libprotoc's ~157 extra TUs, which must NOT be
                        // compiled for the consumers that only want the
                        // runtime. mcpp.toml has read this since the target
                        // gate landed; the descriptor parser silently dropped
                        // it, so the target was either always or never built.
                        if (cur.peek() == '{') {
                            cur.consume('{');
                            cur.skip_ws_and_comments();
                            while (!cur.eof() && cur.peek() != '}') {
                                auto s = cur.read_string();
                                if (!s.empty()) t.requiredFeatures.push_back(std::move(s));
                                cur.skip_ws_and_comments();
                            }
                            cur.consume('}');
                        } else {
                            (void)cur.read_bareword();
                        }
                    } else {
                        // unknown subfield — skip its value
                        cur.skip_ws_and_comments();
                        if (cur.peek() == '{') cur.skip_table();
                        else (void)cur.read_bareword();
                    }
                    cur.skip_ws_and_comments();
                }
                cur.consume('}');
                if (auto msg = validate_target_soname(t, std::format("targets.{}.", tname))) {
                    return std::unexpected(ManifestError{*msg, m.sourcePath, 0, 0});
                }
                if (!t.linkageDefault.empty()) {
                    if (auto msg = linkage_problem(
                            std::format("targets.{}", tname), t.linkageDefault, t.kind);
                        !msg.empty())
                        return std::unexpected(ManifestError{msg, m.sourcePath, 0, 0});
                }
                m.targets.push_back(std::move(t));
                cur.skip_ws_and_comments();
            }
            cur.consume('}');
        }
        else if (key == "features") {
            // `{ ["main"] = { sources = { "*/gtest_main.cc" } }, ... }`
            // Registers the feature (so it's a known feature) and, when it
            // carries `sources`, records them as feature-gated source globs
            // (excluded by default; included only when the feature is active —
            // resolved in prepare_build). A feature with no `sources` is still
            // registered (empty implied set) so it can be requested/validated.
            if (!cur.consume('{')) {
                return std::unexpected(ManifestError{
                    "expected '{' after `features =`", m.sourcePath, 0, 0});
            }
            cur.skip_ws_and_comments();
            while (!cur.eof() && cur.peek() != '}') {
                auto fname = cur.read_key();
                if (fname.empty()) { cur.skip_ws_and_comments(); break; }
                cur.skip_ws_and_comments();
                if (!cur.consume('=')) break;
                cur.skip_ws_and_comments();
                if (!cur.consume('{')) break;
                // register the feature (no implied features for now)
                m.featuresMap.try_emplace(fname, std::vector<std::string>{});
                cur.skip_ws_and_comments();
                while (!cur.eof() && cur.peek() != '}') {
                    auto sub = cur.read_key();
                    cur.skip_ws_and_comments();
                    if (!cur.consume('=')) break;
                    cur.skip_ws_and_comments();
                    if (sub == "deps" && cur.peek() == '{') {
                        // Feature-activated optional deps (Stage 2a):
                        //   deps = { ["compat.openblas"] = "0.3.x", ... }
                        // Same flat/dotted form as the top-level `deps` table.
                        cur.consume('{');
                        cur.skip_ws_and_comments();
                        while (!cur.eof() && cur.peek() != '}') {
                            auto dname = cur.read_key();
                            if (dname.empty()) break;
                            cur.skip_ws_and_comments();
                            if (!cur.consume('=')) break;
                            cur.skip_ws_and_comments();
                            auto dver = cur.read_string();
                            DependencySpec spec;
                            spec.version = dver;
                            auto selector = parse_xpkg_dependency_selector(
                                dname, m.sourcePath);
                            if (!selector)
                                return std::unexpected(selector.error());
                            spec.namespace_ =
                                selector->candidates.front().namespace_;
                            spec.shortName =
                                selector->candidates.front().shortName;
                            spec.candidates = std::move(selector->candidates);
                            spec.legacyCandidateSearch =
                                dname.find('.') != std::string::npos
                                && !dname.starts_with(std::string(
                                    mcpp::pm::kDefaultNamespace) + ".");
                            m.featureDeps[fname][selector->stableMapKey] =
                                std::move(spec);
                            cur.skip_ws_and_comments();
                        }
                        cur.consume('}');
                    } else if (sub == "flags" && cur.peek() == '{') {
                        // #253: per-feature per-glob compile flags — the same
                        // entry grammar as the build-level `flags` key, gated
                        // by this feature. Folded into buildConfig.globFlags
                        // at activation (prepare_build), AFTER base entries,
                        // so feature rules win via "last flag wins". Private,
                        // per-TU, non-propagating (contrast `defines`).
                        if (auto err = parse_glob_flags_array(
                                cur, m.sourcePath,
                                std::format("features.{}.flags", fname),
                                m.buildConfig.featureFlags[fname])) {
                            return std::unexpected(std::move(*err));
                        }
                    } else {
                    // Feature subfields that carry a string array. `sources`
                    // gates source globs; `defines` carries package-owned macros
                    // (Stage 1); `include_dirs` the package's include directories
                    // while the feature is active (design 2026-12-21 D7);
                    // `requires`/`provides` declare capabilities
                    // (Stage 3). All share the `{ "...", ... }` shape.
                    std::vector<std::string>* arr =
                        sub == "implies"  ? &m.featuresMap[fname]
                      : sub == "sources"  ? &m.buildConfig.featureSources[fname]
                      : sub == "defines"  ? &m.buildConfig.featureDefines[fname]
                      : sub == "include_dirs" ? &m.buildConfig.featureIncludeDirs[fname]
                      : sub == "requires" ? &m.featureRequires[fname]
                      : sub == "provides" ? &m.featureProvides[fname]
                      : nullptr;
                    if (arr && cur.peek() == '{') {
                        cur.consume('{');
                        cur.skip_ws_and_comments();
                        while (!cur.eof() && cur.peek() != '}') {
                            auto s = cur.read_string();
                            if (!s.empty()) arr->push_back(std::move(s));
                            cur.skip_ws_and_comments();
                        }
                        cur.consume('}');
                    } else if (sub == "description") {
                        // mcpp#992: one line for a reader of the features, a
                        // string as in `mcpp.toml` (SPEC-004 §16).
                        if (cur.peek() != '"' && cur.peek() != '\'')
                            return std::unexpected(ManifestError{
                                std::format("features.{}.description must be a string", fname),
                                m.sourcePath, 0, 0});
                        m.featureDescriptions[fname] = cur.read_string();
                    } else if (sub == "requires_abi" && cur.peek() == '{') {
                        // `requires_abi = { threads = true }` -- see
                        // Manifest::featureRequiresAbiThreads. An older mcpp
                        // records this key as unknown and skips it.
                        auto abiBody = cur.read_table_body();
                        LuaCursor ab{abiBody};
                        ab.skip_ws_and_comments();
                        while (!ab.eof()) {
                            auto ak = ab.read_key();
                            if (ak.empty()) {
                                ab.skip_ws_and_comments();
                                if (!ab.eof()) ++ab.pos;
                                continue;
                            }
                            if (!ab.consume('=')) break;
                            ab.skip_ws_and_comments();
                            auto av = ab.read_bareword();
                            if (ak != "threads" || (av != "true" && av != "false"))
                                return std::unexpected(ManifestError{
                                    std::format("features.{}.requires_abi.{}: the "
                                                "members are `threads`, a boolean",
                                                fname, ak),
                                    m.sourcePath, 0, 0});
                            m.featureRequiresAbiThreads[fname] = (av == "true");
                            ab.skip_ws_and_comments();
                        }
                    } else {
                        // Unknown subfield — skip its value, but RECORD it so
                        // the adoption-site diagnostic (warn_unknown_xpkg_keys,
                        // prepare.cppm) can name it: a descriptor author writing
                        // an unsupported per-feature key (e.g.
                        // `features.X.ldflags`) used to be silently
                        // swallowed, leaving the feature half-configured with
                        // no signal.
                        m.xpkgUnknownKeys.push_back(
                            std::format("features.{}.{}", fname, sub));
                        if (cur.peek() == '{') cur.skip_table();
                        else (void)cur.read_bareword();
                    }
                    }
                    cur.skip_ws_and_comments();
                }
                cur.consume('}');
                // #243: partition `dep/feat` tokens collected under this
                // feature's `implies` into featureForwards (Cargo parity).
                // Mirrors the TOML surface — both grammars share the one split
                // point split_feature_forward_token; the `deps` branch above is
                // untouched (that is featureDeps, a different concern).
                if (auto fmi = m.featuresMap.find(fname); fmi != m.featuresMap.end()) {
                    std::vector<std::string> localImplies;
                    for (auto& tok : fmi->second) {
                        if (auto fwd = mcpp::pm::split_feature_forward_token(tok))
                            m.featureForwards[fname].push_back(std::move(*fwd));
                        else
                            localImplies.push_back(std::move(tok));
                    }
                    fmi->second = std::move(localImplies);
                }
                cur.skip_ws_and_comments();
            }
            cur.consume('}');
        }
        else if (key == "deps") {
            // `{ ["name"] = "version", ["ns.name"] = "version", ... }`
            // The mcpp segment uses the flat / dotted form only — namespaced
            // subtables would require a richer Lua parser than we have here,
            // and the same expressivity is reachable by writing
            //     ["mcpplibs.cmdline"] = "0.0.2"
            // which the consumer side accepts identically.
            if (!cur.consume('{')) {
                return std::unexpected(ManifestError{
                    "expected '{' after `deps =`", m.sourcePath, 0, 0});
            }
            cur.skip_ws_and_comments();
            while (!cur.eof() && cur.peek() != '}') {
                auto dname = cur.read_key();
                if (dname.empty()) break;
                cur.skip_ws_and_comments();
                if (!cur.consume('=')) break;
                cur.skip_ws_and_comments();
                // The value is either a bare version string (the long-standing
                // form) or a table. #355 needs the table form so a Form B
                // descriptor can request a HOST tool from a dependency:
                //   ["compat.protobuf"] = { version = "35.1", tools = {"protoc"} }
                // Only the VALUE position becomes a table — namespaced
                // subtables still are not supported, which is the limit the
                // original comment was describing.
                std::string dver;
                std::vector<std::string> dtools;
                bool dhostModule = false, dreexport = false, dhostModuleDeclared = false;
                if (cur.peek() == '{') {
                    cur.consume('{');
                    cur.skip_ws_and_comments();
                    while (!cur.eof() && cur.peek() != '}') {
                        auto dk = cur.read_key();
                        if (dk.empty()) break;
                        cur.skip_ws_and_comments();
                        if (!cur.consume('=')) break;
                        cur.skip_ws_and_comments();
                        if (dk == "version") {
                            dver = cur.read_string();
                        } else if (dk == "tools" && cur.peek() == '{') {
                            cur.consume('{');
                            cur.skip_ws_and_comments();
                            while (!cur.eof() && cur.peek() != '}') {
                                auto s = cur.read_string();
                                if (!s.empty()) dtools.push_back(std::move(s));
                                cur.skip_ws_and_comments();
                            }
                            cur.consume('}');
                        } else if (dk == "host-module" || dk == "reexport") {
                            // #359: the two build-time-provision knobs. They
                            // exist here for the reason the `defines` comment
                            // below states — the xpkg segment and mcpp.toml are
                            // two spellings of ONE schema, so a key accepted in
                            // one must not be an unknown-key error in the other.
                            bool v = cur.read_bareword() == "true";
                            if (dk == "host-module") { dhostModule = v; dhostModuleDeclared = true; }
                            else                     dreexport   = v;
                        } else {
                            // Record rather than swallow — a descriptor author
                            // writing an unsupported dep key deserves to be
                            // told, not to get a half-configured dependency.
                            m.xpkgUnknownKeys.push_back(
                                std::format("deps.{}.{}", dname, dk));
                            if (cur.peek() == '{') cur.skip_table();
                            else (void)cur.read_bareword();
                        }
                        cur.skip_ws_and_comments();
                    }
                    cur.consume('}');
                } else {
                    dver = cur.read_string();
                }
                if (!dname.empty()) {
                    DependencySpec spec;
                    spec.version    = dver;
                    spec.tools      = std::move(dtools);
                    spec.hostModule = dhostModule;
                    spec.hostModuleDeclared = dhostModuleDeclared;
                    spec.reexport   = dreexport;
                    auto selector = parse_xpkg_dependency_selector(
                        dname, m.sourcePath);
                    if (!selector)
                        return std::unexpected(selector.error());
                    spec.namespace_ = selector->candidates.front().namespace_;
                    spec.shortName = selector->candidates.front().shortName;
                    spec.candidates = std::move(selector->candidates);
                    spec.legacyCandidateSearch =
                        dname.find('.') != std::string::npos
                        && !dname.starts_with(std::string(
                            mcpp::pm::kDefaultNamespace) + ".");
                    m.dependencies[selector->stableMapKey] = std::move(spec);
                }
                cur.skip_ws_and_comments();
            }
            cur.consume('}');
        }
        else if (key == "cflags" || key == "cxxflags" || key == "ldflags"
                 || key == "defines") {
            // `{ "-Dfoo", "-Wall", ... }` — appended to the per-rule baseline
            // by ninja_backend. cflags goes to the C rule (.c files), cxxflags
            // to C++ rule (.cpp/.cc/.cxx/.cppm), ldflags to link commands.
            //
            // #296: `defines` carries BARE macro names (`{ "USE_FOO", "N=1" }`,
            // no `-D`) and desugars onto BOTH compile channels at prepare time,
            // which is what lets it reach the P1689 scan. Same key, same
            // meaning as `[build].defines` in an mcpp.toml — the two manifest
            // surfaces are two spellings of one schema, so a key that exists in
            // one must not be a did-you-mean error in the other.
            if (!cur.consume('{')) {
                return std::unexpected(ManifestError{
                    std::format("expected '{{' after `{} =`", key),
                    m.sourcePath, 0, 0});
            }
            cur.skip_ws_and_comments();
            auto& target = (key == "cflags")   ? m.buildConfig.cflags
                         : (key == "cxxflags") ? m.buildConfig.cxxflags
                         : (key == "defines")  ? m.buildConfig.defines
                         :                       m.buildConfig.ldflags;
            while (!cur.eof() && cur.peek() != '}') {
                auto s = cur.read_string();
                if (key == "cxxflags" && starts_with_std_flag(s)) {
                    return std::unexpected(ManifestError{
                        std::format("cxxflags contains '{}'; use language/package standard to configure the C++ language standard",
                                    s),
                        m.sourcePath, 0, 0});
                }
                if (!s.empty()) target.push_back(std::move(s));
                cur.skip_ws_and_comments();
            }
            cur.consume('}');
        }
        else if (key == "c_standard") {
            auto v = cur.read_string();
            if (!v.empty()) m.buildConfig.cStandard = v;
        }
        else if (key == "runtime") {
            auto runtimeBody = cur.read_table_body();
            LuaCursor rc { runtimeBody };
            rc.skip_ws_and_comments();
            while (!rc.eof()) {
                auto sub = rc.read_key();
                if (sub.empty()) {
                    rc.skip_ws_and_comments();
                    if (rc.eof()) break;
                    ++rc.pos;
                    continue;
                }
                rc.skip_ws_and_comments();
                if (!rc.consume('=')) {
                    return std::unexpected(ManifestError{
                        std::format("malformed runtime segment near key '{}'", sub),
                        m.sourcePath, 0, 0});
                }
                rc.skip_ws_and_comments();
                auto read_string_list = [&](std::vector<std::string>& out)
                    -> std::expected<void, ManifestError>
                {
                    if (!rc.consume('{')) {
                        return std::unexpected(ManifestError{
                            std::format("expected '{{' after `runtime.{} =`", sub),
                            m.sourcePath, 0, 0});
                    }
                    rc.skip_ws_and_comments();
                    while (!rc.eof() && rc.peek() != '}') {
                        auto s = rc.read_string();
                        if (!s.empty()) out.push_back(std::move(s));
                        rc.skip_ws_and_comments();
                    }
                    rc.consume('}');
                    return {};
                };
                auto read_requirement_list = [&]()
                    -> std::expected<void, ManifestError>
                {
                    if (!rc.consume('{')) {
                        return std::unexpected(ManifestError{
                            "expected '{' after `runtime.requirements =`",
                            m.sourcePath, 0, 0});
                    }
                    rc.skip_ws_and_comments();
                    std::size_t index = 0;
                    while (!rc.eof() && rc.peek() != '}') {
                        ++index;
                        if (rc.peek() != '{') {
                            return std::unexpected(ManifestError{
                                std::format("runtime.requirements[{}] must be a table",
                                            index),
                                m.sourcePath, 0, 0});
                        }
                        auto entryBody = rc.read_table_body();
                        LuaCursor entry{entryBody};
                        RuntimeRequirement requirement;
                        entry.skip_ws_and_comments();
                        while (!entry.eof()) {
                            auto field = entry.read_key();
                            if (field.empty()) {
                                entry.skip_ws_and_comments();
                                if (!entry.eof()) ++entry.pos;
                                continue;
                            }
                            if (!entry.consume('=')) {
                                return std::unexpected(ManifestError{
                                    std::format("runtime.requirements[{}].{} is malformed",
                                                index, field),
                                    m.sourcePath, 0, 0});
                            }
                            if (field == "kind") requirement.kind = entry.read_string();
                            else if (field == "value") requirement.value = entry.read_string();
                            else if (field == "phase") requirement.phase = entry.read_string();
                            // Declared, not inferred — see RuntimeRequirement.
                            else if (field == "discovery") requirement.discovery = entry.read_string();
                            else if (field == "required") {
                                auto raw = entry.read_bareword();
                                if (raw != "true" && raw != "false") {
                                    return std::unexpected(ManifestError{
                                        std::format(
                                            "runtime.requirements[{}].required must be boolean",
                                            index),
                                        m.sourcePath, 0, 0});
                                }
                                requirement.required = raw == "true";
                            } else {
                                return std::unexpected(ManifestError{
                                    std::format(
                                        "runtime.requirements[{}] has unsupported key '{}'",
                                        index, field),
                                    m.sourcePath, 0, 0});
                            }
                            entry.skip_ws_and_comments();
                        }
                        if (requirement.kind.empty() || requirement.value.empty()
                            || (requirement.phase != "link"
                                && requirement.phase != "run")) {
                            return std::unexpected(ManifestError{
                                std::format(
                                    "runtime.requirements[{}] requires kind/value and phase link|run",
                                    index),
                                m.sourcePath, 0, 0});
                        }
                        m.runtimeConfig.requirements.push_back(std::move(requirement));
                        rc.skip_ws_and_comments();
                    }
                    rc.consume('}');
                    return {};
                };
                auto read_artifact_list = [&]()
                    -> std::expected<void, ManifestError>
                {
                    if (!rc.consume('{')) {
                        return std::unexpected(ManifestError{
                            "expected '{' after `runtime.artifacts =`",
                            m.sourcePath, 0, 0});
                    }
                    rc.skip_ws_and_comments();
                    std::size_t index = 0;
                    while (!rc.eof() && rc.peek() != '}') {
                        ++index;
                        if (rc.peek() != '{') {
                            return std::unexpected(ManifestError{
                                std::format("runtime.artifacts[{}] must be a table",
                                            index),
                                m.sourcePath, 0, 0});
                        }
                        auto entryBody = rc.read_table_body();
                        LuaCursor entry{entryBody};
                        RuntimeArtifact artifact;
                        std::string path;
                        entry.skip_ws_and_comments();
                        while (!entry.eof()) {
                            auto field = entry.read_key();
                            if (field.empty()) {
                                entry.skip_ws_and_comments();
                                if (!entry.eof()) ++entry.pos;
                                continue;
                            }
                            if (!entry.consume('=')) {
                                return std::unexpected(ManifestError{
                                    std::format("runtime.artifacts[{}].{} is malformed",
                                                index, field),
                                    m.sourcePath, 0, 0});
                            }
                            std::string value = entry.read_string();
                            if      (field == "role") artifact.role = std::move(value);
                            else if (field == "path") path = std::move(value);
                            else if (field == "provenance") artifact.provenance = std::move(value);
                            else if (field == "abi") artifact.abi = std::move(value);
                            else if (field == "accel") artifact.accel = std::move(value);
                            else if (field == "digest") artifact.digest = std::move(value);
                            else if (field == "host_fingerprint")
                                artifact.hostFingerprint = std::move(value);
                            else {
                                return std::unexpected(ManifestError{
                                    std::format(
                                        "runtime.artifacts[{}] has unsupported key '{}'",
                                        index, field),
                                    m.sourcePath, 0, 0});
                            }
                            entry.skip_ws_and_comments();
                        }
                        if (artifact.role.empty() || path.empty()
                            || artifact.provenance.empty()) {
                            return std::unexpected(ManifestError{
                                std::format(
                                    "runtime.artifacts[{}] requires role, path, and provenance",
                                    index),
                                m.sourcePath, 0, 0});
                        }
                        artifact.path = std::move(path);
                        m.runtimeConfig.artifacts.push_back(std::move(artifact));
                        rc.skip_ws_and_comments();
                    }
                    rc.consume('}');
                    return {};
                };
                if (sub == "library_dirs") {
                    std::vector<std::string> dirs;
                    if (auto r = read_string_list(dirs); !r) return std::unexpected(r.error());
                    for (auto& d : dirs) m.runtimeConfig.libraryDirs.emplace_back(std::move(d));
                } else if (sub == "dlopen_libs") {
                    if (auto r = read_string_list(m.runtimeConfig.dlopenLibs); !r)
                        return std::unexpected(r.error());
                } else if (sub == "capabilities") {
                    if (auto r = read_string_list(m.runtimeConfig.capabilities); !r)
                        return std::unexpected(r.error());
                } else if (sub == "provides") {
                    if (auto r = read_string_list(m.runtimeConfig.provides); !r)
                        return std::unexpected(r.error());
                } else if (sub == "requirements") {
                    if (auto r = read_requirement_list(); !r)
                        return std::unexpected(r.error());
                } else if (sub == "artifacts") {
                    if (auto r = read_artifact_list(); !r)
                        return std::unexpected(r.error());
                } else if (sub == "libraries") {
                    if (auto r = read_string_list(
                            m.runtimeConfig.linkIntent.libraries); !r)
                        return std::unexpected(r.error());
                } else if (sub == "link_library_dirs"
                        || sub == "transitive_needed_dirs"
                        || sub == "runtime_search_dirs"
                        || sub == "deploy_files") {
                    std::vector<std::string> paths;
                    if (auto r = read_string_list(paths); !r)
                        return std::unexpected(r.error());
                    auto* destination = sub == "link_library_dirs"
                        ? &m.runtimeConfig.linkIntent.linkLibraryDirs
                        : sub == "transitive_needed_dirs"
                            ? &m.runtimeConfig.linkIntent.transitiveNeededDirs
                            : sub == "runtime_search_dirs"
                                ? &m.runtimeConfig.linkIntent.runtimeSearchDirs
                                : &m.runtimeConfig.linkIntent.deployFiles;
                    for (auto& path : paths) destination->emplace_back(std::move(path));
                } else if (sub == "deploy") {
                    // `{ { from = "...", to = "..." }, ... }` (#615). A key of its
                    // own rather than a table form of `deploy_files`: an older
                    // mcpp reading `deploy_files` meets `{`, `read_string` returns
                    // without advancing, and that loop never ends; the same mcpp
                    // skips a `runtime` sub-key it does not know. See
                    // manifest::DeployEntry.
                    if (!rc.consume('{')) {
                        return std::unexpected(ManifestError{
                            "expected '{' after `runtime.deploy =`",
                            m.sourcePath, 0, 0});
                    }
                    rc.skip_ws_and_comments();
                    std::size_t index = 0;
                    while (!rc.eof() && rc.peek() != '}') {
                        ++index;
                        // A string is `{ from = <string> }` (design 2026-11-16 §4.1).
                        if (rc.at_string_start()) {
                            std::string from = rc.read_string();
                            if (auto p = deploy_path_problem("from", from, false); !p.empty())
                                return std::unexpected(ManifestError{
                                    std::format("runtime.deploy[{}]: {}", index, p),
                                    m.sourcePath, 0, 0});
                            m.runtimeConfig.linkIntent.deploy.push_back({from, ".", {}});
                            rc.skip_ws_and_comments();
                            continue;
                        }
                        if (rc.peek() != '{') {
                            return std::unexpected(ManifestError{
                                std::format("runtime.deploy[{}] must be a path or a table "
                                            "with `from`", index),
                                m.sourcePath, 0, 0});
                        }
                        auto entryBody = rc.read_table_body();
                        LuaCursor entry{entryBody};
                        std::string from, to = ".", name;
                        bool named = false;
                        entry.skip_ws_and_comments();
                        while (!entry.eof()) {
                            auto field = entry.read_key();
                            if (field.empty()) {
                                entry.skip_ws_and_comments();
                                if (!entry.eof()) ++entry.pos;
                                continue;
                            }
                            if (!entry.consume('=')) {
                                return std::unexpected(ManifestError{
                                    std::format("runtime.deploy[{}].{} is malformed",
                                                index, field),
                                    m.sourcePath, 0, 0});
                            }
                            if (field == "from") from = entry.read_string();
                            else if (field == "to") to = entry.read_string();
                            else if (field == "name") { name = entry.read_string(); named = true; }
                            else {
                                return std::unexpected(ManifestError{
                                    std::format("runtime.deploy[{}] has unsupported key "
                                                "'{}'; the keys are `from`, `to` and `name`",
                                                index, field),
                                    m.sourcePath, 0, 0});
                            }
                            entry.skip_ws_and_comments();
                        }
                        if (auto p = deploy_path_problem("from", from, false); !p.empty())
                            return std::unexpected(ManifestError{
                                std::format("runtime.deploy[{}]: {}", index, p),
                                m.sourcePath, 0, 0});
                        if (auto p = deploy_path_problem("to", to, true); !p.empty())
                            return std::unexpected(ManifestError{
                                std::format("runtime.deploy[{}]: {}", index, p),
                                m.sourcePath, 0, 0});
                        if (named)
                            if (auto p = deploy_name_problem(name); !p.empty())
                                return std::unexpected(ManifestError{
                                    std::format("runtime.deploy[{}]: {}", index, p),
                                    m.sourcePath, 0, 0});
                        m.runtimeConfig.linkIntent.deploy.push_back({from, to, name});
                        rc.skip_ws_and_comments();
                    }
                    rc.consume('}');
                } else if (sub == "frameworks") {
                    if (auto r = read_string_list(
                            m.runtimeConfig.linkIntent.frameworks); !r)
                        return std::unexpected(r.error());
                } else {
                    rc.skip_ws_and_comments();
                    if      (rc.at_string_start()) (void)rc.read_string();
                    else if (rc.peek() == '{') rc.skip_table();
                    else                        (void)rc.read_bareword();
                }
                rc.skip_ws_and_comments();
            }
        }
        else if (key == "scan_overrides") {
            // `{ ["glob"] = { provides = { "m" }, imports = { "std" } }, ... }`
            // Author-asserted scan results (manifest:types ScanOverride):
            // matched files bypass the M1 text scan; verified against the
            // compiler's P1689 output at build time.
            if (!cur.consume('{')) {
                return std::unexpected(ManifestError{
                    "expected '{' after `scan_overrides =`", m.sourcePath, 0, 0});
            }
            cur.skip_ws_and_comments();
            while (!cur.eof() && cur.peek() != '}') {
                auto glob = cur.read_key();
                if (glob.empty()) break;
                cur.skip_ws_and_comments();
                if (!cur.consume('=') || !cur.consume('{')) {
                    return std::unexpected(ManifestError{
                        std::format("malformed scan_overrides entry '{}'", glob),
                        m.sourcePath, 0, 0});
                }
                ScanOverride ov;
                cur.skip_ws_and_comments();
                while (!cur.eof() && cur.peek() != '}') {
                    auto sub = cur.read_key();
                    cur.skip_ws_and_comments();
                    if (sub.empty() || !cur.consume('=')) break;
                    cur.skip_ws_and_comments();
                    std::vector<std::string>* arr =
                        sub == "provides" ? &ov.provides
                      : sub == "imports"  ? &ov.imports
                      : nullptr;
                    if (arr && cur.peek() == '{') {
                        cur.consume('{');
                        cur.skip_ws_and_comments();
                        while (!cur.eof() && cur.peek() != '}') {
                            auto s = cur.read_string();
                            if (!s.empty()) arr->push_back(std::move(s));
                            cur.skip_ws_and_comments();
                        }
                        cur.consume('}');
                    } else {
                        return std::unexpected(ManifestError{
                            std::format("scan_overrides '{}': unknown subfield '{}' "
                                        "(expected provides / imports)", glob, sub),
                            m.sourcePath, 0, 0});
                    }
                    cur.skip_ws_and_comments();
                }
                cur.consume('}');
                if (ov.provides.empty() && ov.imports.empty()) {
                    return std::unexpected(ManifestError{
                        std::format("scan_overrides '{}' declares neither provides "
                                    "nor imports", glob),
                        m.sourcePath, 0, 0});
                }
                m.modules.scanOverrides.emplace(std::move(glob), std::move(ov));
                cur.skip_ws_and_comments();
            }
            cur.consume('}');
        }
        else if (std::ranges::find(kDescriptorPlatformKeys, key) != std::end(kDescriptorPlatformKeys)) {
            // Per-platform sub-table. The CURRENT platform's body was already
            // appended to the segment before this loop (see above), so every
            // spelling here is a known key: skip the table itself.
            if (cur.peek() == '{') cur.skip_table();
        }
        else if (key == "xlings") {
            if (auto r = read_descriptor_xlings(lua_value_as_toml(cur), m.xlings); !r)
                return std::unexpected(ManifestError{r.error(), m.sourcePath, 0, 0});
        }
        else if (key == "feature-xlings") {
            featureTools.push_back(lua_value_as_toml(cur));
            if (!featureTools.back().is_table())
                return std::unexpected(ManifestError{"`feature-xlings` must be a table of features", m.sourcePath, 0, 0});
        }
        else if (key == "requires_abi") {
            // `requires_abi = { threads = true }` -- see
            // Manifest::requiresAbiThreads. An older mcpp skips an unknown
            // top-level key and records it.
            if (cur.peek() != '{')
                return std::unexpected(ManifestError{
                    "expected '{' after `requires_abi =`", m.sourcePath, 0, 0});
            auto abiBody = cur.read_table_body();
            LuaCursor ab{abiBody};
            ab.skip_ws_and_comments();
            while (!ab.eof()) {
                auto ak = ab.read_key();
                if (ak.empty()) {
                    ab.skip_ws_and_comments();
                    if (!ab.eof()) ++ab.pos;
                    continue;
                }
                if (!ab.consume('=')) break;
                ab.skip_ws_and_comments();
                auto av = ab.read_bareword();
                if (ak != "threads" || (av != "true" && av != "false"))
                    return std::unexpected(ManifestError{
                        std::format("requires_abi.{}: the members are `threads`, "
                                    "a boolean", ak),
                        m.sourcePath, 0, 0});
                m.requiresAbiThreads = (av == "true");
                ab.skip_ws_and_comments();
            }
        }
        else if (key == "metadata") {
            // `[package.metadata]`. The platform's block is read after the keys of
            // every target, so what it states of a name stands in its place.
            if (!cur.consume('{'))
                return std::unexpected(ManifestError{"`metadata` must be a table of tables", m.sourcePath, 0, 0});
            while (!cur.consume('}') && !cur.eof()) {
                const auto name = cur.read_key();
                if (name.empty() || !cur.consume('='))
                    return std::unexpected(ManifestError{"`metadata` must be a table of tables, each named "
                                                         "by its reader", m.sourcePath, 0, 0});
                m.packageMetadata.insert_or_assign(name, lua_value_as_json(cur));
            }
        }
        else if (key == "schema") {
            // Descriptor schema tag (e.g. "0.1") — accepted, currently
            // informational only.
            (void)cur.read_string();
        }
        else {
            // Unknown key — skip the value (string / bareword / table), but
            // record the key so `mcpp xpkg parse` can warn (schema evolution
            // must be loud, not silently ignored).
            m.xpkgUnknownKeys.push_back(key);
            cur.skip_ws_and_comments();
            if      (cur.at_string_start()) (void)cur.read_string();
            else if (cur.peek() == '{') cur.skip_table();
            else                        (void)cur.read_bareword();
        }
    }

    // Validate minimum
    if (m.modules.sources.empty()) {
        // A TABLE THAT NAMES A MANIFEST IS NEITHER FORM (SPEC-001 §3.5;
        // mcpp#960). `mcpp publish` wrote one until 2026.11.19.1: a summary
        // and `manifest = "mcpp.toml"`. What is missing is not `sources` ---
        // the payload has a manifest --- so the refusal names the form such a
        // payload takes.
        if (std::ranges::find(m.xpkgUnknownKeys, std::string("manifest")) != m.xpkgUnknownKeys.end())
            return std::unexpected(ManifestError{
                "the `mcpp` table names a manifest (`manifest = ...`) and states no `sources`: a table is "
                "the inline form, which is the manifest itself. A payload that carries its manifest is "
                "named by the pointer form, `mcpp = \"*/mcpp.toml\"` (`mcpp publish` writes it from "
                "2026.11.19.1; regenerate the descriptor, or replace the table with that line)",
                m.sourcePath, 0, 0});
        return std::unexpected(ManifestError{
            "synthesised manifest missing sources (mcpp segment must declare `sources = { ... }`)",
            m.sourcePath, 0, 0});
    }
    if (m.targets.empty()) {
        // Default to a library target with the same name as the package.
        Target t;
        t.name = m.package.name;
        // For dotted names like mcpplibs.cmdline, take the last segment.
        auto dot = t.name.find_last_of('.');
        if (dot != std::string::npos) t.name = t.name.substr(dot + 1);
        t.kind = Target::Library;
        m.targets.push_back(std::move(t));
    }

    auto stdCfg = normalize_cpp_standard(m.package.standard);
    if (!stdCfg) {
        return std::unexpected(ManifestError{stdCfg.error(), m.sourcePath, 0, 0});
    }
    m.cppStandard = *stdCfg;
    m.package.standard = m.cppStandard.canonical;
    m.language.standard = m.cppStandard.canonical;
    if (!stated.empty())
        if (auto own = state_standard(m, stated); !own)
            return std::unexpected(ManifestError{own.error(), m.sourcePath, 0, 0});

    for (auto const& tools : featureTools)
        if (auto r = read_feature_xlings(tools.as_table(), m); !r)
            return std::unexpected(ManifestError{r.error(), m.sourcePath, 0, 0});

    // `c-environment = "platform"` is INFERRED for a `mcpp:kernel-abi=<impl>`
    // provider — see the identical block, and its full reasoning, in
    // `toml.cppm`'s `[package] c-environment` handling. Repeated here rather
    // than only there because this is a SEPARATE parser (an xpkg descriptor
    // never touches toml.cppm), and this function does not parse an explicit
    // `c-environment` key at all yet (`docs/22`, known gap) — so `m
    // .cEnvironment` is always empty on entry here, and the inference is
    // unconditional rather than "if empty". An already-released
    // implementation (openkal-windows, -macos, -linux, …), installed from
    // the index as an xpkg descriptor, is exactly the case this exists to
    // cover without a new release.
    if (std::ranges::any_of(m.provides, [](auto const& e) {
            auto cap = mcpp::targetside::parse_capability(e);
            return cap && *cap
                && (*cap)->layer == mcpp::targetside::CapLayer::KernelAbi;
        }))
        m.cEnvironment = "platform";

    return m;
}

} // namespace mcpp::manifest
