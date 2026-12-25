// mcpp.manifest:toml — load and validate mcpp.toml.

export module mcpp.manifest.toml;

import mcpp.manifest.types;
import mcpp.manifest.key_registry;
import mcpp.manifest.dependency_tables;
import mcpp.manifest.cfg_selector;
import mcpp.manifest.platform;
import mcpp.manifest.platform_toml;
import mcpp.manifest.platform_providers;
import mcpp.manifest.distribution;
import mcpp.targetside;
import std;
import mcpp.invocation;
import mcpp.source_kind;
import mcpp.surface;
import mcpp.libs.toml;
import mcpp.libs.json_fields;   // append_json_string: a TOML string as JSON
import mcpp.toolchain.triple;
import mcpp.pm.dep_spec;
import mcpp.version_req;
import mcpp.pm.dependency_selector;
import mcpp.pm.index_spec;
import mcpplibs.os.platform;
import mcpp.toolchain.platform;
import mcpp.xpkg_version;    // the release grammar of `mcpp = ">=V"`
import mcpp.version;         // MCPP_VERSION -- a refused key may be a newer one

// ANONYMOUS NAMESPACE, AND THIS COST TWO WINDOWS JOBS TO LEARN.
//
// The first version of this helper sat at namespace scope in the module
// purview, which makes its declaration part of what this module's interface
// records. Under clang
// with the MSVC standard library that was enough to break every downstream
// translation unit that constructs one:
//
//     MSVC\include\optional:307: error: no matching constructor for
//     initialization of '_SMF_control<_Optional_construct_base<basic_string…
//
// The errors named test files that this change never touched, which is the
// signature of the hazard: a std type in a newly-exported interface poisons the
// importers' module files rather than failing where it was written. The Linux
// jobs stayed green throughout.
//
// Nothing outside this file calls it, so nothing outside this file should be
// able to see it.
namespace {

// `mcpp = ">=V"` (#734, E9): the oldest mcpp release a package supports.
// Returns the version after `>=`. Only the floor form is accepted: a bare
// version means "exactly this one" everywhere else in mcpp, and a range with an
// upper bound would state that a newer engine cannot build the package, which
// the engine's compatibility promise makes false.
std::expected<std::string, std::string> parse_mcpp_floor(std::string_view text) {
    auto trim = [](std::string_view s) {
        while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
        while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
        return s;
    };
    auto t = trim(text);
    if (!t.starts_with(">=")) {
        if (mcpp::xpkg_version::parse(t))
            return std::unexpected(std::format(
                "'{}' names one release exactly; a floor is written \">={}\"", t, t));
        return std::unexpected(std::format(
            "'{}' is not a floor; write \">=<release>\", for example \">=2026.9.29.1\"", t));
    }
    auto ver = trim(t.substr(2));
    if (ver.empty() || !mcpp::xpkg_version::parse(ver))
        return std::unexpected(std::format(
            "'{}' is not an mcpp release; write \">=<release>\", for example \">=2026.9.29.1\"", ver));
    return std::string(ver);
}

// A dependency's version requirement, checked with the parser that will later
// be asked to match it.
//
// THE PARSER EXISTED AND THIS PATH DID NOT USE IT.
//
// `version_req::parse_req` is what decides which published version satisfies a
// requirement. The dependency reader handed its string straight to the
// installer instead, so a requirement the matcher could never satisfy reached
// the network — and came back as
//
//     E_NOT_FOUND: package 'compat.std-freestanding-alloc-libc@0.1.x' not
//     found in the synced index
//
// which names the PACKAGE. The package exists; the requirement is what does
// not parse. Measured 2026-08-20, from a form that this repository's own
// documentation recommended (`docs/05` §2.8.2 said `compat.openblas = "0.3.x"`).
//
// AND THE WARNING MUST NOT PREDICT A FAILURE IT CANNOT SEE. A string that is
// not a range is used as an EXACT index key, so whether the fetch fails
// depends on whether the index carries that key -- which this parser cannot
// know. `0.3.x` fails because no such key exists; `b10069`, the version scheme
// of a published package in this ecosystem (mcpp#363), succeeds because the
// key is there verbatim. The first wording asserted failure for both, so every
// build of that package printed a warning predicting a failure that did not
// happen, which teaches a reader to ignore the channel.
//
// Checking here converts a network round-trip and a misleading answer into a
// message that names the actual problem, at the point where the text was
// written.
//
// A WARNING AND NOT AN ERROR, AND THE FIRST VERSION GOT THIS WRONG.
//
// Rejecting the manifest breaks every consumer of a PUBLISHED package that
// carries such a string — including one where the offending entry belongs to a
// feature nobody activates. Measured: with the check as an error, a project
// pinned to `std-freestanding` 0.3.0 stopped loading entirely, although the
// half of that package it used was unaffected.
//
// This is the mirror of the rule the index already follows. Published data must
// not invalidate a running program; equally, a new program must not invalidate
// published data. A manifest check has no standing to do so over an entry that
// may never be reached.
// RETURNS A PLAIN STRING, EMPTY MEANING "NO PROBLEM", AND NOT AN
// `std::optional<std::string>`. The optional was the obvious spelling and cost
// two rounds of Windows CI: see the note on `TargetEntry::sysroot` for what
// that specialisation does to importers under clang with the MSVC standard
// library. Nothing here needs to distinguish an absent problem from an empty
// one, so nothing is lost.
std::string version_req_problem(std::string_view spec) {
    if (spec.empty()) return {};                    // path/git/workspace deps
    if (auto r = mcpp::version_req::parse_req(spec); !r) return r.error();
    return {};
}


// A TOML table as JSON text, for `[package.metadata]` (#647 E1). The TOML
// reader here produces strings, integers, booleans, arrays and tables, and each
// has one JSON spelling; nothing is interpreted.
void append_json_string(std::string& out, std::string_view s) {
    out += '"';
    out += mcpp::libs::json_fields::escaped(s);
    out += '"';
}

void append_json_value(std::string& out, const mcpp::libs::toml::Value& v) {
    using Kind = mcpp::libs::toml::Value::Kind;
    switch (v.kind()) {
        case Kind::String: append_json_string(out, v.as_string()); break;
        case Kind::Int:    out += std::to_string(v.as_int()); break;
        case Kind::Bool:   out += v.as_bool() ? "true" : "false"; break;
        case Kind::Array: {
            out += '[';
            bool first = true;
            for (auto const& e : v.as_array()) {
                if (!first) out += ',';
                first = false;
                append_json_value(out, e);
            }
            out += ']';
            break;
        }
        case Kind::Table: {
            out += '{';
            bool first = true;
            for (auto const& [k, e] : v.as_table()) {
                if (!first) out += ',';
                first = false;
                append_json_string(out, k);
                out += ':';
                append_json_value(out, e);
            }
            out += '}';
            break;
        }
        case Kind::Null: out += "null"; break;
    }
}

std::string toml_table_to_json(const mcpp::libs::toml::Table& table) {
    std::string out;
    append_json_value(out, mcpp::libs::toml::Value(table));
    return out;
}

}  // namespace


export namespace mcpp::manifest {

// WHAT A MEMBER MANIFEST IS ALLOWED TO LEAVE OUT.
//
// `package.name` and `package.version` are required, and the parser cannot see
// that a manifest is a workspace MEMBER: a member has no `[workspace]` table of
// its own, so the file that would relax the rule is the one above it. Passing
// the fact in keeps the required-field check where it is while letting
// `[workspace.package]` actually be inheritable — a key that nothing could
// consume would be a recorded field with no reader, which is the defect these
// tables exist to remove rather than one to add.
//
// The requirement does not disappear. `inherit_workspace_config`'s caller
// raises it after inheritance, where "still missing" is knowable and the
// message can name both files.
struct LoadContext {
    bool insideWorkspace = false;
    // The text is the body of a workspace root's `[workspace.toolchain]`,
    // `[workspace.target.*]`, ... (the workspace layer): it has no
    // `[package]`, and it states nothing about one.
    bool workspaceLayer = false;
};

// ─── `[xlings]`: mcpp's surface for xlings' local project mechanism ─────────
//
// `[xlings]` is not a schema of mcpp's own. It is what a project writes into
// xlings' project `.xlings.json`, and every rule below is that file's rule.
//
// A value is a string or an object keyed by platform, and xlings resolves the
// object against the host it runs on: the host's key wins, `default` is the
// fallback, and no match with no default means the entry is absent there
// (`resolve_platform_workspace_value_`, xlings `src/core/xvm/db.cppm`). The
// keys are xlings' own OS names — `linux`, `macosx`, `windows` — plus
// `default`; `macos` is accepted as an alias because mcpp spells it that way
// elsewhere. An unknown key is an error rather than a dropped entry: a
// mis-typed platform that silently declared nothing is the shape #531 was
// filed for.
//
// Resolved for THIS host at load, so every downstream reader stays on a flat
// list. The unresolved declaration is kept beside it in
// `XlingsConfig::workspaceByPlatform`, because the descriptor emitter needs
// every platform at once and cannot re-derive what was already collapsed.
//
// `macos` AND `macosx` ARE ONE PLATFORM, AND THE RULE IS NOT WRITTEN HERE.
// mcpp's triple vocabulary says `macos`; a descriptor and xlings' project file
// say `macosx`. `mcpp::toolchain::platform::xpkg_platform_key_for` is the one place that
// knows, and `xpkg_platform` is the host in the same vocabulary — an earlier
// draft of this section hand-rolled both, which is the second copy of a rule
// this file exists to avoid.
inline std::string_view host_platform_key() {
    return mcpp::toolchain::platform::xpkg_platform();
}

// Split `<scope>:<rest>` on the FIRST colon. xlings writes a namespace this
// way on a version (`"mcpp": "xim:2026.8.30.2"` in a real subos file) and mcpp
// additionally accepts it on the key, so one splitter serves both halves.
inline std::pair<std::string, std::string> split_scope(std::string_view s) {
    auto pos = s.find(':');
    if (pos == std::string_view::npos) return {"", std::string(s)};
    return {std::string(s.substr(0, pos)), std::string(s.substr(pos + 1))};
}

// Every platform a value speaks for. A plain string yields the single key
// `"*"`, meaning "on every platform"; an object yields its own keys, canonical
// (`macos` folded to `macosx`), with `default` kept as itself.
inline std::expected<std::vector<std::pair<std::string, std::string>>, std::string>
platform_values(const mcpp::libs::toml::Value& v) {
    std::vector<std::pair<std::string, std::string>> out;
    if (v.is_string()) { out.emplace_back("*", v.as_string()); return out; }
    if (!v.is_table())
        return std::unexpected(std::string(
            "expected a string or a { <platform> = \"...\" } table"));
    for (auto& [k, val] : v.as_table()) {
        auto canon = k == "default"
            ? std::optional<std::string_view>("default")
            : mcpp::toolchain::platform::xpkg_platform_key_for(k);
        if (!canon)
            return std::unexpected(std::format(
                "unknown platform key '{}'; expected one of linux, macosx "
                "(or macos), windows, default", k));
        if (!val.is_string())
            return std::unexpected(std::format("platform key '{}' must be a string", k));
        out.emplace_back(std::string(*canon), val.as_string());
    }
    return out;
}

// The value that applies on `platform`, or nullopt when the entry is absent
// there. `"*"` outranks nothing: a plain string is the whole answer.
inline std::optional<std::string>
value_for_platform(const std::vector<std::pair<std::string, std::string>>& vals,
                   std::string_view platform) {
    // Folded on BOTH sides: a caller may name the host `macos` (mcpp's triple
    // spelling) while the stored key is already canonical.
    const std::string_view want =
        mcpp::toolchain::platform::xpkg_platform_key_for(platform).value_or(platform);
    auto pick = [&](std::string_view k) -> std::optional<std::string> {
        for (auto const& [key, v] : vals) if (key == k) return v;
        return std::nullopt;
    };
    if (auto v = pick("*"))    return v;
    if (auto v = pick(want))   return v;
    return pick("default");
}

// `[package] agent_skill_doc` (design 2026-12-06 §4.6.1): a path, or `{ path, lines }`. The path
// is relative to the package's root and stays inside it: absolute paths and `..` segments are
// refused here, and a link that leads out is refused where the file is read.
inline std::expected<std::pair<std::string, std::optional<std::size_t>>, std::string>
read_agent_skill_doc(const mcpp::libs::toml::Value& v) {
    std::string path;
    std::optional<std::size_t> lines;
    if (v.is_string()) {
        path = v.as_string();
    } else if (v.is_table()) {
        for (auto const& [k, item] : v.as_table()) {
            if (k == "path" && item.is_string()) path = item.as_string();
            else if (k == "lines" && item.is_int() && item.as_int() > 0) lines = static_cast<std::size_t>(item.as_int());
            else if (k == "path") return std::unexpected(std::string("`path` is a string"));
            else if (k == "lines") return std::unexpected(std::string("`lines` is a whole number above 0"));
            else return std::unexpected(std::format("unknown key '{}'; the table states `path` and `lines`", k));
        }
        if (path.empty()) return std::unexpected(std::string("the table names no `path`"));
    } else {
        return std::unexpected(std::string("a path, or a table of `path` and `lines`"));
    }
    if (auto problem = agent_skill_doc_problem(path); !problem.empty()) return std::unexpected(problem);
    return std::pair{path, lines};
}

// Retained so the pre-#544 spelling of a `deps` entry keeps parsing while the
// key is deprecated.
inline std::expected<std::optional<std::string>, std::string>
resolve_host_value(const mcpp::libs::toml::Value& v, std::string_view host) {
    auto vals = platform_values(v);
    if (!vals) return std::unexpected(vals.error());
    return value_for_platform(*vals, host);
}

// One `[xlings.workspace]` entry, normalised.
//
// `target` is the xvm target the shim looks up and the key the file carries;
// `ns` is the index namespace, which qualifies where a version comes from and
// may be written on either half; `version` is empty when the entry asks only
// for presence, which is what `""` means in an authored project file.
struct XlingsEntry {
    std::string ns, target, version;
    // `[<ns>:]<target>[@<version>]` — what `install_packages` is asked for.
    std::string address() const {
        std::string a = ns.empty() ? target : ns + ":" + target;
        if (!version.empty()) a += "@" + version;
        return a;
    }
    // `[<ns>:]<version>` — what the file's `workspace` object carries. A scope
    // qualifies a version, so with no version there is nothing to qualify.
    std::string pin() const {
        if (version.empty()) return {};
        return ns.empty() ? version : ns + ":" + version;
    }
    // The RECOMMENDED authored spelling, which is not the same thing as the
    // materialised one. A manifest names a package and then says which version
    // of it, so the namespace belongs to the package and rides the key:
    //
    //     "xim:qemu-riscv" = "9.2.4-1"
    //
    // The other position is accepted and is what the file itself carries,
    // because a `.xlings.json` key is an xvm target and the scope there
    // qualifies the version. Two vocabularies, one entry; mcpp suggests the
    // one an author writes.
    std::string authored_line() const {
        auto key = ns.empty() ? target : std::format("\"{}:{}\"", ns, target);
        return std::format("{} = \"{}\"", key, version);
    }
};

// The inverse: `[<ns>:]<target>[@<version>]` back into its parts. Used by the
// `deps` compatibility path, which receives an address and has to say what the
// equivalent `[xlings.workspace]` line is — and to compare it against one.
inline XlingsEntry parse_address(std::string_view address) {
    auto at = address.find('@');
    auto head = at == std::string_view::npos ? address : address.substr(0, at);
    auto version = at == std::string_view::npos ? std::string_view{}
                                                : address.substr(at + 1);
    auto [ns, target] = split_scope(head);
    return XlingsEntry{ ns, target, std::string(version) };
}

// The identity an `[xlings.overrides]` key names: `<ns>:<name>`, the namespace
// defaulted to `xim` -- the identity mcpp.provider.address_set gives a package,
// restated here because the manifest reader cannot import it.
inline std::string override_package_key(std::string_view key) {
    const auto e = parse_address(key);
    return (e.ns.empty() ? std::string("xim") : e.ns) + ":" + e.target;
}

// One `[xlings.overrides]` entry (mcpp#755). The value is a path, or a table
// naming exactly one of `program` and `root`, with an optional `version`.
//
// A VERSION IN THE KEY IS REFUSED. The key names the package whose source is
// being stated; a version there would read as "override only this version",
// which is not a statement the override can keep -- one version of a package
// is used per build, and the entry replaces where it comes from.
inline std::expected<std::pair<std::string, XlingsOverride>, std::string>
read_xlings_override(std::string_view key, const mcpp::libs::toml::Value& val) {
    const auto entry = parse_address(key);
    if (entry.target.empty()) return std::unexpected(std::string("names no package"));
    if (!entry.version.empty())
        return std::unexpected(std::format(
            "the key names a version ('{}'); an override states where the "
            "package comes from, so write the package alone and put the version "
            "the program has in `version`", entry.version));
    XlingsOverride o;
    o.key  = std::string(key);
    o.line = static_cast<int>(val.position.line);
    if (val.is_string()) {
        o.value = val.as_string();
    } else if (val.is_table()) {
        const auto& t = val.as_table();
        for (auto const& [k, v] : t) {
            if (k != "program" && k != "root" && k != "version")
                return std::unexpected(std::format(
                    "unknown key '{}'; an override is a path, or a table of "
                    "`program` or `root` and an optional `version`", k));
            if (!v.is_string())
                return std::unexpected(std::format("'{}' must be a string", k));
        }
        auto prog = t.find("program");
        auto root = t.find("root");
        if ((prog == t.end()) == (root == t.end()))
            return std::unexpected(std::string(
                "an override names exactly one of `program` (a file, or a "
                "program name looked up on PATH) and `root` (a directory laid "
                "out like the payload)"));
        o.kind  = prog != t.end() ? XlingsOverride::Kind::Program : XlingsOverride::Kind::Root;
        o.value = (prog != t.end() ? prog : root)->second.as_string();
        if (auto v = t.find("version"); v != t.end()) o.version = v->second.as_string();
    } else {
        return std::unexpected(std::string(
            "expected a path, or a table of `program` or `root` and `version`"));
    }
    if (o.value.empty()) return std::unexpected(std::string("the path is empty"));
    return std::pair{ override_package_key(key), std::move(o) };
}

// One `[toolchain]` table (mcpp#755): a toolchain named by path, or left to
// the root build program. Every key is optional except `path`, and `configure`
// excludes the rest -- a table that both names a toolchain and hands the
// choice to the build program states two answers to one question.
inline std::expected<LocalToolchain, std::string>
read_local_toolchain(const mcpp::libs::toml::Value& val) {
    LocalToolchain lt;
    lt.line = static_cast<int>(val.position.line);
    const auto& t = val.as_table();
    for (auto const& [k, v] : t) {
        if (k == "tools") {
            if (!v.is_table())
                return std::unexpected(std::string(
                    "`tools` must be a table of role = program, e.g. "
                    "`tools = { ld = \"/opt/lld/bin/ld.lld\" }`"));
            for (auto const& [role, prog] : v.as_table()) {
                if (!prog.is_string())
                    return std::unexpected(std::format("tools.{} must be a string", role));
                // `scan-deps` (design 2026-12-21 D5): the program that writes a unit's
                // P1689 record, given clang-scan-deps' command line.
                static constexpr std::string_view kRoles[] = {
                    "cc", "cxx", "ld", "ar", "ranlib", "nm", "objcopy", "strip", "as", "scan-deps",
                };
                if (std::ranges::find(kRoles, std::string_view(role)) == std::end(kRoles))
                    return std::unexpected(std::format(
                        "tools.{} is not a tool role; the roles are cc, cxx, ld, "
                        "ar, ranlib, nm, objcopy, strip, as and scan-deps", role));
                lt.tools.emplace_back(role, prog.as_string());
            }
            continue;
        }
        if (!v.is_string())
            return std::unexpected(std::format("'{}' must be a string", k));
        const auto& sv = v.as_string();
        if      (k == "path")     lt.path = sv;
        else if (k == "prefix")   lt.prefix = sv;
        else if (k == "sysroot")  lt.sysroot = sv;
        else if (k == "launcher") lt.launcher = sv;
        else if (k == "family") {
            if (sv != "gcc" && sv != "llvm")
                return std::unexpected(std::format(
                    "family = '{}': a toolchain named by path is \"gcc\" or \"llvm\"", sv));
            lt.family = sv;
        } else if (k == "configure") {
            if (sv != "build.mcpp")
                return std::unexpected(std::format(
                    "configure = '{}': the one value is \"build.mcpp\", which "
                    "hands the choice to the root build program's toolchain phase", sv));
            lt.configure = true;
        } else {
            return std::unexpected(std::format(
                "unknown key '{}'; a toolchain table has `path`, `prefix`, "
                "`sysroot`, `family`, `launcher` and `tools`, or `configure`", k));
        }
    }
    if (lt.configure && t.size() != 1)
        return std::unexpected(std::string(
            "`configure = \"build.mcpp\"` hands the choice to the build program, "
            "so the table names nothing else; the build program states the "
            "toolchain with the same keys"));
    if (!lt.configure && lt.path.empty())
        return std::unexpected(std::string(
            "a toolchain table names its root with `path`, or hands the choice "
            "to the build program with `configure = \"build.mcpp\"`"));
    return lt;
}

// The companions a toolchain may state: the binutils GCC assembles and links
// with. The kernel headers belong to the target's `kernel-abi` layer, not to
// the toolchain.
inline constexpr std::string_view kToolchainCompanions[] = { "binutils" };

// One `[toolchain]` entry naming a managed toolchain by table:
// `{ package = "gcc@16.2.0", companions = { binutils = "xim:binutils@2.47" } }`.
inline std::expected<std::pair<std::string, std::vector<Toolchain::Companion>>, std::string>
read_package_toolchain(const mcpp::libs::toml::Value& val) {
    std::pair<std::string, std::vector<Toolchain::Companion>> out;
    for (auto const& [k, v] : val.as_table()) {
        if (k == "package") {
            if (!v.is_string() || v.as_string().empty())
                return std::unexpected(std::string("`package` must be a managed spec such as \"gcc@16.2.0\""));
            out.first = v.as_string();
        } else if (k == "companions") {
            if (!v.is_table())
                return std::unexpected(std::string(
                    "`companions` must be a table, e.g. `companions = { binutils = \"xim:binutils@2.47\" }`"));
            for (auto const& [name, ref] : v.as_table()) {
                if (std::ranges::find(kToolchainCompanions, std::string_view(name)) == std::end(kToolchainCompanions))
                    return std::unexpected(std::format(
                        "companions.{} is not a companion of a toolchain; the companion is binutils "
                        "(kernel headers are the target's: [target.<triple>] layers = {{ kernel-abi = … }})", name));
                if (!ref.is_string() || ref.as_string().find('@') == std::string::npos)
                    return std::unexpected(std::format(
                        "companions.{} must be a package with its version, e.g. \"xim:{}@<version>\"", name, name));
                out.second.push_back({ name, ref.as_string() });
            }
        } else {
            return std::unexpected(std::format(
                "unknown key '{}'; a table naming a managed toolchain has `package` and `companions`", k));
        }
    }
    return out;
}

// An entry's value, split into the part that names a version and the tier that
// part belongs to.
//
// `{ version = "…", when = "…" }` IS THE SAME SHAPE A DEPENDENCY ALREADY
// HAS. mcpp writes `dep = "1.0"` or `dep = { version = "1.0", features = [] }`,
// and a tool entry now writes `"xim:probe-rs" = "0.24.0"` or
// `{ version = "0.24.0", when = "run" }`. One table, richer entries — rather
// than a second table per tier, which `[xlings.workspace]` was made the one
// table specifically to avoid.
//
// The two spellings cannot be confused. A platform table's keys are `linux`,
// `macosx`, `macos`, `windows` and `default`; the scoped table's are `version`
// and `when`, and neither set contains a member of the other. So the presence
// of either key decides, and the `version` it carries may itself be a platform
// table.
struct WhenSplit {
    const mcpp::libs::toml::Value* value = nullptr;   // string, or platform table
    ToolWhen                       when  = ToolWhen::Always;
    // `provision = "on-request"` (mcpp#755): installed when a build program
    // asks for it, not before the program runs. `"eager"` is the default.
    bool                           onRequest = false;
};

inline std::expected<ToolWhen, std::string> parse_when(std::string_view w) {
    if (w == "build")  return ToolWhen::Build;
    if (w == "run")    return ToolWhen::Run;
    if (w == "dev")    return ToolWhen::Dev;
    if (w == "always") return ToolWhen::Always;
    return std::unexpected(std::format(
        "when = '{}' is not a tier; expected 'build', 'run' or 'dev' "
        "(omit it for the default, which is every build)", w));
}

inline std::expected<WhenSplit, std::string>
split_when(const mcpp::libs::toml::Value& v) {
    if (!v.is_table()) return WhenSplit{ &v, ToolWhen::Always };
    const auto& t = v.as_table();
    auto itVer  = t.find("version");
    auto itWhen = t.find("when");
    auto itProv = t.find("provision");
    if (itVer == t.end() && itWhen == t.end() && itProv == t.end())
        return WhenSplit{ &v, ToolWhen::Always };   // a platform table
    // A SCOPED ENTRY MUST NAME ITS VERSION KEY EVEN TO LEAVE IT EMPTY.
    // `{ when = "run" }` alone reads as "present, unconstrained, run tier",
    // which is a meaningful thing to say — but so is a typo of `version`, and
    // the two would be indistinguishable. The key is required, `""` says
    // unconstrained, and a table carrying anything else is refused by name.
    for (auto const& [k, _] : t)
        if (k != "version" && k != "when" && k != "provision")
            return std::unexpected(std::format(
                "unknown key '{}' in a scoped entry; expected 'version', "
                "'when' and 'provision'", k));
    if (itVer == t.end())
        return std::unexpected(std::string(
            "a scoped entry needs 'version' (write version = \"\" for "
            "\"present, any version\")"));
    WhenSplit out{ &itVer->second, ToolWhen::Always };
    if (itWhen != t.end()) {
        if (!itWhen->second.is_string())
            return std::unexpected(std::string("'when' must be a string"));
        auto w = parse_when(itWhen->second.as_string());
        if (!w) return std::unexpected(w.error());
        out.when = *w;
    }
    if (itProv != t.end()) {
        if (!itProv->second.is_string())
            return std::unexpected(std::string("'provision' must be a string"));
        const auto& p = itProv->second.as_string();
        if (p == "on-request")  out.onRequest = true;
        else if (p != "eager")
            return std::unexpected(std::format(
                "provision = '{}' is not a provisioning mode; expected "
                "'on-request' (installed when a build program asks for it) or "
                "'eager' (the default: installed before build programs run)", p));
    }
    return out;
}

// Combine the two halves a namespace may be written on. Both may carry it;
// disagreeing is an error rather than a precedence rule, because a precedence
// rule would make one of the two spellings silently ineffective.
inline std::expected<XlingsEntry, std::string>
make_xlings_entry(std::string_view key, std::string_view value) {
    auto [keyNs, target] = split_scope(key);
    auto [valNs, version] = split_scope(value);
    if (target.empty())
        return std::unexpected(std::string("names no package"));
    if (!keyNs.empty() && !valNs.empty() && keyNs != valNs)
        return std::unexpected(std::format(
            "namespace '{}' on the key and '{}' on the version disagree; "
            "write it once", keyNs, valNs));
    return XlingsEntry{ keyNs.empty() ? valNs : keyNs, target, version };
}

std::expected<Manifest, ManifestError> parse_string(std::string_view content,
                                                    const std::filesystem::path& origin = "mcpp.toml",
                                                    LoadContext ctx = {});
// THE ENGINE FLOOR A MANIFEST STATES, read from its text rather than from the
// parsed document: a manifest that fails to parse still says which engine it was
// written for, and that is exactly the case where the answer matters. Only
// `mcpp` inside `[package]` counts. Empty when the file states none.
//
// Exported for the test that pins the shapes it reads.
std::string stated_mcpp_floor(std::string_view text);

std::expected<Manifest, ManifestError> load(const std::filesystem::path& path,
                                            LoadContext ctx = {});

// For `mcpp new` scaffolding.
std::string default_template(std::string_view packageName);

// Shared source-preserving editor used by both `mcpp add` and scaffold
// self-dependency injection. Identity is structured; the entry is written in
// the form the table already uses for its namespace (SPEC-004 §9):
//
//   a `[<table>.<ns>]` header exists      the short key in that section
//   otherwise                             the dotted key `<ns>.<name>` in `[<table>]`
//
// A header that reopens a table dotted keys defined (TOML 1.0 forbids it; an
// older `mcpp add` wrote it, mcpp#964) is rewritten by the edit of that table
// as the dotted keys it holds.
struct DependencyTextEdit {
    std::string              namespace_;
    std::string              shortName;
    std::string              version;
    std::vector<std::string> features;
    DependencyTableKind      table = DependencyTableKind::Normal;   // not Feature
};

std::expected<std::string, std::string>
upsert_dependency_text(std::string_view source,
                       const DependencyTextEdit& edit);

// The removal `mcpp remove` makes: the entry of the exact PackageId in the one
// table `table` names, in each spelling the reader takes for it (a bare key of
// the default namespace, the dotted key, its quoted form, the short key under
// `[<table>.<ns>]`, an older `[<table>.<name>]` block); a namespace header left
// with no entry goes with it. nullopt: the table holds no such entry.
std::expected<std::optional<std::string>, std::string>
remove_dependency_text(std::string_view source, std::string_view namespace_,
                       std::string_view shortName, DependencyTableKind table = DependencyTableKind::Normal);

// THE PROJECT ENVIRONMENT'S EDITOR (design 2026-12-06 §4.5.1): `mcpp add <index>:<name>` writes
// its `[xlings.workspace]` entry as `"<index>:<name>" = "<version>"`, or `{ version, when }` when a
// tier is stated; an entry of the same package, under either spelling of its key, is replaced.
// `when` is empty, `build`, `run` or `dev`.
std::expected<std::string, std::string>
upsert_workspace_text(std::string_view source, std::string_view index, std::string_view name,
                      std::string_view version, std::string_view when = {});
// `mcpp remove <index>:<name>`: its entry, and the header when no entry is left. nullopt: none.
std::expected<std::optional<std::string>, std::string>
remove_workspace_text(std::string_view source, std::string_view index, std::string_view name);

// The tables a header and a dotted key both define, as the deprecation
// `reopened-dotted-table` names them: `[dependencies.compat]`, with the
// dotted spelling that replaces it. Read from the text, so a manifest whose
// other keys fail still says it.
std::vector<std::string> reopened_dotted_tables(std::string_view text);

// Where the `key = value` line that begins at `lineStart` ends: the newline
// after its value, or the end of `text`. An inline table or an array may
// continue over the following lines (TOML 1.1 inline tables, any array), so
// an editor that replaced or erased the first line alone would leave the rest
// of the value behind. Brackets are counted outside strings and comments; the
// value ends at the first newline where none is open.
std::size_t assignment_end(std::string_view text, std::size_t lineStart);

// Every path the lib-root convention would accept, in extension-table order
// (`.cppm` first, then whatever `[build] module_extensions` declares). An
// explicit `[lib] path` collapses this to that one entry.
std::vector<std::filesystem::path> lib_root_candidates(const Manifest& manifest);

// The lib root that EXISTS under `projectRoot`. `mcpp.manifest.types` has the
// non-probing form, which answers with the conventional NAME and is the right
// one for a diagnostic; this is the right one for "which file is actually
// there", and a project whose interfaces are `.ixx` needs it.
std::filesystem::path resolve_lib_root_path(const Manifest& manifest,
                                            const std::filesystem::path& projectRoot);

} // namespace mcpp::manifest

namespace mcpp::manifest {

namespace t = mcpp::libs::toml;

namespace {

ManifestError error(const std::filesystem::path& origin,
                    const std::string& msg,
                    t::Position pos = {0, 0}) {
    return ManifestError{msg, origin, pos.line, pos.column};
}

// TWO KEYS AT ONE PATH (mcpp#1043, design 2026-12-06 §4.8). In a dependency table the two are a
// package and a package of its namespace (`mcpplibs.mwrap` beside `mcpplibs.mwrap.opencv`), and
// TOML holds both only when the shorter is quoted: one key quoted, however many longer ones there
// are. The message names the shorter key once, counts the others under it, and shows its line
// with the key quoted -- which is its spelling, not the quoted key docs/51 deprecates.
std::string key_conflict_message(std::string_view text, const t::KeyConflict& c) {
    static constexpr std::string_view kTables[] = {"dependencies.", "dev-dependencies.", "build-dependencies."};
    std::string_view table;
    std::string_view key = c.shorter;
    for (auto const t : kTables) {
        const auto at = c.shorter.find(t);
        if (at != std::string::npos && (at == 0 || c.shorter[at - 1] == '.')) {
            table = std::string_view(c.shorter).substr(0, at + t.size() - 1);
            key = std::string_view(c.shorter).substr(at + t.size());
            break;
        }
    }
    const auto relative = [&](std::string_view full) {
        return table.empty() ? full : full.substr(table.size() + 1);
    };
    if (c.shorter == c.longer)
        return std::format("`{}` is defined twice: line {} and line {}", relative(c.shorter), c.shorterAt.line,
                           c.longerAt.line);
    // The other keys below the shorter one, by the lines that begin with it.
    std::size_t below = 0;
    const auto prefix = std::string(key) + ".";
    std::string line;
    std::size_t n = 0;
    for (std::size_t at = 0; at <= text.size(); ++n) {
        const auto eol = std::min(text.find('\n', at), text.size());
        auto l = text.substr(at, eol - at);
        while (!l.empty() && (l.front() == ' ' || l.front() == '\t')) l.remove_prefix(1);
        if (l.starts_with(prefix) && l.find('=') != std::string_view::npos) ++below;
        if (n + 1 == c.shorterAt.line) line = std::string(l);
        at = eol + 1;
    }
    std::string message = std::format("`{}` is a value here, and a table for `{}` (line {}){}", key,
                                      relative(c.longer), c.longerAt.line,
                                      below > 1 ? std::format(" and {} more key{}", below - 1, below > 2 ? "s" : "") : "");
    if (table.empty()) return message;
    const auto eq = line.find('=');
    const auto value = eq == std::string::npos ? std::string("...") : std::string(line.substr(eq + 1));
    auto trimmed = std::string_view(value);
    while (!trimmed.empty() && trimmed.front() == ' ') trimmed.remove_prefix(1);
    message += std::format("\n  help: quote the shorter key: \"{}\" = {}", key, trimmed);
    message += "\n  note: a quoted key that names a package beside its children is its spelling, and is not "
               "the deprecated one";
    return message;
}

// A rejection that names its key -- `[build].sources must be …`, `[package]
// needs …`, the convention of these messages -- is located where that key (or
// that table's header) is written, so a reader of the message, or of the
// envelope, is taken to the line (design 2026-10-26 §5.6). The first
// `[table]` or `[table].key` in the message is the one it is about; a table
// whose name the message elides (`[target.'cfg(...)']`) is not located.
void locate_named_key(ManifestError& e, const t::Document& doc) {
    const std::string_view msg = e.message;
    const auto open = msg.find('[');
    if (open == std::string_view::npos) return;
    const auto close = msg.find(']', open);
    if (close == std::string_view::npos || close == open + 1) return;
    std::string dotted(msg.substr(open + 1, close - open - 1));
    std::string table = dotted;
    std::size_t i = close + 1;
    if (i + 1 < msg.size() && msg[i] == '.') {
        std::size_t j = i + 1;
        while (j < msg.size() && (std::isalnum(static_cast<unsigned char>(msg[j]))
                                  || msg[j] == '_' || msg[j] == '-'))
            ++j;
        if (j > i + 1) dotted += "." + std::string(msg.substr(i + 1, j - i - 1));
    }
    auto at = doc.position_of(dotted);
    if (!at && dotted != table) at = doc.position_of(table);
    if (!at) return;
    e.line = at->line;
    e.column = at->column;
}

// One `requires` array, of `[package]` or of a `[target.<sel>]` (design
// 2026-10-26 §6.3, D20): each entry a string, or a table
// A list of file entries (design 2026-11-16 §4.1): a string, which is
// `{ from = <string> }`, or a `{ from, to, name }` table; `to` defaults to ".".
// `where` names the key for the messages (`runtime.deploy`, `[test] files`).
std::expected<std::vector<DeployEntry>, std::string>
read_file_entries(const t::Value& v, std::string_view where) {
    if (!v.is_array())
        return std::unexpected(std::format(
            "{} must be an array of paths or `{{ from = \"...\", to = \"...\" }}` tables", where));
    std::vector<DeployEntry> out;
    std::size_t index = 0;
    for (auto const& value : v.as_array()) {
        ++index;
        std::string from, to = ".", name;
        bool named = false;
        if (value.is_string()) {
            from = value.as_string();
        } else if (value.is_table()) {
            auto const& table = value.as_table();
            for (auto const& [key, kv] : table) {
                if (key != "from" && key != "to" && key != "name")
                    return std::unexpected(std::format(
                        "{}[{}] has unsupported key '{}'; the keys are `from`, `to` and `name`",
                        where, index, key));
                if (!kv.is_string())
                    return std::unexpected(std::format(
                        "{}[{}]: `from`, `to` and `name` must be strings", where, index));
                (key == "from" ? from : key == "to" ? to : name) = kv.as_string();
                named = named || key == "name";
            }
            if (!table.contains("from"))
                return std::unexpected(std::format("{}[{}] has no `from`", where, index));
        } else {
            return std::unexpected(std::format("{}[{}] must be a path or a table with `from`", where, index));
        }
        if (auto p = deploy_path_problem("from", from, false); !p.empty())
            return std::unexpected(std::format("{}[{}]: {}", where, index, p));
        if (auto p = deploy_path_problem("to", to, true); !p.empty())
            return std::unexpected(std::format("{}[{}]: {}", where, index, p));
        if (named)
            if (auto p = deploy_name_problem(name); !p.empty())
                return std::unexpected(std::format("{}[{}]: {}", where, index, p));
        out.push_back({from, to, name});
    }
    return out;
}

// `{ layer = "<capability>", visibility = "public" | "private" }`. A string
// is a public requirement, as it always was. `private` is accepted for the
// C++ layer alone -- a second C library in one image is not an island, it is
// two C libraries (openkal's boundary) -- and refused otherwise, naming
// `requires-private-layer`. `where` names the table for the messages.
std::expected<void, std::string>
read_requires(const t::Value& v, std::string_view where,
              std::vector<std::string>& publicOut, std::vector<std::string>& privateOut) {
    if (!v.is_array())
        return std::unexpected(std::format(
            "{} requires must be an array of capabilities, such as "
            "[\"mcpp:compiler=llvm\"] or [{{ layer = \"mcpp:c++-abi=libstdc++\", "
            "visibility = \"private\" }}]", where));
    for (auto const& e : v.as_array()) {
        if (e.is_string()) { publicOut.push_back(e.as_string()); continue; }
        if (!e.is_table())
            return std::unexpected(std::format(
                "{} requires: an entry is a string or a table {{ layer, visibility }}", where));
        std::string layer, visibility = "public";
        for (auto const& [k, kv] : e.as_table()) {
            if (k == "layer" && kv.is_string()) layer = kv.as_string();
            else if (k == "visibility" && kv.is_string()) visibility = kv.as_string();
            else
                return std::unexpected(std::format(
                    "{} requires: `{}` is not a member of a requirement; the members are "
                    "`layer` (a string) and `visibility` (\"public\" or \"private\")", where, k));
        }
        if (layer.empty())
            return std::unexpected(std::format("{} requires: a table entry needs `layer`", where));
        if (visibility == "public") { publicOut.push_back(layer); continue; }
        if (visibility != "private")
            return std::unexpected(std::format(
                "{} requires: visibility = \"{}\"; the values are \"public\" and \"private\"",
                where, visibility));
        if (!layer.starts_with("mcpp:c++-abi="))
            return std::unexpected(std::format(
                "{} requires: visibility = \"private\" is for `mcpp:c++-abi=<impl>` only, "
                "and `{}` is another layer [requires-private-layer].\n"
                "       A private C++ runtime stays behind its package's C interface; "
                "one image has one C library and one compiler runtime.", where, layer));
        privateOut.push_back(layer);
    }
    return {};
}

// #227 follow-up: libs/toml.cppm's `[[dotted.path]]` support is intentionally
// schema-agnostic — it accepts an array-of-tables at ANY dotted path, so a
// doubled-bracket typo like `[[dependencies]]` (single brackets meant) or
// `[[toolchain]]` parses cleanly as an Array Value there. Every mcpp consumer
// reads such sections via get_table(), which returns nullptr for a non-table
// Value, so the section silently reads as ABSENT (e.g. all dependencies
// silently dropped) with no parse error and no warning. Close the grammar
// here, at the manifest layer, instead of hardcoding mcpp section names into
// the generic TOML layer: the only legitimate array-of-tables in mcpp.toml
// today is `[[build.flags]]`.
bool is_array_of_tables(const t::Value& v) {
    if (!v.is_array()) return false;
    auto& arr = v.as_array();
    if (arr.empty()) return false;
    for (auto& e : arr) if (!e.is_table()) return false;
    return true;
}

// A key as a TOML header has to spell it: bare when every character is one a
// bare key admits, quoted otherwise. Messages name a conditional section with
// it, so that the name a reader sees can be pasted back into a manifest:
// `[target.'cfg(env = "android")'.dependencies]`, not
// `[target.cfg(env = "android").dependencies]`, which does not parse.
std::string toml_header_key(std::string_view key) {
    const bool bare = !key.empty() && std::ranges::all_of(key, [](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-';
    });
    if (bare) return std::string(key);
    if (key.find('\'') == std::string_view::npos) return std::format("'{}'", key);
    std::string out = "\"";
    for (char c : key) {
        if (c == '"' || c == '\\') out += '\\';
        out += c;
    }
    return out + "\"";
}

// #253: shared parser for the per-glob flags array shape
// `[{ glob = "...", cflags/cxxflags/asmflags/defines = [...] }, ...]` —
// one entry grammar for `[build].flags` and `[features].<name>.flags`.
// `ctxLabel` names the anchoring key in error messages. Entries append to
// `dst` in declaration order (order is the override semantics). Returns an
// error message, or nullopt on success.
std::optional<std::string> parse_glob_flags_value(
    const t::Value& fv, std::string_view ctxLabel, std::vector<GlobFlags>& dst)
{
    if (!fv.is_array()) {
        return std::format(
            "{} must be an array of inline tables "
            "(flags = [{{ glob = \"...\", cxxflags = [...] }}, ...])", ctxLabel);
    }
    for (auto& ev : fv.as_array()) {
        if (!ev.is_table()) {
            return std::format(
                "{} entries must be inline tables with a `glob` key", ctxLabel);
        }
        auto& et = ev.as_table();
        GlobFlags gf;
        for (auto& [k, v] : et) {
            auto read_list = [&](std::vector<std::string>& out) -> bool {
                if (!v.is_array()) return false;
                for (auto& s : v.as_array())
                    if (s.is_string()) out.push_back(s.as_string());
                return true;
            };
            bool ok = false;
            if      (k == "glob")     { ok = v.is_string(); if (ok) gf.glob = v.as_string(); }
            else if (k == "cflags")   ok = read_list(gf.cflags);
            else if (k == "cxxflags") ok = read_list(gf.cxxflags);
            else if (k == "asmflags") ok = read_list(gf.asmflags);
            else if (k == "defines")  ok = read_list(gf.defines);
            if (!ok) {
                return std::format(
                    "{}: invalid key '{}' (expected glob = \"...\" "
                    "plus cflags/cxxflags/asmflags/defines arrays)", ctxLabel, k);
            }
        }
        if (gf.glob.empty()) {
            return std::format("{} entry is missing its `glob` key", ctxLabel);
        }
        dst.push_back(std::move(gf));
    }
    return std::nullopt;
}

// Allowlist entries are dotted paths whose segments may be the wildcard `*`,
// matching exactly one path segment — needed for #253's `features.<name>.flags`,
// whose middle segment (the feature name) is author-chosen.
bool aot_path_matches(std::string_view pattern, std::string_view path) {
    while (true) {
        auto pDot = pattern.find('.');
        auto sDot = path.find('.');
        auto pSeg = pattern.substr(0, pDot);
        auto sSeg = path.substr(0, sDot);
        if (pSeg != "*" && pSeg != sSeg) return false;
        if (pDot == std::string_view::npos || sDot == std::string_view::npos)
            return pDot == std::string_view::npos && sDot == std::string_view::npos;
        pattern.remove_prefix(pDot + 1);
        path.remove_prefix(sDot + 1);
    }
}

std::optional<std::string> find_disallowed_array_of_tables(
    const t::Table& tbl, const std::string& prefix,
    std::span<const std::string_view> allowlist)
{
    for (auto& [k, v] : tbl) {
        std::string path = prefix.empty() ? k : std::format("{}.{}", prefix, k);
        if (is_array_of_tables(v)) {
            bool allowed = false;
            for (auto a : allowlist) if (aot_path_matches(a, path)) { allowed = true; break; }
            if (!allowed) return path;
        } else if (v.is_table()) {
            if (auto found = find_disallowed_array_of_tables(v.as_table(), path, allowlist))
                return found;
        }
    }
    return std::nullopt;
}

// [c-abi-absent] — the facilities a C library does not supply (design
// 2026-09-20 §5.7.5). The set of names it DOES supply is not enumerable in a
// manifest; the exceptions are, and enumerating an exception is what lets a CI
// run contradict it.
//
// A TOP-LEVEL TABLE, AND MEASURED TO BE ONE RATHER THAN CHOSEN. Written as
// `[c-abi].absent` — which reads better, and is where the first draft put it
// — every mcpp older than this one REFUSES THE WHOLE MANIFEST, on every
// target, with `[c-abi] has no member 'absent'`: the `[c-abi]` parser
// enumerates its members and rejects anything else. Measured against the
// genuine published 2026.9.18.3 archive (the index floor at the time) on the
// exact manifest openkal-musl 0.17.0 would publish. An unknown TOP-LEVEL
// table, by the same measurement, is ignored and the build completes.
//
// The difference decides whether this table can ship at all. Everything here
// is PURELY DIAGNOSTIC — `c_abi_absent_facility_advice` appends a note to a
// link that has ALREADY failed, and no flag, link line or artifact depends on
// it — so an engine that ignores the table produces exactly the raw linker
// error it produces today. Nested, the table would instead have forced the
// index floor up to this release, taking the whole index away from clients
// stopped below it for a note they merely would not have received.
//
//   [c-abi-absent]
//   fork     = { form = "link" }
//   mprotect = { form = "enosys", note = "openkal has no operation upon a
//                mapping's protection" }
//
// `form` is required and closed: a facility absent in an unnamed shape is one
// nobody can assert against. `link` is the shape openkal's own model requires
// (SPEC 0.14 §6.1, which calls a run-time report of unsupportedness a defect);
// the other two are departures from it, named so that a departure is something
// that can be counted.
//
// THE SHAPE OF THIS FUNCTION IS MEASURED RATHER THAN STYLISTIC. Written as a
// block inside `parse_string` it crashed clang 20.1.7 on Windows during LLVM
// IR generation (exception 0xC0000005); moved out to a free function returning
// `std::expected<std::vector<CAbiAbsentEntry>, std::string>` the crash moved
// with it, now naming this function. Every other host and every other compiler
// compiled all three spellings. What it takes is the plainest form available:
// an out parameter and an optional error, with no `expected` over a vector of
// structs carrying strings. The note is here so that a later tidy-up does not
// restore a shorter spelling and rediscover this on a Windows runner.
//
// It also belongs in this anonymous namespace and not in the module's exported
// purview, where the first two spellings were written. An inline function in
// the purview is emitted into every importer of the module; this one is an
// implementation detail of `parse_string` and has no reader outside it.
inline std::optional<std::string>
parse_c_abi_absent(const t::Value& v,
                   std::vector<mcpp::targetside::CAbiAbsentEntry>& out) {
    if (!v.is_table())
        return std::optional<std::string>(std::string(
            "[c-abi-absent] must be a table of facility names, each with a "
            "`form`: fork = { form = \"link\" }"));
    for (auto const& kv : v.as_table()) {
        const std::string& name = kv.first;
        const t::Value&    ent  = kv.second;
        if (!ent.is_table())
            return std::optional<std::string>(std::format(
                "[c-abi-absent].{} must be a table with a `form`: "
                "{} = {{ form = \"link\" }}", name, name));
        const auto& et = ent.as_table();
        for (auto const& m : et)
            if (m.first != "form" && m.first != "note")
                return std::optional<std::string>(std::format(
                    "[c-abi-absent].{} has no member '{}'; the members are: "
                    "form, note", name, m.first));
        auto fit = et.find("form");
        if (fit == et.end() || !fit->second.is_string())
            return std::optional<std::string>(std::format(
                "[c-abi-absent].{} is missing `form`. An absence with no "
                "named shape is one nothing can assert against; the shapes "
                "are \"link\" (the definition is absent), \"enosys\" (it "
                "exists and reports that it cannot act) and "
                "\"accepted-no-effect\" (the call succeeds and part of what "
                "it asked for is not done).", name));
        auto form = mcpp::targetside::parse_c_abi_absent_form(fit->second.as_string());
        if (!form)
            return std::optional<std::string>(std::format(
                "[c-abi-absent].{}.form = \"{}\" names no known shape. The "
                "shapes are \"link\", \"enosys\" and \"accepted-no-effect\".",
                name, fit->second.as_string()));
        mcpp::targetside::CAbiAbsentEntry e;
        e.name = name;
        e.form = *form;
        if (auto nit = et.find("note"); nit != et.end() && nit->second.is_string())
            e.note = nit->second.as_string();
        out.push_back(std::move(e));
    }
    // A PLAIN COMPARATOR AND NOT A PROJECTION. `std::ranges::sort(out, {},
    // &CAbiAbsentEntry::name)` says the same thing and crashed clang 20.1.7 on
    // Windows while generating code for this function (0xC0000005). A
    // pointer-to-member used as a projection is a shape this codebase has met
    // before on that front end; the note is here so the shorter spelling is
    // not restored as a tidy-up.
    std::sort(out.begin(), out.end(),
              [](const mcpp::targetside::CAbiAbsentEntry& a,
                 const mcpp::targetside::CAbiAbsentEntry& b) {
                  return a.name < b.name;
              });
    return std::nullopt;
}

// A `{ path = "…" }` sysroot, absolute: relative to the directory of the file
// that wrote it, with `~` standing for the home directory.
std::filesystem::path absolute_sysroot_path(const std::filesystem::path& origin,
                                            const std::string& written) {
    std::filesystem::path p(written);
    if (written == "~" || written.starts_with("~/")) {
        if (auto h = mcpp::invocation::get((mcpplibs::os::host() == mcpplibs::os::platform::windows) ? "USERPROFILE" : "HOME"))
            p = std::filesystem::path(*h) / (written.size() > 2 ? written.substr(2) : std::string{});
    }
    if (p.is_relative()) {
        std::error_code ec;
        auto dir = origin.parent_path();
        if (dir.is_relative()) dir = std::filesystem::absolute(dir, ec);
        p = dir / p;
    }
    return p.lexically_normal();
}

// `[target.<triple>].sysroot`: the refusal for a value the row cannot take, or
// nullopt. Kept out of `parse_string` for the reason the helper above states.
//
// ON AN MSVC-ABI ROW THE SYSROOT IS AN MSVC TOOLSET. The compiler is the
// toolchain (`cl.exe` or clang) and the toolset -- its STL, its CRT and the
// Windows SDK that follows it -- is what the compiler builds against, which is
// what this key names on every other row too. The spellings are the msvc
// family's own: `msvc@system`, `msvc@<toolset>` (an installed toolset first,
// then the package) and `xim:msvc@<toolset>` (the package only). The row is
// recognised by its spelling because this module does not parse triples;
// `x86_64-windows-msvc` and `x86_64-pc-windows-msvc` both end in `-msvc`.
std::optional<std::string> sysroot_refusal(std::string_view triple, std::string_view value) {
    const bool msvcRow = triple.find("windows") != std::string_view::npos
                      && triple.ends_with("-msvc");
    if (msvcRow) {
        const bool pkg = value.starts_with("xim:");
        const std::string_view spec = pkg ? value.substr(4) : value;
        const bool ok = spec.starts_with("msvc@") && spec.size() > 5
                     && !(pkg && spec == "msvc@system");
        if (ok) return std::nullopt;
        return std::format(
            "[target.{}].sysroot = '{}': on an MSVC-ABI row the sysroot is an "
            "MSVC toolset, written \"msvc@system\", \"msvc@<toolset>\" (an "
            "installed toolset first, then the package), "
            "\"xim:msvc@<toolset>\" (the package only) or, for clang, "
            "{{ path = \"<dir>\" }}.",
            triple, value);
    }
    // A package (`<ns>:<name>`), a locator (`<family>@system` or
    // `<family>@<version>`), `path:<dir>`, `source`, or "". Whether THIS row
    // takes the form is decided where the target is known; this only refuses a
    // value that is no form at all.
    if (!value.empty() && value != "source" && value.find(':') == std::string_view::npos
        && value.find('@') == std::string_view::npos) {
        return std::format(
            "[target.{}].sysroot = '{}' is not a sysroot. A sysroot is a package "
            "(\"xim:glibc@2.39\"), a locator (\"glibc@system\", \"musl@system\", "
            "\"macosx@system\", \"iphoneos@18.5\", \"msvc@system\"), "
            "{{ path = \"<dir>\" }}, or \"\" for no prebuilt C library.",
            triple, value);
    }
    return std::nullopt;
}

} // namespace


namespace {
std::expected<Manifest, ManifestError> parse_document(const t::Document& document,
                                                      const std::filesystem::path& origin,
                                                      LoadContext ctx);

// Whether `at` holds `key` of the registry table `table` ("" for the table itself); a segment
// `<sel>` or `<name>` matches each child table.
bool declares(const t::Table& at, std::string_view table, std::string_view key) {
    if (table.empty()) return key.empty() || at.find(key) != at.end();
    const auto dot  = table.find('.');
    const auto seg  = table.substr(0, dot);
    const auto rest = dot == std::string_view::npos ? std::string_view{} : table.substr(dot + 1);
    if (seg.starts_with('<')) {
        for (auto const& [_, v] : at)
            if (v.is_table() && declares(v.as_table(), rest, key)) return true;
        return false;
    }
    auto it = at.find(seg);
    return it != at.end() && it->second.is_table() && declares(it->second.as_table(), rest, key);
}

// The registry's keys a manifest states are the keys this invocation used: each is recorded
// for the test run that asked (SPEC-017 P5.6 `exercise`, design 2026-11-20 §5.16). A key is
// one item wherever it is written: under `[target.<sel>.build]` when it is conditional, under
// `[workspace.<table>]` when it is shared.
void record_declared_keys(const t::Document& doc) {
    for (auto const& row : kKeyRegistry) {
        const bool here = declares(doc.root(), row.table, row.key)
            || (row.conditional && row.table == "build"
                && declares(doc.root(), "target.<sel>.build", row.key))
            || (row.shared && declares(doc.root(), std::format("workspace.{}", row.table), row.key));
        if (here)
            mcpp::surface::exercised(mcpp::surface::kKey, row.key.empty()
                ? std::string(row.table) : std::format("{}.{}", row.table, row.key));
    }
}
}

std::expected<Manifest, ManifestError> parse_string(std::string_view content,
                                                    const std::filesystem::path& origin,
                                                    LoadContext ctx) {
    auto doc = t::parse(content);
    if (!doc) {
        if (doc.error().conflict)
            return std::unexpected(error(origin, key_conflict_message(content, *doc.error().conflict),
                                         doc.error().where));
        return std::unexpected(error(origin, doc.error().message, doc.error().where));
    }
    auto m = parse_document(*doc, origin, ctx);
    if (!m && m.error().line == 0) locate_named_key(m.error(), *doc);
    if (m) record_declared_keys(*doc);
    if (m)
        for (auto const& r : doc->redefinitions()) m->reopenedTables.push_back(r.path);
    return m;
}

std::vector<std::string> reopened_dotted_tables(std::string_view text) {
    std::vector<std::string> out;
    if (auto doc = t::parse(text))
        for (auto const& r : doc->redefinitions()) out.push_back(r.path);
    return out;
}

namespace {

bool c_identifier(std::string_view s) {
    if (s.empty()) return false;
    const auto first = static_cast<unsigned char>(s.front());
    if (!(std::isalpha(first) || first == '_')) return false;
    for (unsigned char c : s)
        if (!(std::isalnum(c) || c == '_')) return false;
    return true;
}

// An integer suffix is a C identifier suffix without '_': `U`, `LL`, `u`.
bool define_suffix_ok(std::string_view s) {
    if (s.empty()) return true;
    const auto first = static_cast<unsigned char>(s.front());
    if (!std::isalpha(first)) return false;
    for (unsigned char c : s)
        if (!std::isalnum(c)) return false;
    return true;
}

std::optional<mcpp::pm::DefineValue> define_literal(const t::Value& v) {
    if (v.is_int()) return mcpp::pm::DefineValue{.integer = true, .integerValue = v.as_int()};
    if (v.is_string()) return mcpp::pm::DefineValue{.text = v.as_string()};
    // `false`: the macro is not defined (mcpp#1096). TOML has no null.
    if (v.is_bool() && !v.as_bool()) return mcpp::pm::DefineValue{.undefined = true};
    return std::nullopt;
}

// One `[defines.<MACRO>]` table. A bad declaration is an owner error the
// build records as `define-owner`; the manifest still loads so the refusal
// is the build's.
std::expected<Manifest::AssignableDefine, std::string>
parse_assignable_define(std::string_view name, const t::Table& table) {
    Manifest::AssignableDefine out;
    if (!c_identifier(name))
        return std::unexpected(std::format(
            "[defines.{}] is not a C identifier [define-owner]", name));
    static constexpr std::string_view kKeys[] = {
        "type", "default", "suffix", "min", "max", "scope", "values",
    };
    for (auto const& [k, v] : table) {
        if (std::ranges::find(kKeys, k) != std::end(kKeys)) continue;
        return std::unexpected(std::format(
            "[defines.{}] has no key '{}' [define-owner]", name, k));
    }
    auto type = table.find("type");
    if (type == table.end() || !type->second.is_string()
        || (type->second.as_string() != "integer" && type->second.as_string() != "string"
            && type->second.as_string() != "enum"))
        return std::unexpected(std::format(
            "[defines.{}] type is integer, string or enum [define-owner]", name));
    out.type = type->second.as_string();
    if (auto s = table.find("scope"); s != table.end()) {
        if (!s->second.is_string()
            || (s->second.as_string() != "interface" && s->second.as_string() != "private"))
            return std::unexpected(std::format(
                "[defines.{}] scope is interface or private [define-owner]", name));
        out.scope = s->second.as_string();
    }
    if (auto s = table.find("suffix"); s != table.end()) {
        if (out.type != "integer" || !s->second.is_string() || !define_suffix_ok(s->second.as_string())
            || s->second.as_string().empty())
            return std::unexpected(std::format(
                "[defines.{}] suffix is an integer suffix such as U [define-owner]", name));
        out.suffix = s->second.as_string();
    }
    if (auto v = table.find("values"); v != table.end()) {
        if (out.type != "enum" || !v->second.is_array())
            return std::unexpected(std::format(
                "[defines.{}] values is the list an enum accepts [define-owner]", name));
        for (auto const& e : v->second.as_array()) {
            if (!e.is_string() || e.as_string().empty())
                return std::unexpected(std::format(
                    "[defines.{}] values are strings [define-owner]", name));
            out.values.push_back(e.as_string());
        }
        if (out.values.empty())
            return std::unexpected(std::format(
                "[defines.{}] names no value [define-owner]", name));
    } else if (out.type == "enum") {
        return std::unexpected(std::format(
            "[defines.{}] names the values it accepts [define-owner]", name));
    }
    auto def = table.find("default");
    if (def == table.end())
        return std::unexpected(std::format(
            "[defines.{}] states a default [define-owner]", name));
    auto literal = define_literal(def->second);
    if (!literal)
        return std::unexpected(std::format(
            "[defines.{}] default is an integer, a string, or false (not defined) [define-owner]", name));
    if (literal->undefined) {
        // Undefined unless an edge writes a value: the declaration's domain
        // holds `false`, and the type states what a value is.
    } else if (out.type == "integer") {
        if (!literal->integer)
            return std::unexpected(std::format(
                "[defines.{}] default is an integer [define-owner]", name));
    } else if (literal->integer) {
        return std::unexpected(std::format(
            "[defines.{}] default is a string [define-owner]", name));
    }
    if (out.type == "enum" && !literal->undefined
        && std::ranges::find(out.values, literal->text) == out.values.end())
        return std::unexpected(std::format(
            "[defines.{}] default is one of its values [define-owner]", name));
    out.defaultValue = *literal;
    auto bound = [&](const char* key, bool& has, std::int64_t& n) -> std::optional<std::string> {
        auto it = table.find(key);
        if (it == table.end()) return std::nullopt;
        if (out.type != "integer" || !it->second.is_int())
            return std::format("[defines.{}] {} is an integer bound [define-owner]", name, key);
        has = true;
        n = it->second.as_int();
        return std::nullopt;
    };
    if (auto e = bound("min", out.hasMin, out.min)) return std::unexpected(*e);
    if (auto e = bound("max", out.hasMax, out.max)) return std::unexpected(*e);
    if (out.hasMin && out.hasMax && out.min > out.max)
        return std::unexpected(std::format(
            "[defines.{}] min is greater than max [define-owner]", name));
    if (out.type == "integer" && !out.defaultValue.undefined) {
        if (out.hasMin && out.defaultValue.integerValue < out.min)
            return std::unexpected(std::format(
                "[defines.{}] default is below min [define-owner]", name));
        if (out.hasMax && out.defaultValue.integerValue > out.max)
            return std::unexpected(std::format(
                "[defines.{}] default is above max [define-owner]", name));
    }
    if (out.defaultValue.text.find_first_of(" \t\r\n") != std::string::npos)
        return std::unexpected(std::format(
            "[defines.{}] default is one word [define-owner]", name));
    return out;
}

// A condition may rewrite default, min and max. Rewriting the declaration
// itself is an owner error.
std::expected<ConditionalConfig::DefineBoundPatch, std::string>
parse_define_patch(std::string_view where, const t::Table& table, std::string_view type) {
    ConditionalConfig::DefineBoundPatch out;
    static constexpr std::string_view kBound[] = {"default", "min", "max"};
    static constexpr std::string_view kOwner[] = {"type", "suffix", "scope", "values"};
    for (auto const& [k, v] : table) {
        if (std::ranges::find(kOwner, k) != std::end(kOwner))
            return std::unexpected(std::format(
                "{} rewrites {}, which the declaration states [define-owner]", where, k));
        if (std::ranges::find(kBound, k) == std::end(kBound))
            return std::unexpected(std::format(
                "{} has no key '{}' [define-owner]", where, k));
        (void)v;
    }
    if (auto it = table.find("default"); it != table.end()) {
        auto literal = define_literal(it->second);
        if (!literal || literal->undefined)
            return std::unexpected(std::format(
                "{} default is an integer or a string; whether the macro may be undefined is the "
                "declaration's [define-owner]", where));
        if (type == "integer" && !literal->integer)
            return std::unexpected(std::format("{} default is an integer [define-owner]", where));
        if (type != "integer" && literal->integer)
            return std::unexpected(std::format("{} default is a string [define-owner]", where));
        out.hasDefault = true;
        out.defaultValue = *literal;
    }
    auto bound = [&](const char* key, bool& has, std::int64_t& n) -> std::optional<std::string> {
        auto it = table.find(key);
        if (it == table.end()) return std::nullopt;
        if (type != "integer" || !it->second.is_int())
            return std::format("{} {} is an integer bound [define-owner]", where, key);
        has = true;
        n = it->second.as_int();
        return std::nullopt;
    };
    if (auto e = bound("min", out.hasMin, out.min)) return std::unexpected(*e);
    if (auto e = bound("max", out.hasMax, out.max)) return std::unexpected(*e);
    return out;
}

std::string_view macro_name_of(std::string_view entry) {
    if (entry.starts_with('!')) entry.remove_prefix(1);
    return entry.substr(0, entry.find('='));
}

void note_define_collisions(Manifest& m) {
    if (m.assignableDefines.empty()) return;
    auto clash = [&](std::string_view where, std::string_view entry) {
        const auto name = std::string(macro_name_of(entry));
        if (!m.assignableDefines.contains(name)) return;
        m.defineOwnerErrors.push_back(std::format(
            "[defines.{}] is also written in {} [define-owner]", name, where));
    };
    for (auto const& d : m.buildConfig.defines) clash("[build] defines", d);
    for (auto const& [feature, defs] : m.buildConfig.featureDefines)
        for (auto const& d : defs) clash(std::format("[features.{}] defines", feature), d);
    for (auto const& t : m.targets)
        for (auto const& d : t.defines) clash(std::format("[targets.{}] defines", t.name), d);
    for (auto const& cc : m.conditionalConfigs)
        for (auto const& d : cc.inputs.defines)
            clash(std::format("[target.{}] defines", cc.predicate), d);
}

std::expected<Manifest::FeatureMutexGroup, std::string>
parse_feature_mutex_group(std::string_view where, std::string_view name, std::string_view gate,
                          const t::Table& table) {
    Manifest::FeatureMutexGroup out;
    out.name = std::string(name);
    out.gate = std::string(gate);
    static constexpr std::string_view kAllowed[] = {"members", "default", "required"};
    for (auto const& [k, v] : table) {
        if (std::ranges::find(kAllowed, k) == std::end(kAllowed))
            return std::unexpected(std::format(
                "{} has no key '{}' [feature-mutex-group-owner]", where, k));
        (void)v;
    }
    auto mit = table.find("members");
    if (mit == table.end() || !mit->second.is_array())
        return std::unexpected(std::format(
            "{} requires a non-empty string array `members` [feature-mutex-group-owner]", where));
    for (auto const& elem : mit->second.as_array()) {
        if (!elem.is_string() || elem.as_string().empty())
            return std::unexpected(std::format(
                "{} members must be non-empty feature names [feature-mutex-group-owner]", where));
        const auto& s = elem.as_string();
        if (std::ranges::find(out.members, s) != out.members.end())
            return std::unexpected(std::format(
                "{} lists member '{}' more than once [feature-mutex-group-owner]", where, s));
        out.members.push_back(s);
    }
    if (out.members.empty())
        return std::unexpected(std::format(
            "{} members must not be empty [feature-mutex-group-owner]", where));
    if (auto dit = table.find("default"); dit != table.end()) {
        if (!dit->second.is_string() || dit->second.as_string().empty())
            return std::unexpected(std::format(
                "{} default must be a non-empty feature name [feature-mutex-group-owner]", where));
        out.hasDefault = true;
        out.defaultMember = dit->second.as_string();
        if (std::ranges::find(out.members, out.defaultMember) == out.members.end())
            return std::unexpected(std::format(
                "{} default '{}' is not in members [feature-mutex-group-owner]",
                where, out.defaultMember));
    }
    if (auto rit = table.find("required"); rit != table.end()) {
        if (!rit->second.is_bool())
            return std::unexpected(std::format(
                "{} required must be true or false [feature-mutex-group-owner]", where));
        out.required = rit->second.as_bool();
    }
    if (out.hasDefault && out.required)
        return std::unexpected(std::format(
            "{} cannot declare both `default` and `required = true` [feature-mutex-group-owner]",
            where));
    return out;
}

std::expected<ConditionalConfig::FeatureMutexGroupPatch, std::string>
parse_feature_mutex_group_patch(std::string_view where, const t::Table& table) {
    ConditionalConfig::FeatureMutexGroupPatch out;
    for (auto const& [k, v] : table) {
        if (k != "default")
            return std::unexpected(std::format(
                "{} may only override `default`, not '{}' [feature-mutex-group-owner]", where, k));
        if (!v.is_string() || v.as_string().empty())
            return std::unexpected(std::format(
                "{} default must be a non-empty feature name [feature-mutex-group-owner]", where));
        out.hasDefault = true;
        out.defaultMember = v.as_string();
    }
    return out;
}

void parse_decisions_table(const t::Table& table, std::string_view prefix, Manifest& m) {
    for (auto const& [k, v] : table) {
        if (!v.is_table()) {
            m.schemaWarnings.push_back(std::format(
                "[decisions] entry '{}' must be a table (ignored)", k));
            continue;
        }
        const auto& sub = v.as_table();
        const std::string fullKey = prefix.empty() ? k : std::format("{}.{}", prefix, k);
        const bool isLeaf = sub.empty() || std::ranges::any_of(sub, [](const auto& kv) {
            return !kv.second.is_table();
        });
        if (!isLeaf) {
            parse_decisions_table(sub, fullKey, m);
            continue;
        }
        Manifest::PackageDecision dec;
        if (auto dot = fullKey.rfind('.'); dot != std::string::npos) {
            dec.namespace_ = fullKey.substr(0, dot);
            dec.shortName  = fullKey.substr(dot + 1);
        } else {
            dec.shortName = fullKey;
        }
        dec.declaredIn = std::format("[decisions.\"{}\"]", fullKey);
        for (auto const& [dk, dv] : sub) {
            if (dk == "features") {
                if (!dv.is_array()) {
                    m.schemaWarnings.push_back(std::format(
                        "{} features must be an array of strings (ignored)", dec.declaredIn));
                    continue;
                }
                for (auto const& elem : dv.as_array()) {
                    if (elem.is_string() && !elem.as_string().empty())
                        dec.features.push_back(elem.as_string());
                }
            } else {
                m.schemaWarnings.push_back(std::format(
                    "{} has no key '{}' (ignored)", dec.declaredIn, dk));
            }
        }
        m.decisions[fullKey] = std::move(dec);
    }
}

void validate_feature_mutex_groups(Manifest& m) {
    if (m.featureMutexGroups.empty()) return;
    std::set<std::string> declared;
    for (auto const& [f, _] : m.featuresMap) if (f != "default") declared.insert(f);
    for (auto const& [f, _] : m.featureForwards) if (f != "default") declared.insert(f);
    for (auto const& [f, _] : m.featureDeps) declared.insert(f);
    for (auto const& [f, _] : m.buildConfig.featureDefines) declared.insert(f);
    for (auto const& [f, _] : m.buildConfig.featureSources) declared.insert(f);
    for (auto const& [f, _] : m.buildConfig.featureIncludeDirs) declared.insert(f);
    for (auto const& [f, _] : m.buildConfig.featureFlags) declared.insert(f);
    for (auto const& [f, _] : m.featureProvides) declared.insert(f);
    for (auto const& [f, _] : m.featureRequires) declared.insert(f);
    for (auto const& [f, _] : m.featureTools) declared.insert(f);
    for (auto const& [f, _] : m.featureRuleModule) declared.insert(f);
    for (auto const& [f, _] : m.featureDeviceExtensions) declared.insert(f);
    for (auto const& [f, _] : m.featureRequiresAbiThreads) declared.insert(f);
    for (auto const& [f, _] : m.featureRequiresAbiExceptions) declared.insert(f);
    for (auto const& cc : m.conditionalConfigs) {
        for (auto const& [f, _] : cc.featureDeps) declared.insert(f);
        for (auto const& [f, _] : cc.featureRequiresAbiThreads) declared.insert(f);
        for (auto const& [f, _] : cc.featureRequiresAbiExceptions) declared.insert(f);
    }

    std::map<std::string, std::string> memberOwner;
    for (auto const& [groupKey, g] : m.featureMutexGroups) {
        if (!g.gate.empty()) {
            if (!declared.contains(g.gate))
                m.featureMutexGroupOwnerErrors.push_back(std::format(
                    "[feature-mutex-groups.{}] gate feature '{}' is not declared in [features] "
                    "[feature-mutex-group-owner]", groupKey, g.gate));
            if (std::ranges::find(g.members, g.gate) != g.members.end())
                m.featureMutexGroupOwnerErrors.push_back(std::format(
                    "[feature-mutex-groups.{}] gate feature '{}' cannot also be a member of its own group "
                    "[feature-mutex-group-owner]", groupKey, g.gate));
        }
        for (auto const& mem : g.members) {
            if (!declared.contains(mem)) {
                m.featureMutexGroupOwnerErrors.push_back(std::format(
                    "[feature-mutex-groups.{}] member '{}' is not a declared feature "
                    "[feature-mutex-group-owner]", groupKey, mem));
                continue;
            }
            auto [it, inserted] = memberOwner.try_emplace(mem, groupKey);
            if (!inserted) {
                m.featureMutexGroupOwnerErrors.push_back(std::format(
                    "feature '{}' belongs to both [feature-mutex-groups.{}] and [feature-mutex-groups.{}] "
                    "[feature-mutex-group-owner]", mem, it->second, groupKey));
            }
        }
    }
    for (auto const& [fname, implied] : m.featuresMap) {
        for (auto const& imp : implied) {
            auto it = memberOwner.find(imp);
            if (it == memberOwner.end()) continue;
            if (fname == "default") {
                m.featureMutexGroupOwnerErrors.push_back(std::format(
                    "member '{}' of [feature-mutex-groups.{}] cannot appear in [features] default; "
                    "declare `default = \"{}\"` on the group instead [feature-mutex-group-owner]",
                    imp, it->second, imp));
            } else {
                m.featureMutexGroupOwnerErrors.push_back(std::format(
                    "member '{}' of [feature-mutex-groups.{}] cannot appear in [features.{}] implies "
                    "[feature-mutex-group-owner]", imp, it->second, fname));
            }
        }
    }
}

// The reader of one manifest document. `parse_string` gives it the text's
// document; the workspace layer gives it the document under `workspace.`
// (`[workspace.toolchain]` read as `[toolchain]`, ...), whose values keep
// the lines they were written on.
// THE INHERITABLE KEYS OF `[build]`, READ ONE WAY (mcpp#1091). `[build]` and
// `[workspace.build]` call this for the rows of `kWorkspaceBuildKeys`: a value
// is read, checked and refused the same in both, and the table form of
// `cxx_runtime` (`{ default, tests, shared }`) reaches both. A key written with
// a value of the wrong type is a load error; it used to be read as absent,
// which is how `[workspace.build] cxx_runtime = { shared = ... }` was ignored.
std::expected<void, ManifestError>
read_inheritable_build(const t::Document& doc, std::string_view table, BuildConfig& b,
                       const std::filesystem::path& origin) {
    const auto where = [&](std::string_view key) { return std::format("[{}].{}", table, key); };
    for (auto const& row : kWorkspaceBuildKeys) {
        const auto path = std::format("{}.{}", table, row.key);
        const t::Value* val = doc.get(path);
        if (!val || row.key == "cxx_runtime") continue;
        // `linkage` of a package is `[target.<sel>] linkage`; under `[build]`
        // it is an unknown key, reported by the known-key check and not read.
        if (row.key == "linkage" && table == "build") continue;
        const bool list = !std::holds_alternative<std::string BuildConfig::*>(row.field);
        if (list) {
            auto v = doc.get_string_array(path);
            if (!v)
                return std::unexpected(error(origin, std::format(
                    "{} must be a list of strings", where(row.key))));
            if (auto const* strings = std::get_if<std::vector<std::string> BuildConfig::*>(&row.field))
                b.**strings = *v;
            else
                for (auto& d : *v)
                    (b.**std::get_if<std::vector<std::filesystem::path> BuildConfig::*>(&row.field)).emplace_back(d);
            continue;
        }
        if (!val->is_string())
            return std::unexpected(error(origin, std::format("{} must be a string", where(row.key))));
        const auto s = val->as_string();
        if (row.key == "target" && mcpp::toolchain::target_set::is_set_spelling(s))
            // One target: `build`, `run` and `test` act on it by default, and a
            // default that built every architecture would charge each build for
            // all of them (SPEC-015 §3.3).
            return std::unexpected(error(origin, std::format(
                "{} = '{}' names a target set; [build] target names one target "
                "(`x86_64-openkal`). A set is written in [pack] targets, or as `--target {}`",
                where(row.key), s, s)));
        // #519: the vocabulary is closed, and a typo that reached the
        // resolver would silently mean "static".
        if (row.key == "dependency_linkage" && s != "static" && s != "shared")
            return std::unexpected(error(origin, std::format(
                "{} = '{}' is invalid; expected 'static' or 'shared'", where(row.key), s)));
        b.**std::get_if<std::string BuildConfig::*>(&row.field) = s;
    }
    // #336 -- cxx_runtime. Two spellings for one field, cargo-style: a string
    // for every role, or `{ default, tests, shared }` per role. Rejecting an
    // unknown value here lets flags.cppm parse it later with `value_or` and no
    // second validation path.
    auto check = [&](std::string_view at, const std::string& v) -> std::optional<ManifestError> {
        static constexpr std::string_view kOk[] = { "self-contained", "toolchain-coupled", "host-coupled" };
        for (auto k : kOk) if (v == k) return std::nullopt;
        return error(origin, std::format(
            "{} = '{}' is invalid; expected one of \"self-contained\", "
            "\"toolchain-coupled\", \"host-coupled\"", at, v));
    };
    const t::Value* val = doc.get(std::format("{}.cxx_runtime", table));
    if (!val) return {};
    if (val->is_string()) {
        if (auto e = check(where("cxx_runtime"), val->as_string())) return std::unexpected(*e);
        b.cxxRuntime = val->as_string();
        return {};
    }
    if (!val->is_table())
        return std::unexpected(error(origin, std::format("{} must be a string or a table", where("cxx_runtime"))));
    for (auto& [key, v] : val->as_table()) {
        if (key != "default" && key != "tests" && key != "shared")
            return std::unexpected(error(origin, std::format(
                "{} has unsupported key '{}'; expected 'default', 'tests' or 'shared'", where("cxx_runtime"), key)));
        if (!v.is_string())
            return std::unexpected(error(origin, std::format("{}.{} must be a string", where("cxx_runtime"), key)));
        const auto s = v.as_string();
        if (auto e = check(std::format("{}.{}", where("cxx_runtime"), key), s)) return std::unexpected(*e);
        if (key == "tests")       b.cxxRuntimeTests  = s;
        else if (key == "shared") b.cxxRuntimeShared = s;
        else                      b.cxxRuntime       = s;
    }
    return {};
}

std::expected<Manifest, ManifestError> parse_document(const t::Document& document,
                                                      const std::filesystem::path& origin,
                                                      LoadContext ctx) {
    const t::Document* doc = &document;

    // Closed-grammar guard: reject any array-of-tables whose dotted path
    // isn't explicitly allowlisted, BEFORE any section is read. See
    // find_disallowed_array_of_tables above.
    static constexpr std::string_view kAllowedArraysOfTables[] = {
        "build.flags",
        // A `sources` list whose every entry is a table (`[{ glob, accel }]`)
        // has the same Value shape as `[[build.sources]]`; the reader
        // type-checks every entry, so nothing is silently taken. The
        // conditional axis is allowlisted for the same reason: its reader
        // refuses a table entry with a message that says where it belongs,
        // which this guard's generic sentence would pre-empt.
        "build.sources",
        "target.*.build.sources",
        "features.*.flags",   // #253 — the middle segment is the feature name
        "target.*.build.flags",  // #258 — middle segment is the cfg predicate
        "runtime.requirements",
        "runtime.artifacts",
        // #615: `deploy = [{ from = "...", to = "..." }]`; `[test] files`
        // (design 2026-11-16 §5.2) in the same entry grammar.
        // `read_file_entries` type-checks every entry.
        "runtime.deploy",
        "test.files",
        "target.*.test.files",
        // #544: `deps = [{ linux = "..." }]` — every entry a per-platform
        // table — is the same Value shape as `[[xlings.deps]]`, and the guard
        // cannot tell the inline form from the doubled-bracket typo. The
        // reader below type-checks every entry, so nothing is silently
        // dropped on this path either way.
        "xlings.deps",
        // `requires = [{ layer = "...", visibility = "private" }]` (design
        // 2026-10-26 §6.3): an inline array whose entries are tables, the same
        // Value shape as `[[package.requires]]`; `read_requires` type-checks
        // every entry. Mixed arrays (strings and tables) never reach here.
        "package.requires",
        "target.*.requires",
        // `inputs = [{ file = "..." }, { from = [...], as = "..." }]` (SPEC-013
        // §2.5): the platform reader type-checks every entry.
        "platform.link.inputs",
        "target.*.link.inputs",
        // `carrier = [{ package, section, main, hosts }, ...]` (design
        // 2026-10-29 §4.5): the platform reader type-checks every entry.
        "platform.carrier",
        "target.*.carrier",
        // `[[platform.define]]`, `[[platform.provider]]`, `[[platform.system]]` and
        // `[[platform.payload]]` (SPEC-016 §2, §2.3, §3, §5): the platform reader
        // type-checks every entry.
        "platform.define",
        "platform.provider",
        "platform.system",
        "platform.payload",
    };
    if (auto badPath = find_disallowed_array_of_tables(doc->root(), "", kAllowedArraysOfTables)) {
        return std::unexpected(error(origin, std::format(
            "[[{}]] (array-of-tables) is not allowed for section '{}'; "
            "array-of-tables syntax is only supported for [[build.flags]], "
            "[[features.<name>.flags]], [[runtime.requirements]], "
            "[[runtime.artifacts]], [[runtime.deploy]], [[platform.link.inputs]], "
            "[[platform.carrier]], [[platform.define]], [[platform.provider]], [[platform.system]], "
            "[[platform.payload]], "
            "[[test.files]] and [xlings] deps entries",
            *badPath, *badPath)));
    }

    Manifest m;
    m.sourcePath = origin;

    // [package] — required unless [workspace] is present (virtual workspace).
    auto* pkg_t = doc->get_table("package");
    bool has_workspace = (doc->get_table("workspace") != nullptr);
    if (!pkg_t && !has_workspace && !ctx.workspaceLayer)
        return std::unexpected(error(origin, "missing required [package] section"));

    auto name = doc->get_string("package.name");
    if (!name && !has_workspace && !ctx.insideWorkspace && !ctx.workspaceLayer)
        return std::unexpected(error(origin, "missing required field 'package.name'"));
    if (name) m.package.name = *name;

    // 0.0.6+: explicit namespace field (xpkg V1 style).
    // If present, [package].name is the short name.
    // If absent, compat.cppm::resolve_package_name infers from dotted name.
    if (auto v = doc->get_string("package.namespace")) m.package.namespace_ = *v;

    auto version = doc->get_string("package.version");
    if (!version && !has_workspace && !ctx.insideWorkspace && !ctx.workspaceLayer)
        return std::unexpected(error(origin, "missing required field 'package.version'"));
    if (version) m.package.version = *version;

    if (auto v = doc->get_string("package.description")) m.package.description = *v;
    if (auto v = doc->get_string("package.license"))     m.package.license     = *v;
    if (auto v = doc->get_string_array("package.license_files")) m.package.licenseFiles = *v;
    if (auto* pt = doc->get_table("package"); pt && pt->contains("agent_skill_doc")) {
        auto stated = read_agent_skill_doc(pt->at("agent_skill_doc"));
        if (!stated) return std::unexpected(error(origin, std::format("[package] agent_skill_doc: {}", stated.error())));
        m.package.agentSkillDoc = std::move(stated->first);
        m.package.agentSkillDocLines = stated->second;
    }
    if (auto v = doc->get_string("package.repo"))        m.package.repo        = *v;
    if (auto v = doc->get_string_array("package.authors")) m.package.authors  = *v;
    if (auto v = doc->get_string_array("package.platforms")) m.package.platforms = *v;
    if (auto v = doc->get_string_array("package.accelerators"))
        m.package.accelerators = *v;

    // [package].standard (M5.0 new home)
    std::string stated;
    if (auto v = doc->get_string("package.standard")) {
        stated = *v;
    } else if (auto n = doc->get_int("package.standard")) {
        // `standard = 26` — WRITTEN BY USERS AND SILENTLY IGNORED UNTIL NOW.
        //
        // The key is documented as a string, `get_string` returns nothing for a
        // bare integer, and the project compiled at the default with no
        // diagnostic. Measured on the released engine: `standard = 26` produced
        // `-std=c++23`. Issue #527 writes it that way in three of its examples,
        // so a reader following the issue got a build that ignored the line
        // they were told to add.
        //
        // Accepted rather than refused because the mapping is unambiguous and
        // the intent is not in question; an integer that is not a standard
        // level still goes through `normalize_cpp_standard` below and is
        // refused there, with that function's list of accepted spellings.
        stated = std::format("c++{}", *n);
    }

    // [language] (M5.0: deprecated, kept for backward compat — drop in M6)
    // Reads to old fields AND mirrors to new package.standard if [package].standard not set.
    bool had_language_section = (doc->get_table("language") != nullptr);
    if (auto v = doc->get_string("language.standard")) {
        m.language.standard = *v;
        // mirror to new home only if [package].standard wasn't explicitly set
        if (stated.empty()) m.package.standard = *v;
        m.package.standardDeclared = true;
    } else {
        m.language.standard = m.package.standard;   // keep old field consistent with new
    }
    if (auto v = doc->get_bool("language.modules"))      m.language.modules    = *v;
    if (auto v = doc->get_bool("language.import_std"))   m.language.importStd = *v;

    // Validation on the unified standard. Store the canonical spelling so all
    // downstream build surfaces consume one active value.
    auto stdCfg = normalize_cpp_standard(m.package.standard);
    if (!stdCfg) return std::unexpected(error(origin, stdCfg.error()));
    m.cppStandard = *stdCfg;
    m.package.standard = m.cppStandard.canonical;
    m.language.standard = m.cppStandard.canonical;
    if (!stated.empty())
        if (auto own = state_standard(m, stated); !own) return std::unexpected(error(origin, own.error()));
    if (had_language_section && !m.language.modules) {
        return std::unexpected(error(origin,
            "language.modules must be true (mcpp is modules-only)"));
    }

    // [build].sources (M5.0 new home) + [modules].sources (deprecated, compat)
    //
    // `sourcesDeclared` records PRESENCE, not content: `sources = []` has to
    // mean "compile nothing", and only the key's existence can say that (see
    // BuildConfig::sourcesDeclared). Set from either spelling, because the
    // legacy one has to be able to express it too.
    // A mixed list: plain globs, and tables that carry a constraint. Read
    // element by element rather than through get_string_array, which answers
    // "not a string array" for a list with one table in it -- and then the
    // key would count as absent, the default glob would apply, and the
    // constrained entry would vanish without a word.
    if (auto* sv = doc->get("build.sources")) {
        if (!sv->is_array()) {
            return std::unexpected(error(origin,
                "[build].sources must be an array of globs and/or inline tables "
                "({ glob = \"...\", accel = \"...\" })"));
        }
        for (auto& ev : sv->as_array()) {
            if (ev.is_string()) { m.buildConfig.sources.push_back(ev.as_string()); continue; }
            if (!ev.is_table()) {
                return std::unexpected(error(origin,
                    "[build].sources entries must be strings or inline tables "
                    "with a `glob` key"));
            }
            mcpp::manifest::BuildConfig::SourceConstraint sc;
            for (auto& [k, v] : ev.as_table()) {
                bool ok = false;
                if      (k == "glob")  { ok = v.is_string(); if (ok) sc.glob  = v.as_string(); }
                else if (k == "accel") { ok = v.is_string(); if (ok) sc.accel = v.as_string(); }
                if (!ok) {
                    return std::unexpected(error(origin, std::format(
                        "[build].sources: invalid key '{}' in a table entry "
                        "(expected glob = \"...\" and optionally accel = \"...\")", k)));
                }
            }
            if (sc.glob.empty()) {
                return std::unexpected(error(origin,
                    "[build].sources: a table entry is missing its `glob` key"));
            }
            if (sc.glob.starts_with("!")) {
                return std::unexpected(error(origin, std::format(
                    "[build].sources: a constrained entry cannot be an exclusion "
                    "('{}'); write the exclusion as a plain string", sc.glob)));
            }
            m.buildConfig.sources.push_back(sc.glob);
            if (!sc.accel.empty())
                m.buildConfig.sourceConstraints.push_back(std::move(sc));
        }
        m.buildConfig.sourcesDeclared = true;
    }
    if (auto v = doc->get_string_array("modules.sources")) {
        m.modules.sources = *v;
        // If [build].sources wasn't set, mirror legacy field into new field.
        if (!m.buildConfig.sourcesDeclared) {
            m.buildConfig.sources = *v;
            m.buildConfig.sourcesDeclared = true;
        }
    }
    // Mirror new → legacy so existing code reading manifest.modules.sources keeps working.
    if (m.modules.sources.empty()) m.modules.sources = m.buildConfig.sources;

    if (auto v = doc->get_string_array("modules.exports")) m.modules.exports_ = *v;
    if (auto v = doc->get_bool("modules.strict"))          m.modules.strict   = *v;

    // The inheritable keys of [build] -- include_dirs (M5.0),
    // include_dirs_after (#249, searched after system dirs), private_include_dirs
    // (of `include_dirs`, the ones a consumer must NOT receive; see
    // BuildInputs::privateIncludeDirs), the flags, c_standard, target,
    // cxx_runtime, dependency_linkage and the deployment targets -- read by the
    // reader `[workspace.build]` uses (mcpp#1091).
    if (auto r = read_inheritable_build(*doc, "build", m.buildConfig, origin); !r)
        return std::unexpected(r.error());

    // [targets.*] — M5.0: now optional. If absent, defer to auto-inference (in load()).
    // [profile.<name>] — bundled build settings.
    if (auto* profile_table = doc->get_table("profile");
        profile_table && !profile_table->empty()) {
        // The keys a profile has. One outside them was dropped without a word
        // (`opt_level = 3` in an example read as no key, the profile's `opt`
        // its default).
        static constexpr std::string_view kProfileKeys[] = {
            "opt", "debug", "lto", "strip", "ndebug", "trim_paths", "bmi_cutoff", "split_debuginfo",
            "dependency_linkage", "dependency_debug", "cflags", "cxxflags", "ldflags", "dialect_cxxflags",
        };
        for (auto& [pname, pval] : *profile_table) {
            if (!pval.is_table()) continue;
            auto& tt = pval.as_table();
            for (auto const& [key, _] : tt)
                if (std::ranges::find(kProfileKeys, key) == std::end(kProfileKeys)) {
                    std::string supported;
                    for (auto k : kProfileKeys) supported += std::format("{}{}", supported.empty() ? "" : ", ", k);
                    m.schemaWarnings.push_back(std::format(
                        "[profile.{}] has unsupported key '{}' (ignored). Supported keys: {}.",
                        pname, key, supported));
                }
            Profile pr;
            if (auto it = tt.find("opt"); it != tt.end()) {
                if      (it->second.is_string()) pr.optLevel = it->second.as_string();
                else if (it->second.is_int())    pr.optLevel = std::to_string(it->second.as_int());
                pr.optDeclared = it->second.is_string() || it->second.is_int();
            }
            if (auto it = tt.find("debug"); it != tt.end() && it->second.is_bool()) {
                pr.debug = it->second.as_bool();
                pr.debugDeclared = true;
            } else if (it != tt.end() && it->second.is_string()) {
                pr.debugWritten = it->second.as_string();
                pr.debug = pr.debugLines = pr.debugWritten == "lines";
                pr.debugDeclared = true;
            }
            if (auto it = tt.find("lto"); it != tt.end() && it->second.is_bool()) {
                pr.lto = it->second.as_bool();
                pr.ltoDeclared = true;
            }
            if (auto it = tt.find("strip"); it != tt.end() && it->second.is_bool()) {
                pr.strip = it->second.as_bool();
                pr.stripDeclared = true;
            }
            if (auto it = tt.find("ndebug"); it != tt.end() && it->second.is_bool()) {
                pr.ndebug = it->second.as_bool();
                pr.ndebugDeclared = true;
            }
            if (auto it = tt.find("trim_paths"); it != tt.end() && it->second.is_bool()) {
                pr.trimPaths = it->second.as_bool();
                pr.trimPathsDeclared = true;
            }
            if (auto it = tt.find("bmi_cutoff"); it != tt.end() && it->second.is_string()) {
                pr.bmiCutoff = it->second.as_string();
                pr.bmiCutoffDeclared = true;
            }
            if (auto it = tt.find("split_debuginfo"); it != tt.end() && it->second.is_string()) {
                pr.splitDebuginfo = it->second.as_string();
                pr.splitDebuginfoDeclared = true;
            }
            auto read_list = [&](const char* key, std::vector<std::string>& out) {
                if (auto it = tt.find(key); it != tt.end() && it->second.is_array())
                    for (auto& v : it->second.as_array())
                        if (v.is_string()) out.push_back(v.as_string());
            };
            if (auto it = tt.find("dependency_linkage");
                it != tt.end() && it->second.is_string()) {
                pr.dependencyLinkage = it->second.as_string();
                pr.dependencyLinkageDeclared = true;
            }
            if (auto it = tt.find("dependency_debug"); it != tt.end() && it->second.is_bool()) {
                pr.dependencyDebug = it->second.as_bool() ? "true" : "false";
                pr.dependencyDebugDeclared = true;
            } else if (it != tt.end() && it->second.is_string()) {
                pr.dependencyDebug = it->second.as_string();
                pr.dependencyDebugDeclared = true;
            }
            read_list("cflags",   pr.cflags);
            read_list("cxxflags", pr.cxxflags);
            read_list("ldflags",  pr.ldflags);
            read_list("dialect_cxxflags", pr.dialectCxxflags);
            m.profiles[pname] = pr;
        }
    }

    // [features] — feature name → implied features. "default" lists the
    // default-active set. Two accepted shapes (Feature System v2):
    //   array form (shorthand):  name = ["implied", ...]
    //   table form (full):       name = { implies = [...], defines = [...] }
    // The table form lets a feature contribute package-owned defines (Stage 1);
    // `requires`/`provides`/`deps` keys are reserved for later stages.
    if (auto* features_table = doc->get_table("features");
        features_table && !features_table->empty()) {
        auto read_str_array = [](const auto& tbl, std::string_view key,
                                 std::vector<std::string>& out) {
            if (auto it = tbl.find(std::string(key));
                it != tbl.end() && it->second.is_array())
                for (auto& v : it->second.as_array())
                    if (v.is_string()) out.push_back(v.as_string());
        };
        for (auto& [fname, fval] : *features_table) {
            std::vector<std::string> implied;
            std::vector<std::string> forwardTokens;
            if (fval.is_array()) {
                for (auto& v : fval.as_array())
                    if (v.is_string()) implied.push_back(v.as_string());
            } else if (fval.is_table()) {
                auto& ft = fval.as_table();
                read_str_array(ft, "implies", implied);
                // #243: a feature may forward features to its dependencies
                // (Cargo `dep/feat`). Two equivalent spellings, one data model:
                // `dep/feat` tokens mixed into `implies` (Cargo parity), or a
                // dedicated self-documenting `forward = ["dep/feat", ...]` key.
                read_str_array(ft, "forward", forwardTokens);
                std::vector<std::string> defs;
                read_str_array(ft, "defines", defs);
                if (!defs.empty()) m.buildConfig.featureDefines[fname] = std::move(defs);
                // Feature-gated source globs — same semantics as the index
                // descriptor's `sources` key (one data model, two grammars):
                // listed globs leave the default build and compile only when
                // the feature is active.
                std::vector<std::string> fsrcs;
                read_str_array(ft, "sources", fsrcs);
                if (!fsrcs.empty()) m.buildConfig.featureSources[fname] = std::move(fsrcs);
                // The package's include directories while the feature is active
                // (design 2026-12-21 D7): the `include_dirs` of `[build]`, joined to
                // the package's own when the feature is.
                std::vector<std::string> fincs;
                read_str_array(ft, "include_dirs", fincs);
                if (!fincs.empty()) m.buildConfig.featureIncludeDirs[fname] = std::move(fincs);
                std::vector<std::string> reqs, provs;
                read_str_array(ft, "requires", reqs);
                read_str_array(ft, "provides", provs);
                if (!reqs.empty())  m.featureRequires[fname] = std::move(reqs);
                if (auto dit = ft.find("description"); dit != ft.end()) {
                    if (!dit->second.is_string())
                        return std::unexpected(error(origin, std::format(
                            "features.{}.description must be a string", fname)));
                    m.featureDescriptions[fname] = dit->second.as_string();
                }
                // `requires_abi = { threads = true, exceptions = true }`:
                // this feature needs the artefact's ABI switch(es) on. See
                // Manifest::featureRequiresAbiThreads /
                // Manifest::featureRequiresAbiExceptions.
                if (auto rait = ft.find("requires_abi"); rait != ft.end()) {
                    if (!rait->second.is_table())
                        return std::unexpected(error(origin, std::format(
                            "features.{}.requires_abi must be a table such as "
                            "`{{ threads = true }}`", fname)));
                    for (auto& [ak, av] : rait->second.as_table()) {
                        if ((ak != "threads" && ak != "exceptions") || !av.is_bool())
                            return std::unexpected(error(origin, std::format(
                                "features.{}.requires_abi.{}: the members are "
                                "`threads`, `exceptions`, booleans", fname, ak)));
                        if (ak == "threads") m.featureRequiresAbiThreads[fname] = av.as_bool();
                        else m.featureRequiresAbiExceptions[fname] = av.as_bool();
                    }
                }
                if (!provs.empty()) m.featureProvides[fname] = std::move(provs);
                // The device extensions this feature's rule compiles. Normalised
                // the same way `module_extensions` is, so `comp` and `.comp` are
                // one entry and a consumer cannot be surprised by a missing dot.
                std::vector<std::string> devExts;
                read_str_array(ft, "device_extensions", devExts);
                if (!devExts.empty()) {
                    for (auto& e : devExts) e = mcpp::normalize_extension(e);
                    std::erase(devExts, std::string{});
                    if (!devExts.empty())
                        m.featureDeviceExtensions[fname] = std::move(devExts);
                }
                // The host tools this feature makes available (mcpp#709). Which
                // targets exist is known only after target inference, so the
                // names are checked in `load`, where the list is complete.
                {
                    std::vector<std::string> tools;
                    read_str_array(ft, "tools", tools);
                    if (!tools.empty()) m.featureTools[fname] = std::move(tools);
                }
                // The module a consumer's build program imports for this rule.
                if (auto it = ft.find("rule_module");
                    it != ft.end() && it->second.is_string())
                    m.featureRuleModule[fname] = it->second.as_string();
                // The two halves of "this feature is a build rule" must arrive
                // together. One without the other is a declaration nothing can
                // act on, and the failure would otherwise land in a consumer's
                // build rather than in the package that wrote it.
                {
                    const bool hasExts = m.featureDeviceExtensions.contains(fname);
                    const bool hasMod  = m.featureRuleModule.contains(fname);
                    if (hasExts != hasMod) {
                        return std::unexpected(error(origin, std::format(
                            "[features].{} declares `{}` without `{}`. A build rule states "
                            "both:\n"
                            "       `device_extensions` is what it compiles, `rule_module` is "
                            "how a\n"
                            "       consumer's build program reaches it.",
                            fname,
                            hasExts ? "device_extensions" : "rule_module",
                            hasExts ? "rule_module" : "device_extensions")));
                    }
                }
                // #253: per-feature per-glob compile flags — same entry grammar
                // as [build].flags (shared parse_glob_flags_value), gated by
                // this feature and folded in AFTER base globFlags at activation
                // so feature rules win via "last flag wins". Both spellings
                // reach here: the inline array and [[features.X.flags]] AOT
                // (allowlisted via the features.*.flags pattern, mirroring
                // #227's build.flags decision — libs/toml builds one shape).
                if (auto it = ft.find(std::string("flags")); it != ft.end()) {
                    if (auto err = parse_glob_flags_value(
                            it->second,
                            std::format("[features].{}.flags", fname),
                            m.buildConfig.featureFlags[fname])) {
                        return std::unexpected(error(origin, *err));
                    }
                }
            }
            // #243: split `dep/feat` tokens out of `implies` into featureForwards
            // (raw depKey shares the `dependencies`/`featureDeps` keyspace); the
            // dedicated `forward` key is always forwards. Plain names stay implies.
            std::vector<std::string> localImplies;
            for (auto& tok : implied) {
                if (auto fwd = mcpp::pm::split_feature_forward_token(tok))
                    m.featureForwards[fname].push_back(std::move(*fwd));
                else
                    localImplies.push_back(std::move(tok));
            }
            // A `forward` token that names no dependency feature was dropped
            // without a word: the feature built, and the dependency's feature
            // stayed off.
            for (auto& tok : forwardTokens) {
                auto fwd = mcpp::pm::split_feature_forward_token(tok);
                if (!fwd)
                    return std::unexpected(error(origin, std::format(
                        "features.{}.forward: '{}' is not `<dependency>/<feature>`; a feature "
                        "of this package is named in `implies`", fname, tok)));
                m.featureForwards[fname].push_back(std::move(*fwd));
            }
            m.featuresMap[fname] = std::move(localImplies);

            // #540: the table form is the ONE structured manifest section that
            // had no schema check, so `include_dirs` written inside a feature
            // built successfully with zero diagnostics — while the identical
            // misplacement in `[build]` or `[target.<pred>.build]` is reported.
            //
            // MUST stay in sync with the reads above. Warning, not error, and
            // root-manifest-only in effect (prepare surfaces schemaWarnings for
            // the root before any dependency manifest is loaded), so a package
            // may adopt a future key before its consumers upgrade — the same
            // property #515 measured for `[build] private_include_dirs`.
            if (fval.is_table()) {
                static constexpr std::string_view kKnownFeatureKeys[] = {
                    "defines", "flags", "forward", "implies", "include_dirs", "provides",
                    "requires", "requires_abi", "sources",
                    // THE TWO RULE-PACKAGE KEYS, WHICH THIS PARSER READS ABOUT
                    // FORTY LINES ABOVE AND THEN REPORTED AS UNSUPPORTED.
                    //
                    // `device_extensions` and `rule_module` are parsed into
                    // `featureDeviceExtensions` and `featureRuleModule`, and
                    // read by prepare when a consumer activates the feature --
                    // they are the whole reason a new device language costs no
                    // engine release. Leaving them off this list made every
                    // ordinary load of such a package print "unsupported key
                    // (ignored)" for a key it had just used, which is worse
                    // than a wrong message: it tells a package author to delete
                    // the two lines that make their rule work.
                    //
                    // It went unnoticed because the host-module path a rule
                    // package is normally loaded through does not print schema
                    // warnings. An ORDINARY build of the same package does --
                    // and `tools = [...]` made ordinary builds of rule packages
                    // routine.
                    "device_extensions", "rule_module",
                    // mcpp#709: the host tools a feature makes available.
                    "tools",
                    // mcpp#992: one line for a reader of the package's features.
                    "description",
                };
                for (auto& [fkey, fignored] : fval.as_table()) {
                    (void)fignored;
                    if (std::ranges::find(kKnownFeatureKeys, fkey)
                        != std::end(kKnownFeatureKeys)) continue;
                    // `deps` is named apart because it is RESERVED rather than
                    // wrong: the comment above this block has promised it since
                    // Feature System v2 and nothing reads it yet. Saying
                    // "unsupported" would deny a documented plan; saying nothing
                    // is what let it look implemented.
                    if (fkey == "deps") {
                        // THE SPELLING NAMED HERE HAS TO EXIST. The first
                        // draft of this message offered `optional = true`,
                        // which mcpp has never had — a diagnostic that sends
                        // its reader to a key the parser does not know is the
                        // same defect as the warnings this release removes,
                        // just one layer out. `[feature-deps.<name>]` is the
                        // documented mechanism (docs/05 §2.8.2).
                        m.schemaWarnings.push_back(std::format(
                            "[features].{}.deps is reserved for a later stage "
                            "and is not read yet (ignored). To pull in a "
                            "dependency when this feature is active, declare it "
                            "under [feature-deps.{}].", fname, fname));
                        continue;
                    }
                    std::string supported;
                    for (auto k : kKnownFeatureKeys) {
                        if (!supported.empty()) supported += ", ";
                        supported += k;
                    }
                    m.schemaWarnings.push_back(std::format(
                        "[features].{} has unsupported key '{}' (ignored). "
                        "Supported keys: {}. A feature contributes build INPUTS "
                        "through `sources`, `defines` and `flags`; include "
                        "directories and compiler flags belong to [build] or to "
                        "a `flags` entry, not directly to the feature.",
                        fname, fkey, supported));
                }
            }
        }
    }

    // [package] provides — package-level capabilities (Feature System v2 S3).
    //
    // Two populations share this array, and only one of them is mcpp's. Names
    // under the reserved `mcpp:` prefix are target-side layers the engine
    // resolves and acts on, so they are a closed set and a misspelling is an
    // error here. Every other name belongs to the packages themselves — the
    // feature system matches `requires` against `provides` without the engine
    // having an opinion — so those pass through untouched.
    //
    // Validating the whole array instead would reject `freestanding-allocator`,
    // which already ships. Validating none of it is what shipped until now, and
    // its cost is that a single wrong letter in a layer name disables the
    // behaviour it was meant to select while the build still reports success.
    if (auto v = doc->get_string_array("package.provides")) {
        for (auto const& entry : *v)
            if (auto cap = mcpp::targetside::parse_capability(entry); !cap)
                m.unknownCapabilities.push_back(entry);
        m.provides = *v;
    }
    // [package] requires — validated exactly like `provides`: names under the
    // reserved prefix are a closed set, everything else passes through.
    if (auto* rv = doc->get("package.requires")) {
        if (auto r = read_requires(*rv, "[package]", m.requires_, m.privateRequires); !r)
            return std::unexpected(error(origin, r.error()));
        for (auto const& entry : m.requires_)
            if (auto cap = mcpp::targetside::parse_capability(entry); !cap)
                m.unknownCapabilities.push_back(entry);
    }
    // [package] observes -- see Manifest::observes. A layer name alone, and only a
    // layer whose facts a build program is given: an entry that cannot be read is
    // refused rather than read as nothing, which would be indistinguishable from
    // a layer nothing provides.
    if (doc->get("package.observes")) {
        auto v = doc->get_string_array("package.observes");
        if (!v)
            return std::unexpected(error(origin,
                "[package] observes must be an array of layer names such as [\"mcpp:kernel-abi\"]"));
        for (auto const& entry : *v) {
            auto cap = mcpp::targetside::parse_capability(entry);
            if (!cap) return std::unexpected(error(origin, std::format("[package] observes: {}", cap.error())));
            if (!*cap || (*cap)->layer != mcpp::targetside::CapLayer::KernelAbi || !(*cap)->interfaceName.empty())
                return std::unexpected(error(origin, std::format(
                    "[package] observes: `{}` is not a layer a build program is told of.\n"
                    "       The one it is told of is `mcpp:kernel-abi` (no `=<implementation>`: "
                    "observing requires nothing).", entry)));
        }
        m.observes = *v;
    }
    // [package] requires_abi -- see Manifest::requiresAbiThreads /
    // Manifest::requiresAbiExceptions.
    if (auto* ra = doc->get("package.requires_abi")) {
        if (!ra->is_table())
            return std::unexpected(error(origin,
                "[package] requires_abi must be a table such as `{ threads = true }`"));
        for (auto& [ak, av] : ra->as_table()) {
            if ((ak != "threads" && ak != "exceptions") || !av.is_bool())
                return std::unexpected(error(origin, std::format(
                    "[package] requires_abi.{}: the members are `threads`, "
                    "`exceptions`, booleans", ak)));
            if (ak == "threads") m.requiresAbiThreads = av.as_bool();
            else m.requiresAbiExceptions = av.as_bool();
        }
    }
    // [c-abi] — the C environment a `mcpp:c-abi=<impl>` provider presents
    // (design 2026-09-18 §3.2). A TOP-LEVEL table, not `[package.c-abi]`: it
    // is a declaration about the target side on a par with `[build]`, not a
    // package-identity field.
    //
    // ONLY THE PACKAGE THAT PROVIDES THE LAYER MAY DECLARE IT (§3.2, gap #3
    // of the design's self-review, §12). A package writing this block without
    // `provides = ["mcpp:c-abi=<impl>"]` is stating a fact about a layer it
    // does not supply, which is always wrong rather than merely unusual, so
    // it is a hard parse error rather than a warning — the same severity as
    // every other internal inconsistency this function refuses.
    //
    // `presents`, `data-model` and `wchar` carry no default: each is checked
    // for presence separately so a declaration that forgets one names that
    // key rather than silently taking a value nobody wrote. `builtins`
    // alone defaults to `platform` — see `CAbiDecl`.
    // Hoisted out of the block below because BOTH `[c-abi]` and
    // `[c-abi-absent]` gate on it, and two copies of one predicate is one
    // edit away from two different rules.
    const bool providesCAbi = std::ranges::any_of(m.provides, [](auto const& e) {
        auto cap = mcpp::targetside::parse_capability(e);
        return cap && *cap && (*cap)->layer == mcpp::targetside::CapLayer::CAbi;
    });
    if (auto* ct = doc->get_table("c-abi")) {
        if (!providesCAbi)
            return std::unexpected(error(origin,
                "[c-abi] is declared, and [package] provides does not list "
                "`mcpp:c-abi=<impl>`.\n"
                "       Only the package that supplies the C library may state "
                "the environment it presents — this package is stating a fact "
                "about a layer it does not provide.\n"
                "       Add `mcpp:c-abi=<name>` to [package] provides, or "
                "remove [c-abi]."));

        mcpp::targetside::CAbiDecl decl;
        decl.declared = true;
        static constexpr std::string_view kKnownCAbiKeys[] = {
            "builtins", "data-model", "presents", "wchar",
        };
        for (auto& [key, _] : *ct) {
            if (std::ranges::find(kKnownCAbiKeys, key) == std::end(kKnownCAbiKeys))
                return std::unexpected(error(origin, std::format(
                    "[c-abi] has no member '{}'; the members are: builtins, "
                    "data-model, presents, wchar{}", key,
                    key == "absent"
                        ? "\n       The facilities a C library does not supply "
                          "are written in a top-level [c-abi-absent] table, "
                          "not inside this one."
                        : "")));
        }
        if (auto pit = ct->find("presents"); pit != ct->end()) {
            if (!pit->second.is_string())
                return std::unexpected(error(origin,
                    "[c-abi].presents must be a string: \"posix\", \"windows\" "
                    "or \"none\""));
            auto parsed = mcpp::targetside::parse_c_abi_presents(pit->second.as_string());
            if (!parsed)
                return std::unexpected(error(origin, std::format(
                    "[c-abi].presents = \"{}\" names no known environment "
                    "identity. The values are: posix, windows, none",
                    pit->second.as_string())));
            decl.presents = *parsed;
            decl.hasPresents = true;
        } else {
            return std::unexpected(error(origin,
                "[c-abi] is missing `presents`. A declared block states all "
                "three: `presents`, `data-model`, `wchar` — an absent key is "
                "not the same statement as any of its values."));
        }
        if (auto dit = ct->find("data-model"); dit != ct->end()) {
            if (!dit->second.is_string())
                return std::unexpected(error(origin,
                    "[c-abi].data-model must be a string: \"arch-default\", "
                    "\"lp64\", \"llp64\" or \"ilp32\""));
            auto parsed = mcpp::targetside::parse_c_abi_data_model(dit->second.as_string());
            if (!parsed)
                return std::unexpected(error(origin, std::format(
                    "[c-abi].data-model = \"{}\" names no known data model. "
                    "The values are: arch-default, lp64, llp64, ilp32",
                    dit->second.as_string())));
            decl.dataModel = *parsed;
            decl.hasDataModel = true;
        } else {
            return std::unexpected(error(origin,
                "[c-abi] is missing `data-model`. A declared block states all "
                "three: `presents`, `data-model`, `wchar`."));
        }
        if (auto wit = ct->find("wchar"); wit != ct->end()) {
            if (!wit->second.is_int()
                || (wit->second.as_int() != 16 && wit->second.as_int() != 32))
                return std::unexpected(error(origin,
                    "[c-abi].wchar must be the integer 16 or 32"));
            decl.wcharBits = static_cast<int>(wit->second.as_int());
            decl.hasWchar = true;
        } else {
            return std::unexpected(error(origin,
                "[c-abi] is missing `wchar`. A declared block states all "
                "three: `presents`, `data-model`, `wchar`."));
        }
        if (auto bit = ct->find("builtins"); bit != ct->end()) {
            if (!bit->second.is_string())
                return std::unexpected(error(origin,
                    "[c-abi].builtins must be a string: \"iso\" or \"platform\""));
            auto parsed = mcpp::targetside::parse_c_abi_builtins(bit->second.as_string());
            if (!parsed)
                return std::unexpected(error(origin, std::format(
                    "[c-abi].builtins = \"{}\" names no known policy. The "
                    "values are: iso, platform", bit->second.as_string())));
            decl.builtins = *parsed;
        }
        m.cAbiDecl = decl;
    }
    // [c-abi-absent] — read AFTER [c-abi] so that a manifest carrying both
    // lands its absences on the same declaration, and INDEPENDENTLY of it so
    // that a C library may state what it does not supply without also
    // restating an environment identity that is already its target's default.
    // In the second case the `CAbiDecl` this creates has `declared = false`:
    // there is nothing here for `cenv::realise` to realise, and the guard in
    // `prepare` that calls it tests that flag rather than the optional.
    //
    // The provider gate is the one [c-abi] applies, for the reason [c-abi]
    // applies it: a package that does not supply the C library is stating a
    // fact about a layer it does not have.
    // `get` rather than `get_table`: a non-table `c-abi-absent = "x"` must
    // reach `parse_c_abi_absent` and be refused by name, and `get_table`
    // answers nullptr for it — indistinguishable from not writing it at all.
    if (auto* av = doc->get("c-abi-absent")) {
        if (!providesCAbi)
            return std::unexpected(error(origin,
                "[c-abi-absent] is declared, and [package] provides does not "
                "list `mcpp:c-abi=<impl>`.\n"
                "       Only the package that supplies the C library may state "
                "which facilities it does not supply — this package is stating "
                "a fact about a layer it does not provide.\n"
                "       Add `mcpp:c-abi=<name>` to [package] provides, or "
                "remove [c-abi-absent]."));
        mcpp::targetside::CAbiDecl decl = m.cAbiDecl.value_or(
            mcpp::targetside::CAbiDecl{});
        if (auto why = parse_c_abi_absent(*av, decl.absent))
            return std::unexpected(error(origin, *why));
        m.cAbiDecl = decl;
    }
    // [kernel-abi] — which interfaces of that layer a package provides or
    // requires (design 2026-09-20 §5.5). A TOP-LEVEL table for the same
    // reason `[c-abi]` is one.
    //
    // THE ENGINE LEARNS NO INTERFACE NAME HERE. Both lists are opaque
    // strings; the only operation performed on them is a set difference at
    // dependency resolution, so a specification may add an interface without
    // a release of this engine. That is the same discipline
    // `mcpp.toolchain.cenv` follows for the request-to-flags table: generic
    // knowledge, no product names.
    //
    // `provides-interfaces` may be stated only by a package that provides the
    // layer — a package that does not supply it is stating a fact about
    // something it does not have, exactly as with `[c-abi]`.
    // `requires-interfaces` has no such restriction: it is a statement about
    // the package making it, and every consumer is entitled to make it.
    if (auto* kt = doc->get_table("kernel-abi")) {
        static constexpr std::string_view kKnownKernelAbiKeys[] = {
            "provides-interfaces", "requires-interfaces",
        };
        for (auto& [key, _] : *kt) {
            if (std::ranges::find(kKnownKernelAbiKeys, key)
                == std::end(kKnownKernelAbiKeys))
                return std::unexpected(error(origin, std::format(
                    "[kernel-abi] has no member '{}'; the members are: "
                    "provides-interfaces, requires-interfaces", key)));
        }
        if (auto v = doc->get_string_array("kernel-abi.provides-interfaces")) {
            bool providesKernelAbi = std::ranges::any_of(m.provides, [](auto const& e) {
                auto cap = mcpp::targetside::parse_capability(e);
                return cap && *cap
                    && (*cap)->layer == mcpp::targetside::CapLayer::KernelAbi;
            });
            if (!providesKernelAbi)
                return std::unexpected(error(origin,
                    "[kernel-abi] provides-interfaces is declared, and "
                    "[package] provides does not list "
                    "`mcpp:kernel-abi=<impl>`.\n"
                    "       Only the package that supplies the layer may state "
                    "which of its interfaces are present — this package is "
                    "stating a fact about a layer it does not provide.\n"
                    "       Add `mcpp:kernel-abi=<name>` to [package] provides, "
                    "or state `requires-interfaces` instead, which is what a "
                    "consumer says."));
            m.kernelAbiProvidesInterfaces = *v;
        }
        if (auto v = doc->get_string_array("kernel-abi.requires-interfaces"))
            m.kernelAbiRequiresInterfaces = *v;
    }

    // [package] c-environment = "platform" — see Manifest::cEnvironment.
    if (auto v = doc->get_string("package.c-environment")) {
        if (*v != "platform")
            return std::unexpected(error(origin, std::format(
                "[package] c-environment = \"{}\" names no known override. "
                "The only value is \"platform\" — this package's own units "
                "compile in the triple's default environment regardless of "
                "what the graph's C library declares.", *v)));
        m.cEnvironment = *v;
    }
    // `c-environment = "platform"` is INFERRED, not merely allowed, for any
    // package that PROVIDES `mcpp:kernel-abi=<impl>` — design revision from
    // the openkal-musl spike (openkal-windows called Win32 with a
    // POSIX-substituted `wchar_t` width and silently misread its own UTF-16
    // return values). A `kernel-abi` provider is BY DEFINITION the boundary
    // where the platform's own interfaces are called; its whole job is to
    // speak the platform's ABI, so it can never be the package that wants
    // the graph's presented [c-abi] environment instead of the triple's own.
    // Making this the DEFAULT rather than a manifest key every kernel-abi
    // package must remember means every already-released implementation
    // (openkal-windows, -macos, -linux, and whatever comes next) gets the
    // boundary right with no new release and no coordinated version bump,
    // and the failure class becomes unrepresentable rather than merely
    // documented.
    //
    // The explicit key above still wins: this only fills `cEnvironment` when
    // nothing was written, so a kernel-abi package that, after all, needs
    // the presented environment can still say so — there is just no way to
    // say "not platform" today, because `"platform"` is the only value this
    // key accepts (see the parse error above). Precedence is written down
    // here and in docs/22 so it is discovered by reading, not by surprise.
    if (m.cEnvironment.empty()) {
        bool providesKernelAbi = std::ranges::any_of(m.provides, [](auto const& e) {
            auto cap = mcpp::targetside::parse_capability(e);
            return cap && *cap
                && (*cap)->layer == mcpp::targetside::CapLayer::KernelAbi;
        });
        if (providesKernelAbi) m.cEnvironment = "platform";
    }
    // [package] exclusive — capabilities this package claims sole provision of.
    //
    // Not validated against the reserved prefix: exclusivity is a property of
    // the package's own symbols, and the capabilities it applies to are the
    // feature system's open vocabulary. What IS checked is that each entry is
    // something this package actually provides — an entry naming a capability
    // the package does not supply cannot be enforced and is almost certainly a
    // typo, so it is reported rather than ignored.
    if (auto v = doc->get_string_array("package.exclusive")) {
        for (auto const& entry : *v) {
            bool supplied = std::ranges::find(m.provides, entry) != m.provides.end();
            for (auto const& [_, provs] : m.featureProvides)
                if (!supplied)
                    supplied = std::ranges::find(provs, entry) != provs.end();
            if (!supplied)
                m.schemaWarnings.push_back(std::format(
                    "[package] exclusive names '{}', which this package does not "
                    "provide. Exclusivity is a claim about this package's own "
                    "symbols, so it can only apply to a capability listed in "
                    "`provides` (or in a feature's `provides`).", entry));
        }
        m.exclusive = *v;
    }
    // std-module / std-compat-module / std-module-flags.
    //
    // THEY BELONG UNDER `[build]`, AND `[package]` IS THE OLDER SPELLING.
    // The module source is one of this package's translation units in every way
    // that matters: it is compiled with the package's include directories and
    // its definitions, and it is a `.cppm` file like any other. Keeping it in
    // `[package]` cost the one thing that placement decides — `[build]` is
    // conditional and `[package]` is not, so a package supporting several C
    // libraries could not vary the flags its std module needs. `-D_GNU_SOURCE`
    // is right for musl and glibc and wrong for picolibc, and there was no
    // spelling for that.
    //
    // Read `[package]` first so `[build]` wins, and so a manifest carrying both
    // during the transition behaves the way its author would expect.
    if (auto v = doc->get_string("package.std-module")) m.stdModule = *v;
    if (auto v = doc->get_string("package.std-compat-module"))
        m.stdCompatModule = *v;
    if (auto v = doc->get_string_array("package.std-module-flags"))
        m.buildConfig.stdModuleFlags = *v;
    if (auto v = doc->get_string("build.std-module")) m.stdModule = *v;
    if (auto v = doc->get_string("build.std-compat-module"))
        m.stdCompatModule = *v;
    if (auto v = doc->get_string_array("build.std-module-flags"))
        m.buildConfig.stdModuleFlags = *v;

    // [package.metadata] (#647 E1): kept verbatim for the graph document.
    if (auto* meta = doc->get_table("package.metadata"))
        m.packageMetadataJson = toml_table_to_json(*meta);

    // [distribution] (SPEC-014 §4.9): written by `mcpp pack` into a library package.
    if (auto* stated = doc->get_table("distribution")) {
        auto read = read_distribution(*stated);
        if (!read) return std::unexpected(error(origin, read.error()));
        m.distribution = std::move(*read);
    }

    // Surface unsupported [package] keys the way [build] does (#649 X4): a
    // warning for the root manifest, an error under --strict, and nothing for
    // a dependency's manifest, whose schema warnings are not surfaced (a
    // package may adopt a key before its consumers upgrade). `[package]` was
    // the one central section without the check, so a misspelt `licence` or
    // `descripton` was accepted in silence.
    //
    // MUST stay in sync with the `doc->get_*("package.<key>")` reads above.
    static constexpr std::string_view kKnownPackageKeys[] = {
        "accelerators", "agent_skill_doc", "authors", "c-environment", "description", "exclusive",
        "license", "license_files", "mcpp", "metadata", "name", "namespace", "observes", "platforms", "provides",
        "repo", "requires", "requires_abi", "standard", "std-compat-module",
        "std-module", "std-module-flags", "version",
    };
    if (auto* pt = doc->get_table("package")) {
        for (auto& [key, _] : *pt) {
            bool known = false;
            for (auto k : kKnownPackageKeys) if (key == k) { known = true; break; }
            if (!known) {
                std::string supported;
                for (auto k : kKnownPackageKeys) {
                    if (!supported.empty()) supported += ", ";
                    supported += k;
                }
                m.schemaWarnings.push_back(std::format(
                    "[package] has unsupported key '{}' (ignored). Supported keys: {}.",
                    key, supported));
            }
        }
    }

    // `[package] mcpp = ">=V"` — the engine floor (#734, E9). Refused rather
    // than ignored when malformed: a floor that silently reads as no floor is
    // the failure it exists to prevent.
    if (auto* pt = doc->get_table("package"); pt && pt->contains("mcpp")) {
        auto v = doc->get_string("package.mcpp");
        if (!v) return std::unexpected(error(origin,
            "[package].mcpp must be a string such as \">=2026.9.29.1\""));
        auto floor = parse_mcpp_floor(*v);
        if (!floor) return std::unexpected(error(origin,
            std::format("[package].mcpp: {}", floor.error())));
        m.package.mcppFloor = *floor;
    }

    // [capabilities] cap = "provider" — root-only provider pins.
    if (auto* caps = doc->get_table("capabilities"); caps && !caps->empty()) {
        for (auto& [cap, cval] : *caps)
            if (cval.is_string()) m.capabilityPins[cap] = cval.as_string();
    }

    // [tools.overrides] "<pkg>:<tool>" = "<path>" — #355 escape hatch. Use an
    // existing host binary instead of building the dependency's tool target.
    // Root-only, like [capabilities]: it is the consumer's environment being
    // described, and a dependency has no business overriding it.
    if (auto* tovr = doc->get_table("tools.overrides"); tovr && !tovr->empty()) {
        for (auto& [k, v] : *tovr)
            if (v.is_string()) m.toolOverrides[k] = v.as_string();
    }

    // [generated_files] — "relative/path" = "file contents" (multiline
    // strings supported). Same mechanism as the index descriptor's
    // generated_files key: materialized into the package root before glob
    // expansion, content folded into the package fingerprint. Paths are
    // validated again at materialize time; checking here gives the error a
    // manifest location.
    if (auto* gf = doc->get_table("generated_files"); gf && !gf->empty()) {
        for (auto& [rel, val] : *gf) {
            if (!val.is_string()) {
                return std::unexpected(error(origin, std::format(
                    "[generated_files].\"{}\" must be a string (file contents)", rel)));
            }
            std::filesystem::path p(rel);
            // has_root_path, not is_absolute: on Windows "/x" is root-relative
            // (not absolute) yet still escapes the project root.
            bool escapes = rel.empty() || p.has_root_path();
            // const&: libc++'s path iterator dereferences to a temporary
            // path (libstdc++ hands out a reference) — auto& won't bind.
            for (auto const& part : p.lexically_normal())
                if (part == "..") { escapes = true; break; }
            if (escapes) {
                return std::unexpected(error(origin, std::format(
                    "[generated_files] path '{}' must be relative and stay "
                    "inside the project root", rel)));
            }
            m.buildConfig.generatedFiles.emplace(std::move(p), val.as_string());
        }
    }

    // [scan_overrides."<glob>"] — author-asserted scan results (see
    // manifest:types ScanOverride). provides/imports are string arrays.
    if (auto* so_table = doc->get_table("scan_overrides");
        so_table && !so_table->empty()) {
        for (auto& [glob, val] : *so_table) {
            if (!val.is_table()) {
                return std::unexpected(error(origin,
                    std::format("[scan_overrides.\"{}\"] must be a table", glob)));
            }
            manifest::ScanOverride ov;
            auto& st = val.as_table();
            auto read_names = [&](const char* key, std::vector<std::string>& out)
                -> std::optional<std::string> {
                auto it = st.find(key);
                if (it == st.end()) return std::nullopt;
                if (!it->second.is_array())
                    return std::format("scan_overrides.\"{}\".{} must be an array", glob, key);
                for (auto& v : it->second.as_array()) {
                    if (!v.is_string() || v.as_string().empty())
                        return std::format("scan_overrides.\"{}\".{} entries must be non-empty strings", glob, key);
                    out.push_back(v.as_string());
                }
                return std::nullopt;
            };
            if (auto msg = read_names("provides", ov.provides))
                return std::unexpected(error(origin, *msg));
            if (auto msg = read_names("imports", ov.imports))
                return std::unexpected(error(origin, *msg));
            if (ov.provides.empty() && ov.imports.empty()) {
                return std::unexpected(error(origin, std::format(
                    "scan_overrides.\"{}\" declares neither provides nor imports", glob)));
            }
            m.modules.scanOverrides.emplace(glob, std::move(ov));
        }
    }

    auto* targets_table = doc->get_table("targets");
    if (targets_table && !targets_table->empty()) {
    for (auto& [tname, tval] : *targets_table) {
        if (!tval.is_table()) {
            return std::unexpected(error(origin,
                std::format("[targets.{}] must be a table", tname)));
        }
        Target t;
        t.name = tname;
        t.line = static_cast<int>(tval.position.line);
        auto& tt = tval.as_table();

        auto kit = tt.find("kind");
        if (kit == tt.end() || !kit->second.is_string()) {
            return std::unexpected(error(origin,
                std::format("targets.{}.kind missing or not a string", tname)));
        }
        const auto& kind_s = kit->second.as_string();
        if      (kind_s == "lib"    || kind_s == "library")  t.kind = Target::Library;
        else if (kind_s == "bin"    || kind_s == "binary")   t.kind = Target::Binary;
        else if (kind_s == "shared" || kind_s == "dylib"
              || kind_s == "so"     || kind_s == "shlib")    t.kind = Target::SharedLibrary;
        // #622 A3: "the thing a user launches", on every row. Its link form
        // is a function of the row alone (`toolchain::triple::
        // application_form`) -- identical to `bin` everywhere except
        // `*-linux-android`, where it is the shared library the platform
        // loads. An older engine refuses this name (`toml.cppm:1110` on
        // 2026.9.12.2 lists three kinds), which is correct: a root that
        // names a form the engine cannot produce must not build.
        else if (kind_s == "app"    || kind_s == "application") t.kind = Target::Application;
        // Design 2026-10-26 §24.3: the beginning of another program.
        else if (kind_s == "entry") t.kind = Target::Entry;
        else return std::unexpected(error(origin,
            std::format("targets.{}.kind must be 'bin', 'app', 'lib', 'shared' or 'entry'; got '{}'", tname, kind_s)));
        t.kindDeclaredBy = std::format("[targets.{}] kind = \"{}\"", tname, kind_s);

        // `linkage` (#642 E1): the library's default form. Refused beside
        // `kind = "shared"`, which is a constraint and leaves no default to
        // state, and on a program, which has no link form a consumer chooses.
        if (auto lit = tt.find("linkage"); lit != tt.end()) {
            if (!lit->second.is_string())
                return std::unexpected(error(origin, std::format(
                    "[targets.{}] linkage must be \"static\" or \"shared\"", tname)));
            if (auto msg = library_linkage_problem(std::format("[targets.{}]", tname),
                                                   lit->second.as_string(), t.kind);
                !msg.empty())
                return std::unexpected(error(origin, msg));
            t.linkageDefault = lit->second.as_string();
            t.linkageDeclaredBy = std::format("[targets.{}] linkage = \"{}\"",
                                              tname, t.linkageDefault);
        }

        // `main` is required for `bin` and for `app`: on every row but
        // Android it is the executable's entry, exactly as it is for `bin`;
        // on Android it is a translation unit compiled INTO the shared
        // library (its actual entry is `ANativeActivity_onCreate` or the
        // JNI exports, which is the platform's contract and not mcpp's to
        // rename -- see `is_program()` and `application_form`).
        //
        // A program's beginning may instead be a dependency's entry target,
        // `main = { from = "<dependency>/<entry>" }` (design 2026-10-26
        // §24.3). An entry target is itself the translation unit, so it names
        // a file and never another entry.
        if (t.is_program() || t.kind == Target::Entry) {
            auto mit = tt.find("main");
            if (mit != tt.end() && mit->second.is_string()) {
                t.main = mit->second.as_string();
            } else if (mit != tt.end() && mit->second.is_table() && t.kind != Target::Entry) {
                auto const& mt = mit->second.as_table();
                auto fit = mt.find("from");
                if (fit == mt.end() || !fit->second.is_string() || mt.size() != 1)
                    return std::unexpected(error(origin, std::format(
                        "targets.{}.main as a table is `{{ from = \"<dependency>/<entry>\" }}` "
                        "and nothing else", tname)));
                if (auto msg = main_from_problem(fit->second.as_string()); !msg.empty())
                    return std::unexpected(error(origin, std::format(
                        "targets.{}.main: {}", tname, msg)));
                t.mainFrom = fit->second.as_string();
            } else if (mit != tt.end() && mit->second.is_bool() && t.kind != Target::Entry) {
                // `main = false` (mcpp#981): the image has no program start.
                // Whether the row being built admits that is the plan's to
                // decide; `true` states nothing a file does not.
                if (mit->second.as_bool())
                    return std::unexpected(error(origin, std::format(
                        "targets.{}.main = true states nothing: `main` is a file, "
                        "`{{ from = \"<dependency>/<entry>\" }}`, or `false` for an image "
                        "with no program start", tname)));
                t.mainNone = true;
            } else if (t.kind == Target::Entry) {
                return std::unexpected(error(origin, std::format(
                    "targets.{} (kind=entry) requires 'main', the file that is the "
                    "translation unit; `from` names another package's entry and an "
                    "entry is not one", tname)));
            } else {
                return std::unexpected(error(origin, std::format(
                    "targets.{} (kind={}) requires 'main' field: the file the program begins "
                    "in, `{{ from = \"<dependency>/<entry>\" }}`, or `false` where the image "
                    "has no program start", tname, kind_s)));
            }
            t.mainDeclaredBy = std::format("[targets.{}] main", tname);
        }
        // `start` (design 2026-10-26 §24.4): the symbol the image is entered
        // at. Whether this target's row lets an image choose it is a property
        // of the target being built and is decided by the plan; a library is
        // never entered, which is decidable here.
        if (auto sit = tt.find("start"); sit != tt.end()) {
            if (!sit->second.is_string())
                return std::unexpected(error(origin, std::format(
                    "targets.{}.start must be a string, the symbol the image is entered at",
                    tname)));
            if (!t.is_program() && t.kind != Target::Entry)
                return std::unexpected(error(origin, std::format(
                    "targets.{}.start names where an image is entered, and a library "
                    "target is not entered", tname)));
            if (auto msg = start_symbol_problem(sit->second.as_string()); !msg.empty())
                return std::unexpected(error(origin, std::format(
                    "targets.{}.start: {}", tname, msg)));
            t.start = sit->second.as_string();
            t.startDeclaredBy = std::format("[targets.{}] start = \"{}\"", tname, t.start);
        }
        // `test-protocol` (docs/08): the version of the test protocol a test
        // program that begins at this entry implements. Version 1 is the one
        // this mcpp runs; a program of another version runs as a plain test.
        if (auto pit = tt.find("test-protocol"); pit != tt.end()) {
            if (t.kind != Target::Entry)
                return std::unexpected(error(origin, std::format(
                    "targets.{}.test-protocol states what a test program that begins at an "
                    "entry implements, and `{}` is not a `kind = \"entry\"` target", tname, tname)));
            if (!pit->second.is_int() || pit->second.as_int() < 1)
                return std::unexpected(error(origin, std::format(
                    "targets.{}.test-protocol is the protocol's version, a positive integer "
                    "(`test-protocol = 1`)", tname)));
            t.testProtocol = static_cast<int>(pit->second.as_int());
        }
        // `test-main` (docs/08): this entry begins a test program of a package
        // that depends on this one when the test's file defines no `main`.
        if (auto mit = tt.find("test-main"); mit != tt.end()) {
            if (t.kind != Target::Entry || !mit->second.is_bool())
                return std::unexpected(error(origin, std::format(
                    "targets.{}.test-main is `true` or `false`, on a `kind = \"entry\"` target", tname)));
            t.testMain = mit->second.as_bool();
        }
        // `test-guide` (docs/08): the framework's guide to writing its tests.
        if (auto git = tt.find("test-guide"); git != tt.end()) {
            if (t.kind != Target::Entry || !git->second.is_string() || git->second.as_string().empty())
                return std::unexpected(error(origin, std::format(
                    "targets.{}.test-guide is a file of the package, on a `kind = \"entry\"` target", tname)));
            t.testGuide = git->second.as_string();
        }
        // `test-capabilities` and `test-session` (docs/specs/test.md, B6): what
        // the framework implements of the spec's optional capabilities, and
        // the command that starts its session (O9). A name is a capability's
        // (lowercase words joined by `-`); a name this mcpp does not know is
        // reported as stated.
        auto strings_of = [&](std::string_view key, std::vector<std::string>& out) -> std::optional<std::string> {
            auto it = tt.find(std::string(key));
            if (it == tt.end()) return std::nullopt;
            if (t.kind != Target::Entry || !it->second.is_array() || it->second.as_array().empty())
                return std::format("targets.{}.{} is a non-empty array of strings, on a `kind = \"entry\"` target",
                                   tname, key);
            for (auto const& v : it->second.as_array()) {
                if (!v.is_string() || v.as_string().empty())
                    return std::format("targets.{}.{} is a non-empty array of strings, on a `kind = \"entry\"` target",
                                       tname, key);
                out.push_back(v.as_string());
            }
            return std::nullopt;
        };
        if (auto bad = strings_of("test-capabilities", t.testCapabilities)) return std::unexpected(error(origin, *bad));
        for (auto const& c : t.testCapabilities)
            if (!std::ranges::all_of(c, [](char ch) { return (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '-'; }))
                return std::unexpected(error(origin, std::format(
                    "targets.{}.test-capabilities: '{}' is not a capability's name (lowercase words joined by `-`)", tname, c)));
        if (auto bad = strings_of("test-session", t.testSession)) return std::unexpected(error(origin, *bad));
        // An entry target is a translation unit and not an artifact: the keys
        // that describe an artifact (its ABI name, its exports, its form, its
        // PE subsystem and manifest) belong to the program that selects it.
        if (t.kind == Target::Entry) {
            static constexpr std::string_view kArtifactKeys[] = {
                "soname", "exports", "linkage", "windows_auto_export",
                "windows_subsystem", "windows_code_page", "windows_long_paths",
            };
            for (auto key : kArtifactKeys)
                if (tt.contains(std::string(key)))
                    return std::unexpected(error(origin, std::format(
                        "targets.{}.{}: a `kind = \"entry\"` target is the beginning of "
                        "another program and produces no artifact of its own; state `{}` "
                        "on the program that selects it", tname, key, key)));
        }
        if (auto sit = tt.find("soname"); sit != tt.end()) {
            if (!sit->second.is_string()) {
                return std::unexpected(error(origin,
                    std::format("targets.{}.soname must be a string", tname)));
            }
            t.soname = sit->second.as_string();
        }
        if (auto msg = validate_target_soname(t, std::format("targets.{}.", tname))) {
            return std::unexpected(error(origin, *msg));
        }
        if (auto it = tt.find("windows_auto_export"); it != tt.end()) {
            if (!it->second.is_bool())
                return std::unexpected(error(origin, std::format(
                    "targets.{}.windows_auto_export must be a boolean", tname)));
            t.windowsAutoExport = it->second.as_bool();
            t.windowsAutoExportDeclared = true;
        }
        // `exports` -- a file of symbol patterns, or the patterns inline.
        //
        // BOTH FORMS, because the two are used at different scales and the ABI
        // contract of a real library is reviewed as a unit. A file is what a
        // library with a stable ABI wants (it is the contract, and it belongs
        // in review beside the headers); the inline array is for the two or
        // three entry points a plugin publishes, where a separate file would
        // be ceremony.
        if (auto eit = tt.find("exports"); eit != tt.end()) {
            if (eit->second.is_string()) {
                t.exportsFile = eit->second.as_string();
                // READ IT HERE, so every later stage sees one representation.
                // The alternative -- carrying the path and reading it at plan
                // time -- would need the package root at three call sites (the
                // root, a path dependency, a store dependency) and is the
                // "same decision derived in N places" shape this repository
                // has paid for. `origin` is the manifest's own path, so the
                // root is its parent, and that is true for all three.
                auto file = origin.parent_path() / t.exportsFile;
                std::ifstream in(file);
                if (!in)
                    return std::unexpected(error(origin, std::format(
                        "targets.{}.exports names '{}', which does not exist "
                        "(looked at '{}')", tname, t.exportsFile,
                        file.generic_string())));
                for (std::string line; std::getline(in, line); ) {
                    if (auto h = line.find('#'); h != std::string::npos)
                        line.erase(h);
                    auto b = line.find_first_not_of(" \t\r");
                    if (b == std::string::npos) continue;
                    auto e = line.find_last_not_of(" \t\r");
                    t.exportPatterns.push_back(line.substr(b, e - b + 1));
                }
                if (t.exportPatterns.empty())
                    return std::unexpected(error(origin, std::format(
                        "targets.{}.exports: '{}' names no symbol. An empty "
                        "export list is not how a library says 'publish "
                        "everything' -- omitting the key is.",
                        tname, t.exportsFile)));
            } else if (eit->second.is_array()) {
                for (auto& v : eit->second.as_array()) {
                    if (!v.is_string())
                        return std::unexpected(error(origin, std::format(
                            "targets.{}.exports: every entry must be a symbol "
                            "pattern (a string)", tname)));
                    t.exportPatterns.push_back(v.as_string());
                }
                if (t.exportPatterns.empty())
                    return std::unexpected(error(origin, std::format(
                        "targets.{}.exports is an empty list. A library that "
                        "publishes nothing is not what an empty list means "
                        "here -- omit the key to publish everything, which is "
                        "the default, or name the symbols.", tname)));
            } else {
                return std::unexpected(error(origin, std::format(
                    "targets.{}.exports must be a path to a file of symbol "
                    "patterns, or an inline list of them", tname)));
            }
        }

        // Per-target flags (entry-scoped) + required-features gate.
        auto read_list = [&](const char* key, std::vector<std::string>& out) {
            if (auto it = tt.find(key); it != tt.end() && it->second.is_array())
                for (auto& v : it->second.as_array())
                    if (v.is_string()) out.push_back(v.as_string());
        };
        read_list("cflags",            t.cflags);
        read_list("cxxflags",          t.cxxflags);
        read_list("defines",           t.defines);
        read_list("required_features", t.requiredFeatures);
        // `[targets.<name>.build]`: the artifact's own compile of the
        // package's translation units it links (mcpp#911 G9).
        if (auto it = tt.find("build"); it != tt.end()) {
            if (!it->second.is_table())
                return std::unexpected(error(origin, std::format(
                    "[targets.{}].build must be a table of cflags, cxxflags and defines", tname)));
            for (auto const& [bk, bv] : it->second.as_table()) {
                std::vector<std::string>* dst = bk == "cflags" ? &t.buildCflags
                                              : bk == "cxxflags" ? &t.buildCxxflags
                                              : bk == "defines" ? &t.buildDefines : nullptr;
                if (!dst || !bv.is_array())
                    return std::unexpected(error(origin, std::format(
                        "[targets.{}.build].{} is not read: the keys are cflags, cxxflags and defines, "
                        "each a list", tname, bk)));
                for (auto const& v : bv.as_array())
                    if (v.is_string()) dst->push_back(v.as_string());
            }
            for (auto const& flag : t.buildCxxflags)
                if (starts_with_std_flag(flag))
                    return std::unexpected(error(origin, std::format(
                        "[targets.{}.build].cxxflags contains '{}'; use [package].standard to "
                        "configure the C++ language standard", tname, flag)));
        }
        // `windows_subsystem` / `windows_entry` (#618). A closed set each, so a
        // misspelling is refused by name rather than rendered as nothing.
        auto read_choice = [&](const char* key, std::string& out, bool subsystem)
            -> std::expected<void, ManifestError> {
            auto it = tt.find(key);
            if (it == tt.end()) return {};
            if (!it->second.is_string())
                return std::unexpected(error(origin, std::format(
                    "targets.{}.{} must be a string", tname, key)));
            const std::string v = it->second.as_string();
            if (auto list = windows_choice_problem(subsystem, v); !list.empty())
                return std::unexpected(error(origin, std::format(
                    "targets.{}.{} = \"{}\" is not one of {}", tname, key, v, list)));
            out = v;
            return {};
        };
        if (auto r = read_choice("windows_subsystem", t.windowsSubsystem, true); !r)
            return std::unexpected(r.error());
        if (auto r = read_choice("windows_entry", t.windowsEntry, false); !r)
            return std::unexpected(r.error());
        // `windows_code_page` (#693): the same closed-set treatment.
        if (auto it = tt.find("windows_code_page"); it != tt.end()) {
            if (!it->second.is_string())
                return std::unexpected(error(origin, std::format(
                    "targets.{}.windows_code_page must be a string", tname)));
            const std::string v = it->second.as_string();
            if (auto list = windows_code_page_problem(v); !list.empty())
                return std::unexpected(error(origin, std::format(
                    "targets.{}.windows_code_page = \"{}\" is not one of {}",
                    tname, v, list)));
            t.windowsCodePage = v;
        }
        if (auto it = tt.find("windows_long_paths"); it != tt.end()) {
            if (!it->second.is_bool())
                return std::unexpected(error(origin, std::format(
                    "targets.{}.windows_long_paths must be true or false", tname)));
            t.windowsLongPaths = it->second.as_bool();
        }
        // An executable's property. A library has no subsystem, and a GUI
        // subsystem on anything a test runner executes is the defect #618
        // describes, so both are refused naming the key. `app` is accepted
        // exactly as `bin` is (#622 A3: PE has no Android row, so this key
        // never meets `application_form`'s SharedObject form in practice) --
        // `is_program()` is "is this the program", which is what the PE
        // subsystem attaches to; `TestBinary` stays refused on purpose.
        // An entry target states the entry FUNCTION its translation unit
        // defines, which the program selecting it inherits (§24.4 item 5).
        if ((!t.windowsSubsystem.empty()
             || (!t.windowsEntry.empty() && t.kind != Target::Entry)
             || !t.windowsCodePage.empty() || t.windowsLongPaths)
            && !t.is_program())
            return std::unexpected(error(origin, std::format(
                "targets.{}.{} applies to an executable (`kind = \"bin\"` or "
                "`\"app\"`), and this target is not one", tname,
                !t.windowsSubsystem.empty() ? "windows_subsystem"
                : !t.windowsEntry.empty()   ? "windows_entry"
                : !t.windowsCodePage.empty() ? "windows_code_page"
                                             : "windows_long_paths")));
        // A target's `cflags`, `cxxflags` and `defines` are scoped to its own
        // entry translation unit; with `from` that unit is the dependency's,
        // compiled in the dependency's context (§24.4 item 4).
        if (!t.mainFrom.empty()
            && (!t.cflags.empty() || !t.cxxflags.empty() || !t.defines.empty()))
            return std::unexpected(error(origin, std::format(
                "targets.{}.{} applies to the target's own entry translation unit, and "
                "`main = {{ from = \"{}\" }}` makes that unit the dependency's, compiled "
                "with its flags. State the flags on the entry target, or on this package "
                "in [build] for the code that is this package's",
                tname, !t.cflags.empty() ? "cflags" : !t.cxxflags.empty() ? "cxxflags" : "defines",
                t.mainFrom)));
        // `main = false` (mcpp#981): with no program start, the keys that
        // describe one -- its entry symbol, its PE entry function, the flags of
        // its translation unit -- would apply to nothing.
        if (t.mainNone) {
            if (auto key = beginning_key_of(t); !key.empty())
                return std::unexpected(error(origin, std::format(
                    "targets.{}.{} describes the program start, and `main = false` states "
                    "that the image has none", tname, key)));
        }
        // Guard: -std=... belongs to [package].standard, not per-target flags
        // (same rule as [build].cxxflags). Reject early with a clear message.
        for (auto const& flag : t.cxxflags) {
            if (starts_with_std_flag(flag)) {
                return std::unexpected(error(origin, std::format(
                    "targets.{}.cxxflags contains '{}'; use [package].standard to "
                    "configure the C++ language standard", tname, flag)));
            }
        }

        // Surface unsupported keys instead of silently dropping them — the
        // historic footgun behind issue #131 (a `[targets.x] cxxflags` typo on
        // an older mcpp just vanished). Per-target arbitrary build config that
        // must reach SHARED code is intentionally not a target key; point users
        // at the right axis (workspace / features / profile).
        static constexpr std::string_view kKnownTargetKeys[] = {
            "kind", "linkage", "main", "soname", "exports", "windows_auto_export",
            "cflags", "cxxflags", "defines", "required_features", "build",
            "windows_entry", "windows_subsystem", "windows_code_page", "windows_long_paths",
            "start", "test-protocol", "test-main", "test-guide", "test-capabilities", "test-session",
        };
        for (auto& [key, _] : tt) {
            bool known = false;
            for (auto k : kKnownTargetKeys) if (key == k) { known = true; break; }
            if (!known) {
                m.schemaWarnings.push_back(std::format(
                    "[targets.{}] has unsupported key '{}' (ignored). Per-target keys: "
                    "{}. For config that must affect shared code, split into a workspace "
                    "member or use [features]; for a whole-build mode use [profile.*].",
                    tname, key, [] {
                        // THE LIST IN THE MESSAGE IS THE LIST ABOVE; the
                        // hand-written copy it replaces had fallen behind by
                        // `exports`.
                        std::string s;
                        for (auto k : kKnownTargetKeys)
                            s += (s.empty() ? "" : ", ") + std::string(k);
                        return s;
                    }()));
            }
        }
        m.targets.push_back(std::move(t));
    }
    } // close `if (targets_table && !targets_table->empty())`

    // [dependencies] / [dev-dependencies]
    //
    // Three accepted forms (M5.x):
    //
    //   (1) flat / default-ns
    //         [dependencies]
    //         gtest = "1.15.2"             ⇒ (mcpp, gtest)
    //         frob  = { path = "..." }     ⇒ (mcpp, frob) inline spec
    //
    //   (2) namespaced subtable (TOML-native, no quotes)
    //         [dependencies.mcpplibs]
    //         cmdline = "0.0.2"            ⇒ (mcpplibs, cmdline)
    //         tmpl    = { version = "0.0.1", features = [...] }
    //
    //   (3) legacy quoted dotted form (deprecated, still parsed)
    //         [dependencies]
    //         "mcpplibs.cmdline" = "0.0.2" ⇒ (mcpplibs, cmdline) + warning
    //
    // The map key remains the fully-qualified `<ns>.<name>` for non-default
    // namespaces (so existing fetcher / lockfile lookups by composite name
    // keep working) and the bare `<name>` for the default namespace (so the
    // common case stays unchanged).
    // MUST list every key `fill_inline_spec` below reads.
    // `Manifest.EveryDependencySpecKeyIsAccepted` holds the two in sync.
    auto is_dep_spec_key = [](std::string_view k) {
        return k == "path"   || k == "version" || k == "git"
            || k == "rev"    || k == "tag"     || k == "branch"
            || k == "features" || k == "default-features"
            || k == "workspace" || k == "visibility"
            || k == "backend"  || k == "tools" || k == "artifacts"
            || k == "host-module" || k == "reexport"
            || k == "linkage" || k == "defines"
            || k == "patches" || k == "patch_root" || k == "embed" || k == "exclude"
            || k == "override";
    };
    // What makes a table an inline dep spec is that it names a SOURCE. This
    // used to be "every key is known", which quietly coupled two unrelated
    // things: the discriminator (spec vs nested namespace table) and the
    // vocabulary (which keys mean something).
    //
    // The coupling is a compatibility hazard, not a style problem. A manifest
    // using a key introduced after the reader was built did not get "unknown
    // option" — the table failed the discriminator, was taken for a NAMESPACE,
    // and the user was told their `reexport = true` "must be a string, inline
    // dep table, or nested table". Worse, a published package cannot adopt a
    // new key at all, because every older client fails to load it outright
    // rather than ignoring what it does not understand. That is the same
    // property #349 established for the index floor: data must not be able to
    // decide whether the program works.
    //
    // An identity key with an identity value is the discriminator: `path` /
    // `version` / `git` are strings and `workspace` is a boolean in a spec. A
    // nested namespace table's keys are PACKAGE names, and a package may be
    // named `version` (#918: `gpp.version = { path = "../version" }`), so the
    // same key holding a table is that package, not the spec's field.
    auto looks_like_inline_dep_spec = [](const t::Table& sub) {
        for (auto& [sk, sv] : sub) {
            if ((sk == "path" || sk == "version" || sk == "git") && sv.is_string())
                return true;
            if (sk == "workspace" && sv.is_bool()) return true;
        }
        return false;
    };

    // A selector whose last segment is a dependency OPTION rather than a
    // package: `huxerui.huxerui.linkage = "shared"`. TOML reads it as a table
    // that names no source, so the grammar sees a dependency on a package
    // called `linkage` in the namespace `huxerui.huxerui`, and every later
    // message is about that package. The grammar does not change -- a package
    // named like an option stays addressable -- but the message does: it says
    // what the line declares and restates the dependency with its source,
    // taken from the unconditional declaration of the same key when there is
    // one. Empty when the last segment is not an option.
    auto option_restatement = [&](std::string_view section,
                                  std::string_view selectorText,
                                  std::string_view renderedValue) -> std::string {
        auto dot = selectorText.rfind('.');
        if (dot == std::string_view::npos) return {};
        const auto option = selectorText.substr(dot + 1);
        if (!is_dep_spec_key(option) || option == "path" || option == "version"
            || option == "git" || option == "workspace")
            return {};
        const std::string dependency(selectorText.substr(0, dot));
        const auto& family = section.ends_with("dev-dependencies")   ? m.devDependencies
                           : section.ends_with("build-dependencies") ? m.buildDependencies
                                                                     : m.dependencies;
        auto it = family.find(dependency);
        const std::string defaultPrefix = std::format("{}.", kDefaultNamespace);
        if (it == family.end() && dependency.starts_with(defaultPrefix))
            it = family.find(dependency.substr(defaultPrefix.size()));
        std::string source = "version = \"<version>\"";
        if (it != family.end()) {
            auto const& s = it->second;
            if (s.isPath())
                source = std::format("path = \"{}\"", s.path);
            else if (s.isGit())
                source = std::format("git = \"{}\", {} = \"{}\"", s.git,
                                     s.gitRefKind.empty() ? "rev" : s.gitRefKind, s.gitRev);
            else if (s.inheritWorkspace)
                source = "workspace = true";
            else if (!s.version.empty())
                source = std::format("version = \"{}\"", s.version);
        }
        const bool conditional = section.starts_with("target.");
        return std::format(
            "'{}' is an option of a dependency, not a package: a dependency "
            "table names its source (path, version, git or workspace) beside "
            "its options. Restate the dependency with its source: "
            "{} = {{ {}, {} = {} }}.{}",
            option, dependency, source, option, renderedValue,
            conditional ? " On the rows this selector matches, that declaration "
                          "replaces the unconditional one."
                        : "");
    };
    // The same restatement for a value that reached an error site rather than
    // the version warning (`features = [...]`, `default-features = false`),
    // as a clause appended to that error. Empty when the key is not an option.
    auto with_restatement = [&](std::string_view section,
                                std::string_view selectorText,
                                const t::Value& value) -> std::string {
        std::string rendered = "...";
        if (value.is_bool()) {
            rendered = value.as_bool() ? "true" : "false";
        } else if (value.is_array()) {
            rendered = "[";
            for (auto const& e : value.as_array()) {
                if (rendered.size() > 1) rendered += ", ";
                rendered += e.is_string() ? std::format("\"{}\"", e.as_string())
                                          : std::string("...");
            }
            rendered += "]";
        }
        auto restated = option_restatement(section, selectorText, rendered);
        return restated.empty() ? std::string{} : std::format(". {}", restated);
    };

    auto fill_inline_spec = [&](DependencySpec& spec,
                                std::string_view section,
                                std::string_view fqName,
                                const t::Table& sub) -> std::expected<void, ManifestError>
    {
        // Now that the discriminator no longer doubles as the vocabulary, an
        // unrecognized key can be REPORTED — as a degradation, so `--strict`
        // still refuses it, while an ordinary build of a package written for a
        // newer mcpp proceeds with the part this one understands. Same
        // discipline as the xpkg reader's `xpkgUnknownKeys`: record rather
        // than swallow, and never fail the whole load over it.
        for (auto& [sk, sv] : sub) {
            if (is_dep_spec_key(sk)) continue;
            m.schemaWarnings.push_back(std::format(
                "[{}.\"{}\"] has unrecognized key '{}' (ignored). It may be a "
                "typo, or a field a newer mcpp understands.", section, fqName, sk));
        }
        if (auto it = sub.find("path");    it != sub.end() && it->second.is_string()) spec.path    = it->second.as_string();
        if (auto it = sub.find("version"); it != sub.end() && it->second.is_string()) {
            spec.version = it->second.as_string();
            if (auto why = version_req_problem(spec.version); !why.empty())
                m.schemaWarnings.push_back(std::format(
                    "[{}.\"{}\"] version = '{}' is not a version RANGE ({}), "
                    "so it is used as an exact index key: the index must carry "
                    "it verbatim, or the fetch fails naming the PACKAGE, which "
                    "may well exist. A range is a comparator (\"^1.2.3\", "
                    "\">=1.0.0, <2.0.0\") or an exact version (\"1.2.3\").",
                    section, fqName, spec.version, why));
        }
        if (auto it = sub.find("git");     it != sub.end() && it->second.is_string()) spec.git     = it->second.as_string();
        if (auto it = sub.find("visibility"); it != sub.end() && it->second.is_string()) {
            spec.visibility = it->second.as_string();
            if (spec.visibility != "public"
                && spec.visibility != "private"
                && spec.visibility != "interface") {
                return std::unexpected(error(origin, std::format(
                    "[{}.\"{}\"] visibility must be 'public', 'private', or 'interface'",
                    section, fqName)));
            }
        }
        // #519: `linkage = "shared"` — this consumer wants THIS dependency as a
        // separate shared library rather than merged into its own images.
        //
        // The bare word is unambiguous inside a dependency table (it is the
        // vocabulary Zig, Conan and vcpkg all use on the edge), while the
        // whole-graph default has to spell out `dependency_linkage` because
        // `[target.<triple>].linkage` already means the C library there.
        if (auto it = sub.find("linkage"); it != sub.end() && it->second.is_string()) {
            spec.linkage = it->second.as_string();
            if (spec.linkage != "static" && spec.linkage != "shared") {
                return std::unexpected(error(origin, std::format(
                    "[{}.\"{}\"] linkage must be 'static' or 'shared'",
                    section, fqName)));
            }
        }
        if (auto it = sub.find("features"); it != sub.end() && it->second.is_array()) {
            for (auto& fv : it->second.as_array())
                if (fv.is_string()) spec.features.push_back(fv.as_string());
        }
        // Assignable macros (design 2026-12-08). A table of macro name to one
        // integer or one string. A value of another type is stored and the
        // build records `define-value`; whether the name is one the package
        // declares is known only once that package is loaded.
        if (auto it = sub.find("defines"); it != sub.end()) {
            if (!it->second.is_table()) {
                spec.defineValueErrors.push_back(std::format(
                    "[{}.\"{}\"] defines is a table of macro names to integers, "
                    "strings or false [define-value]", section, fqName));
            } else {
                for (auto const& [name, val] : it->second.as_table()) {
                    if (auto literal = define_literal(val))
                        spec.defines.emplace(name, *literal);
                    else
                        spec.defineValueErrors.push_back(std::format(
                            "[{}.\"{}\"] defines.{} is an integer, a string or false [define-value]",
                            section, fqName, name));
                }
            }
        }
        // `default-features = false` — consumer opts out of the dependency's
        // own `[features].default` seed (Cargo parity). Explicitly requested
        // `features = [...]` still activate. Threaded into feature_closure so
        // the default pseudo-feature is not seeded for this dependency.
        if (auto it = sub.find("default-features"); it != sub.end() && it->second.is_bool()) {
            spec.defaultFeatures = it->second.as_bool();
            spec.defaultFeaturesDeclared = true;
        }
        // #355: `tools = ["protoc"]` — HOST binaries this consumer wants from
        // the dependency. Same shape as `features`, and deliberately on the
        // dependency edge: requesting an extra artifact from the graph is a
        // graph-level request, so it stays declarative in mcpp.toml.
        if (auto it = sub.find("tools"); it != sub.end() && it->second.is_array()) {
            for (auto& tv : it->second.as_array())
                if (tv.is_string()) spec.tools.push_back(tv.as_string());
        }
        // mcpp#711: `artifacts = ["updater"]` -- the dependency's programs,
        // built for this package's target and shipped beside its own.
        if (auto it = sub.find("artifacts"); it != sub.end() && it->second.is_array()) {
            for (auto& av : it->second.as_array())
                if (av.is_string()) spec.artifacts.push_back(av.as_string());
        }
        // #355 step 5: `host-module = true` — make this dependency's lib-root
        // module importable from build.mcpp (reusable rules as packages).
        if (auto it = sub.find("host-module"); it != sub.end() && it->second.is_bool()) {
            spec.hostModule = it->second.as_bool();
            spec.hostModuleDeclared = true;
        }
        // #359: `reexport = true` — hand this edge's build-time provisions
        // (tools, host module, dependency dir) on to THIS package's consumers.
        // Off by default; see DependencySpec::reexport for why it is not the
        // edge's `visibility`.
        if (auto it = sub.find("override"); it != sub.end()) {
            if (!it->second.is_bool())
                return std::unexpected(error(origin, std::format(
                    "[{}.\"{}\"] override is `true` or `false`", section, fqName)));
            spec.override_ = it->second.as_bool();
        }
        if (auto it = sub.find("reexport"); it != sub.end() && it->second.is_bool()) {
            spec.reexport = it->second.as_bool();
        }
        // design 2026-11-02 §14.1: `patches`, `embed`, `exclude`.
        if (auto it = sub.find("patches"); it != sub.end()) {
            if (!it->second.is_array())
                return std::unexpected(error(origin, std::format(
                    "[{}.\"{}\"] patches must be an array of paths", section, fqName)));
            std::error_code ec;
            auto dir = origin.parent_path();
            if (dir.is_relative()) dir = std::filesystem::absolute(dir, ec);
            spec.patchesOrigin = dir.lexically_normal().generic_string();
            for (auto& pv : it->second.as_array()) {
                if (!pv.is_string() || pv.as_string().empty())
                    return std::unexpected(error(origin, std::format(
                        "[{}.\"{}\"] patches must be an array of paths", section, fqName)));
                std::filesystem::path pp(pv.as_string());
                spec.patchesDeclared.push_back(pv.as_string());
                if (pp.is_relative()) pp = dir / pp;
                spec.patches.push_back(pp.lexically_normal().generic_string());
            }
        }
        if (auto it = sub.find("patch_root"); it != sub.end()) {
            const std::filesystem::path pr = it->second.is_string() ? it->second.as_string() : std::string{};
            if (!it->second.is_string() || pr.is_absolute())
                return std::unexpected(error(origin, std::format(
                    "[{}.\"{}\"] patch_root must be a directory relative to the package's root", section, fqName)));
            spec.patchRoot = pr.lexically_normal().generic_string();
        }
        if (auto it = sub.find("embed"); it != sub.end()) {
            if (!it->second.is_bool())
                return std::unexpected(error(origin, std::format(
                    "[{}.\"{}\"] embed must be true or false", section, fqName)));
            spec.embed = it->second.as_bool();
        }
        if (auto it = sub.find("exclude"); it != sub.end()) {
            if (!it->second.is_array())
                return std::unexpected(error(origin, std::format(
                    "[{}.\"{}\"] exclude must be an array of globs", section, fqName)));
            for (auto& ev : it->second.as_array())
                if (ev.is_string()) spec.exclude.push_back(ev.as_string());
        }
        // `exclude' changes what a dependency compiles, which for a library
        // built on its own would change the library its other consumers get
        // without a patch saying so; under `embed' the sources become the
        // consumer's, and choosing among them is the consumer's to do.
        if (!spec.exclude.empty() && !spec.embed)
            return std::unexpected(error(origin, std::format(
                "[{}.\"{}\"] exclude is allowed only with embed = true: a dependency "
                "built as a library of its own changes for every consumer when its "
                "sources change, which is a patch's to state",
                section, fqName)));
        // `backend = "<impl>"` — sugar for requesting the dependency's
        // `backend-<impl>` feature (library-level backend selection knob).
        if (auto it = sub.find("backend"); it != sub.end() && it->second.is_string()) {
            spec.features.push_back("backend-" + it->second.as_string());
        }
        // AT MOST ONE OF `rev`, `tag`, `branch` (SPEC-001 §5); none is the
        // remote's default branch, resolved when the dependency is fetched.
        if (int refs = int(sub.contains("rev")) + int(sub.contains("tag")) + int(sub.contains("branch")); refs > 1)
            return std::unexpected(error(origin, std::format(
                "[{}.\"{}\"] names {} of rev / tag / branch; a git dependency names at most one",
                section, fqName, refs)));
        if (auto it = sub.find("rev");     it != sub.end() && it->second.is_string()) {
            spec.gitRev     = it->second.as_string();
            spec.gitRefKind = "rev";
        } else if (auto it = sub.find("tag");    it != sub.end() && it->second.is_string()) {
            spec.gitRev     = it->second.as_string();
            spec.gitRefKind = "tag";
        } else if (auto it = sub.find("branch"); it != sub.end() && it->second.is_string()) {
            spec.gitRev     = it->second.as_string();
            spec.gitRefKind = "branch";
        }
        // [workspace.dependencies] states a dependency's SOURCE (and the
        // features every member asks of it). The other requests belong to a
        // member's own edge, and one entry may be inherited into both
        // [dependencies] and [build-dependencies], where they mean different
        // things; they were dropped without a word (mcpp#797, W2).
        if (section.starts_with("workspace.dependencies")) {
            for (std::string_view key : {"host-module", "tools", "artifacts", "reexport",
                                         "visibility", "linkage"})
                if (sub.contains(std::string(key)))
                    m.schemaWarnings.push_back(std::format(
                        "[{}.\"{}\"] '{}' is a request of a member's own edge and is not "
                        "inherited; write it in the member's entry beside `workspace = true`",
                        section, fqName, key));
        }
        if (auto it = sub.find("workspace"); it != sub.end() && it->second.is_bool() && it->second.as_bool()) {
            spec.inheritWorkspace = true;
            return {};  // version will be filled in by workspace merge
        }
        if (spec.path.empty() && spec.version.empty() && spec.git.empty()) {
            return std::unexpected(error(origin, std::format(
                "[{}.\"{}\"] must specify 'path', 'version', or 'git'", section, fqName)));
        }
        if (!spec.git.empty() && spec.gitRefKind.empty()) spec.gitRefKind = "branch";   // the default branch
        return {};
    };

    auto parse_dep_selector = [&](std::string_view section,
                                  std::string_view selectorText,
                                  std::string_view stableMapKey)
        -> std::expected<mcpp::pm::DependencySelector, ManifestError>
    {
        auto parsed = mcpp::pm::parse_package_selector(selectorText);
        if (!parsed) {
            return std::unexpected(error(origin, std::format(
                "[{}] {}", section, parsed.error().message)));
        }
        auto coordinate = mcpp::pm::normalize_package_selector(*parsed);
        return mcpp::pm::make_direct_dependency_selector(
            coordinate.namespace_, coordinate.shortName, stableMapKey,
            /*namespaceOmitted=*/!parsed->namespace_.has_value());
    };

    auto assign_dep = [&](std::string_view section,
                          std::map<std::string, DependencySpec>& out,
                          const mcpp::pm::DependencySelector& selector,
                          const t::Value& value,
                          bool legacyDottedKey,
                          bool legacyCandidateSearch)
        -> std::expected<void, ManifestError>
    {
        if (selector.candidates.empty()) {
            return std::unexpected(error(origin, std::format(
                "[{}] dependency selector '{}' has no candidates",
                section, selector.stableMapKey)));
        }

        DependencySpec spec;
        spec.namespace_ = selector.candidates.front().namespace_;
        spec.shortName = selector.candidates.front().shortName;
        spec.candidates = selector.candidates;
        spec.legacyDottedKey = legacyDottedKey;
        spec.legacyCandidateSearch = legacyCandidateSearch;
        spec.namespaceOmitted = selector.namespaceOmitted;
        spec.declaredIn = std::format("[{}]", section);

        auto key = selector.stableMapKey;
        if (value.is_string()) {
            spec.version = value.as_string();
            auto why = version_req_problem(spec.version);
            auto restated = why.empty()
                ? std::string{}
                : option_restatement(section, key,
                                     std::format("\"{}\"", spec.version));
            if (!restated.empty())
                m.schemaWarnings.push_back(std::format(
                    "[{}] {} = \"{}\" declares a dependency on a package named "
                    "'{}'. {}",
                    section, key, spec.version, key, restated));
            else if (!why.empty())
                m.schemaWarnings.push_back(std::format(
                    "[{}] {} = '{}' is not a version RANGE ({}), so it is used "
                    "as an exact index key: the index must carry it verbatim, "
                    "or the fetch fails naming the PACKAGE, which may well "
                    "exist. A range is a comparator (\"^1.2.3\", "
                    "\">=1.0.0, <2.0.0\") or an exact version (\"1.2.3\").",
                    section, key, spec.version, why));
        } else if (value.is_table()) {
            auto& sub = value.as_table();
            if (!looks_like_inline_dep_spec(sub)) {
                return std::unexpected(error(origin, std::format(
                    "[{}.{}] must be a version string, or a table naming a "
                    "source (one of path/version/git/workspace) alongside any "
                    "of rev/tag/branch/features/default-features/visibility/"
                    "backend/tools/host-module/reexport/defines",
                    section, key)));
            }
            if (auto r = fill_inline_spec(spec, section, key, sub); !r) return r;
        } else {
            return std::unexpected(error(origin, std::format(
                "[{}].{} must be a string (version) or table (path/version/...)",
                section, key)));
        }

        out[key] = std::move(spec);
        return {};
    };

    auto is_namespace_table = [&](std::string_view section,
                                  std::string_view key) {
        auto path = std::format("{}.{}", section, key);
        return doc->has_explicit_table(path)
            || key == kDefaultNamespace;
    };

    std::function<std::expected<void, ManifestError>(
        std::string_view,
        std::map<std::string, DependencySpec>&,
        std::string,
        std::string,
        const t::Table&)> load_nested_dep_table;

    load_nested_dep_table =
        [&](std::string_view section,
            std::map<std::string, DependencySpec>& out,
            std::string ns,
            std::string mapPrefix,
            const t::Table& table) -> std::expected<void, ManifestError>
    {
        for (auto& [k, v] : table) {
            if (v.is_string() ||
                (v.is_table() && looks_like_inline_dep_spec(v.as_table()))) {
                auto mapKey = mapPrefix.empty()
                    ? k
                    : std::format("{}.{}", mapPrefix, k);
                auto selectorText = std::format("{}.{}", ns, k);
                auto selector = parse_dep_selector(
                    section, selectorText, mapKey);
                if (!selector) return std::unexpected(selector.error());
                if (auto r = assign_dep(
                        section, out, *selector, v, false, false); !r)
                    return r;
                continue;
            }
            if (!v.is_table()) {
                return std::unexpected(error(origin, std::format(
                    "[{}].{}.{} must be a string, inline dep table, or nested table{}",
                    section, ns, k,
                    with_restatement(section, std::format("{}.{}", ns, k), v))));
            }
            auto childNs = std::format("{}.{}", ns, k);
            auto childMapPrefix = mapPrefix.empty()
                ? k
                : std::format("{}.{}", mapPrefix, k);
            if (auto r = load_nested_dep_table(
                    section, out, childNs, childMapPrefix, v.as_table()); !r)
                return r;
        }
        return {};
    };

    std::function<std::expected<void, ManifestError>(
        std::string_view,
        std::map<std::string, DependencySpec>&,
        std::string,
        const t::Table&)> load_selector_dep_table;

    load_selector_dep_table =
        [&](std::string_view section,
            std::map<std::string, DependencySpec>& out,
            std::string selectorPrefix,
            const t::Table& table) -> std::expected<void, ManifestError>
    {
        for (auto& [k, v] : table) {
            auto selectorText = selectorPrefix.empty()
                ? k
                : std::format("{}.{}", selectorPrefix, k);
            if (v.is_string() ||
                (v.is_table() && looks_like_inline_dep_spec(v.as_table()))) {
                auto selector = parse_dep_selector(
                    section, selectorText, selectorText);
                if (!selector) return std::unexpected(selector.error());
                if (auto r = assign_dep(
                        section, out, *selector, v, false, true); !r)
                    return r;
                continue;
            }
            if (!v.is_table()) {
                return std::unexpected(error(origin, std::format(
                    "[{}].{} must be a string, inline dep table, or nested table{}",
                    section, selectorText,
                    with_restatement(section, selectorText, v))));
            }
            if (auto r = load_selector_dep_table(
                    section, out, selectorText, v.as_table()); !r)
                return r;
        }
        return {};
    };

    // Parse a dependency table (already obtained) into `out`. Factored out of
    // load_deps so the same logic serves both [dependencies] (via doc->get_table)
    // and [target.'cfg(...)'.dependencies] (a nested table the dotted getter
    // can't address).
    //
    // TWO NAMES, BECAUSE THEY ANSWER TWO QUESTIONS. `section` is the table's
    // name as a reader writes it, used in every message and recorded on each
    // edge (`DependencySpec::declaredIn`): `target.'cfg(env = "android")'.
    // dependencies` for a conditional table. `lookup` is the path the
    // explicit-namespace-table test builds (`is_namespace_table`), which a
    // conditional table has always resolved against `dependencies`; empty
    // means the same as `section`. Before the two were separated, a
    // conditional table was loaded under the name `dependencies`, so its
    // messages named the unconditional table.
    auto load_deps_table = [&](std::string_view section, auto& tt,
                               std::map<std::string, DependencySpec>& out,
                               std::string_view lookup = {})
        -> std::expected<void, ManifestError>
    {
        for (auto& [k, v] : tt) {
            // A string value is either a bare default-namespace selector or a
            // quoted dotted selector. Both go through the same exact parser;
            // quoted dotted syntax is retained only as a source-shape marker.
            if (v.is_string()) {
                auto selector = parse_dep_selector(section, k, k);
                if (!selector) return std::unexpected(selector.error());
                const bool quotedDotted = k.find('.') != std::string::npos;
                if (auto r = assign_dep(
                        section, out, *selector, v, quotedDotted, false); !r)
                    return r;
                continue;
            }

            if (!v.is_table()) {
                return std::unexpected(error(origin, std::format(
                    "[{}].{} must be a string (version) or table (path/version/...)", section, k)));
            }

            auto& sub = v.as_table();

            // (1') inline dep spec under the default namespace, e.g.
            //         frob = { path = "..." }     or
            //         "mcpplibs.cmdline" = { version = "0.0.2" }
            // The latter is the legacy quoted source shape, but carries the
            // same exact PackageId as every other selector surface.
            if (looks_like_inline_dep_spec(sub)) {
                auto selector = parse_dep_selector(section, k, k);
                if (!selector) return std::unexpected(selector.error());
                const bool quotedDotted = k.find('.') != std::string::npos;
                if (auto r = assign_dep(
                        section, out, *selector, v, quotedDotted, false); !r)
                    return r;
                continue;
            }

            // (2) namespaced or nested subtable.
            //
            // Explicit tables such as `[dependencies.acme]` are namespace
            // roots. Dotted keys inside the single dependency table are exact
            // selectors too: `capi.lua` means only `(capi, lua)`.
            if (is_namespace_table(lookup.empty() ? section : lookup, k)) {
                if (auto r = load_nested_dep_table(section, out, k, k, sub); !r)
                    return r;
            } else if (auto r = load_selector_dep_table(section, out, k, sub); !r) {
                return r;
            }
        }
        return {};
    };
    // A quoted dotted key that names a package beside its parent or a child of
    // its namespace in one table is the only spelling of the pair (mcpp#904).
    auto mark_required_quoting = [](std::map<std::string, DependencySpec>& deps) {
        for (auto& [key, spec] : deps) {
            if (!spec.legacyDottedKey) continue;
            spec.quotingRequired = std::ranges::any_of(deps, [&](auto const& other) {
                return other.first != key
                    && (other.first.starts_with(key + ".") || key.starts_with(other.first + "."));
            });
        }
    };
    // Every unconditional table of dependencies, in the one enumeration the
    // editor and the publish normalisation also walk
    // (mcpp.manifest.dependency_tables). A `[feature-deps.<feature>]` table is
    // loaded by the loader of `[dependencies]` and registers its feature
    // (Stage 2a).
    for (auto const& t : dependency_tables_in(std::as_const(doc->root()))) {
        const bool feature = t.kind == DependencyTableKind::Feature;
        auto& out = feature                              ? m.featureDeps[t.feature]
                  : t.kind == DependencyTableKind::Dev   ? m.devDependencies
                  : t.kind == DependencyTableKind::Build ? m.buildDependencies
                                                         : m.dependencies;
        if (auto r = load_deps_table(t.section(), *t.table, out); !r) return std::unexpected(r.error());
        mark_required_quoting(out);
        if (feature) m.featuresMap.try_emplace(t.feature, std::vector<std::string>{}); // register
    }

    // [toolchain] — platform → "pkg@version" map (docs/21)
    //
    // An entry is a managed spec (`"gcc@16.1.0"`) or a table (mcpp#755): a
    // toolchain named by path, or `configure = "build.mcpp"`. The table is
    // recorded in the string map as `path:<dir>` / `configure:build.mcpp`, so a
    // reader that only needs the spelling reads one string; the rest of the
    // table rides `localByPlatform` under the same key. `bootstrap` is not a
    // platform: it names the toolchain that builds the build programs.
    if (auto* tt = doc->get_table("toolchain")) {
        for (auto& [platform, val] : *tt) {
            if (platform == "bootstrap") {
                if (!val.is_string())
                    return std::unexpected(error(origin,
                        "[toolchain].bootstrap must be a managed spec like \"llvm@22.1.8\""));
                m.toolchain.bootstrap     = val.as_string();
                m.toolchain.bootstrapLine = static_cast<int>(val.position.line);
                continue;
            }
            // `{ package = "<spec>", companions = { … } }`: a managed spec
            // and the companions that replace the ones its payload declares
            // (SPEC-006 §2.9).
            if (val.is_table() && val.as_table().contains("package")) {
                auto stated = read_package_toolchain(val);
                if (!stated) return std::unexpected(error(origin,
                    std::format("[toolchain].{}: {}", platform, stated.error())));
                m.toolchain.byPlatform[platform] = stated->first;
                m.toolchain.lineByPlatform[platform] = static_cast<int>(val.position.line);
                if (!stated->second.empty())
                    m.toolchain.companionsByPlatform[platform] = std::move(stated->second);
                continue;
            }
            if (val.is_table()) {
                auto lt = read_local_toolchain(val);
                if (!lt) return std::unexpected(error(origin,
                    std::format("[toolchain].{}: {}", platform, lt.error())));
                m.toolchain.byPlatform[platform] = lt->configure
                    ? std::string("configure:build.mcpp") : "path:" + lt->path;
                m.toolchain.localByPlatform[platform] = std::move(*lt);
                continue;
            }
            if (!val.is_string()) {
                return std::unexpected(error(origin, std::format(
                    "[toolchain].{} must be a string like \"gcc@15.1.0\", or a "
                    "table `{{ path = \"<dir>\" }}` naming a toolchain by path", platform)));
            }
            m.toolchain.byPlatform[platform] = val.as_string();
            m.toolchain.lineByPlatform[platform] = static_cast<int>(val.position.line);
        }
    }

    // [build] — backend tunables
    if (auto v = doc->get_bool("build.static_stdlib")) m.buildConfig.staticStdlib = *v;
    if (auto v = doc->get_string("build.compiler_runtime_dir")) m.buildConfig.compilerRuntimeDir = *v;
    if (auto v = doc->get_bool("build.allow_host_libs")) m.buildConfig.allowHostLibs = *v;
    if (doc->contains("build.allow_host_tools")) {
        auto v = doc->get_string_array("build.allow_host_tools");
        if (!v) return std::unexpected(error(origin,
            "[build].allow_host_tools must be a list of tool names, e.g. [\"ninja\", \"patchelf\"]"));
        for (auto const& t : *v)
            if (t != "ninja" && t != "patchelf")
                return std::unexpected(error(origin, std::format(
                    "[build].allow_host_tools: '{}' is not a bootstrap tool; the tools are ninja and patchelf", t)));
        m.buildConfig.allowHostTools = *v;
        m.buildConfig.allowHostToolsStated = true;
    }
    if (doc->contains("build.offline")) {
        auto v = doc->get_bool("build.offline");
        if (!v) return std::unexpected(error(origin, "[build].offline must be true or false"));
        m.buildConfig.offline = *v;
    }
    // `[defines.<MACRO>]` — a finite assignment a consumer may write on an
    // edge. A bad declaration is kept and the build records `define-owner`.
    if (auto* defines = doc->get_table("defines")) {
        for (auto const& [name, val] : *defines) {
            if (!val.is_table()) {
                m.defineOwnerErrors.push_back(std::format(
                    "[defines.{}] is a table [define-owner]", name));
                continue;
            }
            auto parsed = parse_assignable_define(name, val.as_table());
            if (!parsed) m.defineOwnerErrors.push_back(std::move(parsed.error()));
            else m.assignableDefines.emplace(name, std::move(*parsed));
        }
    }
    // `[feature-mutex-groups.<group>]` and `[feature-mutex-groups.<gate>.<group>]`:
    // mutually exclusive feature groups. Owner errors are collected and refused
    // as `feature-mutex-group-owner`.
    if (auto* fmg = doc->get_table("feature-mutex-groups")) {
        for (auto const& [k, val] : *fmg) {
            if (!val.is_table()) {
                m.featureMutexGroupOwnerErrors.push_back(std::format(
                    "[feature-mutex-groups.{}] must be a table [feature-mutex-group-owner]", k));
                continue;
            }
            const auto& tbl = val.as_table();
            const bool anySubtable = std::ranges::any_of(tbl, [](const auto& kv) {
                return kv.second.is_table();
            });
            const bool anyNonTable = std::ranges::any_of(tbl, [](const auto& kv) {
                return !kv.second.is_table();
            });
            if (anySubtable && anyNonTable) {
                m.featureMutexGroupOwnerErrors.push_back(std::format(
                    "[feature-mutex-groups.{}] mixes group keys with gated subtables "
                    "[feature-mutex-group-owner]", k));
                continue;
            }
            if (anySubtable) {
                for (auto const& [subName, subVal] : tbl) {
                    const auto groupKey = std::format("{}.{}", k, subName);
                    const auto where = std::format("[feature-mutex-groups.{}]", groupKey);
                    auto parsed = parse_feature_mutex_group(where, subName, k, subVal.as_table());
                    if (!parsed) m.featureMutexGroupOwnerErrors.push_back(std::move(parsed.error()));
                    else m.featureMutexGroups.emplace(groupKey, std::move(*parsed));
                }
            } else {
                const auto where = std::format("[feature-mutex-groups.{}]", k);
                auto parsed = parse_feature_mutex_group(where, k, "", tbl);
                if (!parsed) m.featureMutexGroupOwnerErrors.push_back(std::move(parsed.error()));
                else m.featureMutexGroups.emplace(k, std::move(*parsed));
            }
        }
    }
    if (auto* decs = doc->get_table("decisions")) {
        parse_decisions_table(*decs, "", m);
    }
    // Module-graph-global dialect flags (issue #210) — see types.cppm
    // dialect_flags(); this key is the explicit escape hatch for flags the
    // known-list doesn't recognize yet.
    // [build] flags = [{ glob = "...", cflags/cxxflags/asmflags/defines }]
    // Per-glob compile flags (G4). An ARRAY of inline tables — TOML tables
    // are sorted maps, so only the array form can carry declaration order,
    // and order is the override semantics (later entries win via "last flag
    // wins"). Unknown keys are errors: closed grammar.
    //
    // #227: `[[build.flags]]` array-of-tables is accepted here too, with no
    // extra branching needed — libs/toml.cppm's AOT support
    // (open_array_of_tables) builds the exact same shape at this dotted path
    // (an Array of Table Values) that the inline form `flags = [{...}, ...]`
    // does, so `doc->get("build.flags")` and the loop below see one
    // representation regardless of which spelling was used in the source.
    // Declaration order is preserved by both (Array is a vector).
    if (auto* fv = doc->get("build.flags")) {
        if (!fv->is_array()) {
            return std::unexpected(error(origin,
                "[build].flags must be an array of inline tables "
                "(flags = [{ glob = \"...\", cxxflags = [...] }, ...]) "
                "or an array of tables ([[build.flags]] glob = \"...\")"));
        }
        if (auto err = parse_glob_flags_value(
                *fv, "[build].flags", m.buildConfig.globFlags)) {
            return std::unexpected(error(origin, *err));
        }
    }
    // [build] module_extensions — extra module-interface extensions. Parsed
    // BEFORE apply_defaults_and_infer runs, because the convention default for
    // `sources` is derived from it.
    if (auto v = doc->get_string_array("build.module_extensions")) {
        if (auto err = mcpp::validate_module_extensions(*v))
            return std::unexpected(error(origin, *err));
        m.buildConfig.moduleExtensions = *v;
    }
    // [build] accel — the accelerator backends and device architectures this
    // build targets. One spelling with the descriptor field and the diagnostic,
    // so what a user writes is what a refusal prints back at them.
    if (auto v = doc->get_string("build.accel")) m.buildConfig.accel = *v;
    // [build] build_program_timeout — seconds a build.mcpp may run; 0 = no
    // limit. `optional` is load-bearing: with a plain int, "absent" and
    // "explicitly 0" would be the same value, and every project that never
    // mentions the key would silently lose its run bound.
    if (auto* tv = doc->get("build.build_program_timeout")) {
        if (!tv->is_int()) {
            return std::unexpected(error(origin,
                "[build].build_program_timeout must be an integer number of "
                "seconds (0 = no limit)"));
        }
        auto secs = tv->as_int();
        if (secs < 0) {
            return std::unexpected(error(origin, std::format(
                "[build].build_program_timeout is {} seconds; it cannot be "
                "negative (0 = no limit)", secs)));
        }
        if (secs > std::numeric_limits<int>::max()) {
            return std::unexpected(error(origin, std::format(
                "[build].build_program_timeout is {} seconds, which does not "
                "fit in the deadline; use 0 for no limit", secs)));
        }
        m.buildConfig.buildProgramTimeoutSecs = static_cast<int>(secs);
    }
    // `jobs` accepts a number or "auto"; both arrive as text and are validated
    // where they are used, so a bad value warns at build time instead of making
    // the whole manifest unloadable. (A published package carrying an unknown
    // key must never break an older mcpp — same rule the dependency keys follow.)
    if (auto v = doc->get_string("build.bmi_schedule")) m.buildConfig.bmiSchedule = *v;
    if (auto v = doc->get_string("build.batch_fetch")) m.buildConfig.batchFetch = *v;
    if (auto v = doc->get_string("build.plan_locks")) m.buildConfig.planLocks = *v;
    if (auto v = doc->get_string("build.lock_wait")) m.buildConfig.lockWait = *v;
    if (auto v = doc->get_string("build.memory_threshold")) m.buildConfig.memoryThreshold = *v;
    else if (auto n = doc->get_int("build.memory_threshold")) m.buildConfig.memoryThreshold = std::to_string(*n);
    if (auto v = doc->get_string("build.private_fragment")) m.buildConfig.privateFragment = *v;
    if (auto v = doc->get_string("build.jobs")) m.buildConfig.jobs = *v;
    else if (auto n = doc->get_int("build.jobs")) m.buildConfig.jobs = std::to_string(*n);
    if (auto v = doc->get_string("build.default-profile")) m.buildConfig.defaultProfile = *v;
    else if (auto v = doc->get_string("build.profile"))   m.buildConfig.defaultProfile = *v;  // accepted alias
    if (auto v = doc->get_string("build.cache"))          m.buildConfig.cacheMode = *v;
    if (auto v = doc->get_string("build.compile_commands")) m.buildConfig.compileCommands = *v;
    // [build] platform-dependencies — see Manifest::platformDependencies.
    // Validated HERE (unlike `cache`) because the value set is one word and
    // there is nothing build-mode-specific about it to keep out of the
    // manifest layer.
    if (auto v = doc->get_string("build.platform-dependencies")) {
        if (*v != "refuse")
            return std::unexpected(error(origin, std::format(
                "[build] platform-dependencies = \"{}\" names no known "
                "policy. The only value is \"refuse\" — absent means "
                "platform dependencies are allowed, today's behaviour.", *v)));
        m.buildConfig.platformDependencies = *v;
    }
    // #519. Validated HERE rather than in prepare_build because the vocabulary
    // is closed and owned by mcpp: unlike `cache`, whose values interact with
    // a build mode resolved much later, "static" and "shared" are the whole
    // domain, and a typo that reaches the resolver would silently mean
    // "static".

    // [xlings] — the project's environment, in the vocabulary of xlings' project file. The table of
    // its packages is `[xlings.dependencies]`, xlings.toml's name, or `[xlings.workspace]`, the
    // earlier name of the same table (design 2026-12-18 D10): an entry names a package the
    // project uses and the version it uses it at, and mcpp both provisions it and declares it.
    // One manifest writes one of the two names.
    m.xlings.stated = doc->get_table("xlings") != nullptr;
    const auto* depsTable = doc->get_table("xlings.dependencies");
    const auto* earlierTable = doc->get_table("xlings.workspace");
    if (depsTable && earlierTable)
        return std::unexpected(error(origin,
            "[xlings.dependencies] and [xlings.workspace] are one table under two names (the second is "
            "its earlier name); write every entry under [xlings.dependencies]"));
    if (auto* wt = depsTable ? depsTable : earlierTable) {
        m.xlings.table = depsTable ? "dependencies" : "workspace";
        const std::string tableName = std::format("[xlings.{}]", m.xlings.table);
        // target → the spelling it was written under, so a duplicate can name
        // both rather than pick one.
        std::map<std::string, std::string> writtenAs;
        for (auto& [k, val] : *wt) {
            auto scoped = split_when(val);
            if (!scoped) return std::unexpected(error(origin,
                std::format("{} {}: {}", tableName, k, scoped.error())));
            auto vals = platform_values(*scoped->value);
            if (!vals) return std::unexpected(error(origin,
                std::format("{} {}: {}", tableName, k, vals.error())));
            // Every platform, for the descriptor emitter. Resolved per
            // platform rather than stored raw: the emitter wants the answer,
            // and `default` is part of producing it.
            for (auto plat : mcpp::toolchain::platform::xpkg_platforms) {
                auto v = value_for_platform(*vals, plat);
                if (!v) continue;
                auto e = make_xlings_entry(k, *v);
                if (!e) return std::unexpected(error(origin,
                    std::format("{} {}: {}", tableName, k, e.error())));
                m.xlings.workspaceByPlatform[std::string(plat)].push_back(e->address());
            }
            auto hostValue = value_for_platform(*vals, host_platform_key());
            if (!hostValue) continue;   // not declared on this host
            auto entry = make_xlings_entry(k, *hostValue);
            if (!entry) return std::unexpected(error(origin,
                std::format("{} {}: {}", tableName, k, entry.error())));
            if (auto prev = writtenAs.find(entry->target); prev != writtenAs.end())
                return std::unexpected(error(origin, std::format(
                    "{} names '{}' twice, as '{}' and as '{}'; "
                    "write it once", tableName, entry->target, prev->second, k)));
            writtenAs.emplace(entry->target, k);
            m.xlings.workspace[entry->target] = entry->pin();
            m.xlings.deps.push_back(entry->address());
            if (scoped->when != ToolWhen::Always)
                m.xlings.depWhen[entry->address()] = scoped->when;
            if (scoped->onRequest) m.xlings.onRequest.insert(entry->address());
        }
    }
    // `[feature-xlings.<feature>]` — the same table, gated on a feature of the
    // package that declared it.
    //
    // THE SPELLING IS `[feature-deps.<feature>]`'s, DELIBERATELY. A feature
    // that pulls in a package and a feature that pulls in a tool are the same
    // statement about the same feature, and inventing a second syntax for the
    // second would make an author learn a rule that buys nothing. The keys
    // differ because the things named differ: a package name there, an xim
    // address here.
    //
    // A FEATURE NAME THAT NO `[features]` DECLARES IS REPORTED. A
    // `[feature-xlings.hardwear]` activates for nobody and installs nothing,
    // and the tool it names is the one whose absence is hardest to diagnose:
    // the build succeeds and the device is simply never reachable.
    //
    // A warning rather than an error, on the same reasoning as the
    // `[features]` schema check above — it is surfaced for the ROOT manifest
    // before any dependency's is loaded, so a package may adopt a feature its
    // consumers' engines do not yet know without breaking them.
    if (auto* ft = doc->get_table("feature-xlings")) {
        for (auto& [feature, tbl] : *ft) {
            if (!m.featuresMap.contains(feature)) {
                std::string known;
                for (auto const& [f, _] : m.featuresMap) {
                    if (!known.empty()) known += ", ";
                    known += f;
                }
                m.schemaWarnings.push_back(std::format(
                    "[feature-xlings.{}] names a feature no [features] table "
                    "declares, so nothing it lists is ever installed. {}",
                    feature, known.empty()
                        ? std::string("This package declares no features.")
                        : std::format("Declared features: {}.", known)));
            }
            if (!tbl.is_table())
                return std::unexpected(error(origin, std::format(
                    "[feature-xlings.{}] must be a table of package = version",
                    feature)));
            for (auto& [k, val] : tbl.as_table()) {
                auto scoped = split_when(val);
                if (!scoped) return std::unexpected(error(origin, std::format(
                    "[feature-xlings.{}] {}: {}", feature, k, scoped.error())));
                auto vals = platform_values(*scoped->value);
                if (!vals) return std::unexpected(error(origin, std::format(
                    "[feature-xlings.{}] {}: {}", feature, k, vals.error())));
                auto hostValue = value_for_platform(*vals, host_platform_key());
                if (!hostValue) continue;   // not declared on this host
                auto entry = make_xlings_entry(k, *hostValue);
                if (!entry) return std::unexpected(error(origin, std::format(
                    "[feature-xlings.{}] {}: {}", feature, k, entry.error())));
                m.xlings.featureDeps[feature].push_back(entry->address());
                m.xlings.featurePins[entry->address()] = entry->pin();
                if (scoped->when != ToolWhen::Always)
                    m.xlings.depWhen[entry->address()] = scoped->when;
                if (scoped->onRequest) m.xlings.onRequest.insert(entry->address());
            }
        }
    }
    // `[xlings.overrides]` (mcpp#755): where a declared payload comes from on
    // this machine instead of the registry. Read for every manifest and
    // honoured only for the root of a build; a dependency's is refused where
    // the root is known.
    if (auto* ot = doc->get_table("xlings.overrides")) {
        for (auto& [k, val] : *ot) {
            auto o = read_xlings_override(k, val);
            if (!o) return std::unexpected(error(origin,
                std::format("[xlings.overrides] {}: {}", k, o.error())));
            if (auto prev = m.xlings.overrides.find(o->first);
                prev != m.xlings.overrides.end())
                return std::unexpected(error(origin, std::format(
                    "[xlings.overrides] names '{}' twice, as '{}' and as '{}'; "
                    "write it once", o->first, prev->second.key, k)));
            m.xlings.overrides.emplace(std::move(o->first), std::move(o->second));
        }
    }
    if (doc->contains("xlings.archives")) {
        auto v = doc->get_string_array("xlings.archives");
        if (!v) return std::unexpected(error(origin,
            "[xlings].archives must be a list of directories, e.g. [\"vendor/archives\"]"));
        m.xlings.archives = *v;
        m.xlings.archivesStated = true;
    }
    if (const auto* subos = doc->get("xlings.subos")) {
        m.xlings.subosDeclared = true;
        if (auto v = doc->get_string("xlings.subos")) m.xlings.subos = *v;
        else if (subos->is_table()) {
            // `subos = { path = "xlings.toml" }` (design 2026-12-18 D11): the SubOS a project file of
            // xlings declares, its default (`xlings.toml`) or a variant (`xlings.<name>.toml`),
            // beside it or below the manifest's directory.
            for (auto const& [k, _] : subos->as_table())
                if (k != "path")
                    return std::unexpected(error(origin, std::format(
                        "[xlings] subos = {{ ... }} has the key '{}'; it states `path`, the xlings.toml (or "
                        "xlings.<name>.toml) that declares the environment", k)));
            const auto path = doc->get_string("xlings.subos.path");
            const auto file = path ? std::filesystem::path(*path).filename().string() : std::string{};
            const bool named = file == "xlings.toml"
                || (file.starts_with("xlings.") && file.ends_with(".toml") && file.size() > 12);
            if (!path || path->empty() || !named)
                return std::unexpected(error(origin, std::format(
                    "[xlings] subos = {{ path = ... }} names {}; it names a project file of xlings: "
                    "\"xlings.toml\", or a variant \"xlings.<name>.toml\"",
                    path ? std::format("\"{}\"", *path) : std::string("nothing"))));
            m.xlings.subosFile = *path;
        } else {
            return std::unexpected(error(origin,
                "[xlings] subos is an environment's name (\"dev\"), or { path = \"xlings.toml\" }"));
        }
    }
    // `deps` is the pre-2026.9.3 spelling of the same statement. It is still
    // honoured, and reported: refusing it would reach a DEPENDENCY's manifest,
    // and a consumer that pinned an exact version of that package cannot edit
    // it. See .agents/docs/2026-09-03-xlings-workspace-as-the-one-table.md §2.4.
    if (auto* arr = doc->get("xlings.deps"); arr && arr->is_array()) {
        std::size_t i = 0;
        std::string replacement;
        // The table this manifest writes, or the canonical name when it writes neither (D10).
        const std::string table = m.xlings.table.empty() ? "dependencies" : m.xlings.table;
        for (auto& el : arr->as_array()) {
            auto r = resolve_host_value(el, host_platform_key());
            if (!r) return std::unexpected(error(origin,
                std::format("[xlings] deps[{}]: {}", i, r.error())));
            ++i;
            if (!*r) continue;
            const auto entry = parse_address(**r);
            // One package in both tables, said two ways, is refused. They are
            // provisioned in list order while the LAST wins the pin, so
            // accepting it would install one and resolve the other — the drift
            // this release removes, reached through the compatibility path.
            // Compared on the whole pin, not on the version: two namespaces at
            // one version are two packages sharing a name.
            if (auto pinned = m.xlings.workspace.find(entry.target);
                pinned != m.xlings.workspace.end() && pinned->second == entry.pin()) {
                // The same statement in both tables. Not an error and not two
                // entries: appending it again would ask xlings to install one
                // package twice, so only the advisory below is produced.
                replacement += "\n           " + entry.authored_line();
                continue;
            } else if (pinned != m.xlings.workspace.end()) {
                auto say = [](const std::string& p) {
                    return p.empty() ? std::string("unconstrained") : p;
                };
                return std::unexpected(error(origin, std::format(
                    "'{0}' is named in both [xlings] deps ({1}) and "
                    "[xlings.{3}] ({2}); keep the [xlings.{3}] line "
                    "and delete the other",
                    entry.target, say(entry.pin()), say(pinned->second), table)));
            }
            m.xlings.deps.push_back(**r);
            // Show the author the line to write, in the recommended spelling.
            replacement += "\n           " + entry.authored_line();
        }
        if (!replacement.empty())
            m.schemaWarnings.push_back(std::format(
                "[xlings] deps is superseded by [xlings.{0}] and will stop "
                "being read. It is honoured for now. Write instead:\n"
                "       [xlings.{0}]{1}", table, replacement));
    }
    // `envs` is refused. It was materialised into `.xlings.json` and read by
    // nobody: every `envs` consumer in xlings is either a program's own shim
    // record or a SubOS's provider sections, and neither is this shape. The
    // documentation described an effect that did not occur, which is why this
    // is an error rather than a warning — a key that does nothing is worse
    // when something claims it does.
    if (doc->get("xlings.envs"))
        return std::unexpected(error(origin,
            "[xlings.envs] is not read by anything and has been removed. It "
            "never reached the tool environment:\n"
            "       a program's environment is declared by its own package, "
            "and a SubOS's by that SubOS."));

    // Surface unsupported [build] keys instead of silently dropping them.
    // #296 is #131's footgun one section over: `[build] defines` on an mcpp
    // that did not know the key simply vanished, and the build then failed
    // much later with a module-graph divergence naming neither the key nor
    // the manifest. An unknown key in a section this central is always a typo
    // or a version mismatch, never an intentional no-op — so say so. Same
    // policy as [targets.<name>] above: a warning, an error under --strict.
    //
    // MUST stay in sync with the `doc->get_*("build.<key>")` reads above.
    // The keys of `[build]` are the registry's (mcpp.manifest.key_registry):
    // the third hand-written copy of this list had drifted twice before it
    // was derived (#540).
    const auto kKnownBuildKeys = registry_keys("build");
    if (auto* bt = doc->get_table("build")) {
        for (auto& [key, _] : *bt) {
            bool known = false;
            for (auto k : kKnownBuildKeys) if (key == k) { known = true; break; }
            if (!known) {
                // THE LIST IN THE MESSAGE IS THE SAME LIST. It used to be a
                // THIRD hand-written copy and had already drifted from both
                // others: it named neither `jobs` nor `bmi_schedule`, while
                // `kKnownBuildKeys` carried a `schedule` that nothing reads and
                // omitted the `bmi_schedule` the parser actually looks for.
                //
                // The user-visible result was the worst possible one: writing
                // the documented `bmi_schedule = "on"` produced
                //   [build] has unsupported key 'bmi_schedule' (ignored)
                // which is FALSE — it is read a few lines above — so the only
                // way to turn the feature on told you it had been ignored,
                // while the typo `schedule` was accepted in silence.
                std::string supported;
                for (auto k : kKnownBuildKeys) {
                    if (!supported.empty()) supported += ", ";
                    supported += k;
                }
                m.schemaWarnings.push_back(std::format(
                    "[build] has unsupported key '{}' (ignored). Supported keys: {}.",
                    key, supported));
            }
        }
    }

    for (auto const& flag : m.buildConfig.cxxflags) {
        if (starts_with_std_flag(flag)) {
            return std::unexpected(error(origin,
                std::format("build.cxxflags contains '{}'; use [package].standard to configure the C++ language standard",
                            flag)));
        }
    }

    // [runtime] — launch-time requirements.
    if (auto v = doc->get_string_array("runtime.library_dirs")) {
        for (auto& s : *v) m.runtimeConfig.libraryDirs.emplace_back(s);
    }
    if (auto v = doc->get_string_array("runtime.dlopen_libs"))
        m.runtimeConfig.dlopenLibs = *v;
    if (auto v = doc->get_string_array("runtime.capabilities"))
        m.runtimeConfig.capabilities = *v;
    if (auto v = doc->get_string_array("runtime.provides"))
        m.runtimeConfig.provides = *v;
    auto read_runtime_paths = [&](std::string_view key,
                                  std::vector<std::filesystem::path>& out) {
        if (auto v = doc->get_string_array(key))
            for (auto& s : *v) out.emplace_back(s);
    };
    if (auto v = doc->get_string_array("runtime.libraries"))
        m.runtimeConfig.linkIntent.libraries = *v;
    read_runtime_paths("runtime.link_library_dirs",
                       m.runtimeConfig.linkIntent.linkLibraryDirs);
    read_runtime_paths("runtime.transitive_needed_dirs",
                       m.runtimeConfig.linkIntent.transitiveNeededDirs);
    read_runtime_paths("runtime.runtime_search_dirs",
                       m.runtimeConfig.linkIntent.runtimeSearchDirs);
    if (auto v = doc->get_string_array("runtime.frameworks"))
        m.runtimeConfig.linkIntent.frameworks = *v;
    read_runtime_paths("runtime.deploy_files",
                       m.runtimeConfig.linkIntent.deployFiles);

    auto table_string = [&](const t::Table& table, std::string_view key,
                            std::string& out) -> bool {
        auto it = table.find(std::string(key));
        if (it == table.end()) return true;
        if (!it->second.is_string()) return false;
        out = it->second.as_string();
        return true;
    };
    // `runtime.deploy` (#615; the entry grammar of design 2026-11-16 §4.1): a
    // string, which is `{ from = <string> }`, or a `{ from, to, name }` table.
    // See manifest::DeployEntry and the matching branch of the descriptor reader.
    if (auto* deploy = doc->get("runtime.deploy")) {
        auto entries = read_file_entries(*deploy, "runtime.deploy");
        if (!entries) return std::unexpected(error(origin, entries.error()));
        for (auto& e : *entries) m.runtimeConfig.linkIntent.deploy.push_back(std::move(e));
    }
    if (auto* requirements = doc->get("runtime.requirements")) {
        if (!requirements->is_array()) {
            return std::unexpected(error(origin,
                "runtime.requirements must be an array of tables"));
        }
        std::size_t index = 0;
        for (auto const& value : requirements->as_array()) {
            ++index;
            if (!value.is_table()) {
                return std::unexpected(error(origin, std::format(
                    "runtime.requirements[{}] must be a table", index)));
            }
            RuntimeRequirement requirement;
            auto const& table = value.as_table();
            for (auto const& [key, _] : table) {
                if (key != "kind" && key != "value" && key != "phase"
                    && key != "required" && key != "discovery") {
                    return std::unexpected(error(origin, std::format(
                        "runtime.requirements[{}] has unsupported key '{}'",
                        index, key)));
                }
            }
            if (!table_string(table, "kind", requirement.kind)
                || !table_string(table, "value", requirement.value)
                || !table_string(table, "phase", requirement.phase)) {
                return std::unexpected(error(origin, std::format(
                    "runtime.requirements[{}] kind/value/phase must be strings",
                    index)));
            }
            table_string(table, "discovery", requirement.discovery);
            if (auto it = table.find("required"); it != table.end()) {
                if (!it->second.is_bool()) {
                    return std::unexpected(error(origin, std::format(
                        "runtime.requirements[{}].required must be a boolean",
                        index)));
                }
                requirement.required = it->second.as_bool();
            }
            if (requirement.kind.empty() || requirement.value.empty()) {
                return std::unexpected(error(origin, std::format(
                    "runtime.requirements[{}] requires non-empty kind and value",
                    index)));
            }
            if (requirement.phase != "link" && requirement.phase != "run") {
                return std::unexpected(error(origin, std::format(
                    "runtime.requirements[{}].phase must be 'link' or 'run'",
                    index)));
            }
            m.runtimeConfig.requirements.push_back(std::move(requirement));
        }
    }
    if (auto* artifacts = doc->get("runtime.artifacts")) {
        if (!artifacts->is_array()) {
            return std::unexpected(error(origin,
                "runtime.artifacts must be an array of tables"));
        }
        std::size_t index = 0;
        for (auto const& value : artifacts->as_array()) {
            ++index;
            if (!value.is_table()) {
                return std::unexpected(error(origin, std::format(
                    "runtime.artifacts[{}] must be a table", index)));
            }
            RuntimeArtifact artifact;
            std::string path;
            auto const& table = value.as_table();
            for (auto const& [key, _] : table) {
                // THIS IS A CLOSED WHITELIST: an unrecognised key is an error here,
                // unlike the published xpkg descriptor, whose reader collects
                // and skips one. The two readers differ on purpose — a typo in
                // a hand-written manifest should be loud — but it means adding
                // a key to THIS table is a compatibility event: an mcpp that
                // predates the key refuses the whole manifest rather than
                // ignoring the field. See the accelerator design's RK-2.
                if (key != "role" && key != "path" && key != "provenance"
                    && key != "abi" && key != "accel" && key != "digest"
                    && key != "host_fingerprint") {
                    return std::unexpected(error(origin, std::format(
                        "runtime.artifacts[{}] has unsupported key '{}'",
                        index, key)));
                }
            }
            if (!table_string(table, "role", artifact.role)
                || !table_string(table, "path", path)
                || !table_string(table, "provenance", artifact.provenance)
                || !table_string(table, "abi", artifact.abi)
                || !table_string(table, "accel", artifact.accel)
                || !table_string(table, "digest", artifact.digest)
                || !table_string(table, "host_fingerprint",
                                 artifact.hostFingerprint)) {
                return std::unexpected(error(origin, std::format(
                    "runtime.artifacts[{}] fields must be strings", index)));
            }
            if (artifact.role.empty() || path.empty()
                || artifact.provenance.empty()) {
                return std::unexpected(error(origin, std::format(
                    "runtime.artifacts[{}] requires role, path, and provenance",
                    index)));
            }
            artifact.path = std::move(path);
            m.runtimeConfig.artifacts.push_back(std::move(artifact));
        }
    }
    // [runtime.<capability>] provider = "<pkg>" — explicit provider override.
    //
    // The same pass reports an unsupported FLAT key. `[build]`,
    // `[target.<triple>]` and `[target.<pred>.build]` have each reported one
    // since #418/#249/#544, under a rule this file states plainly: an
    // unsupported key is REPORTED, not dropped, because a key that looks
    // plausible and does nothing is the worst thing a configuration file can
    // contain. `[runtime]` was read the same way and swept by nobody.
    //
    // SUB-TABLES ARE SKIPPED, for the reason the `[target.<triple>]` sweep
    // gives: they are a channel, not a typo. Here every `[runtime.<capability>]`
    // names a capability whose spelling this file cannot know.
    static constexpr std::string_view kKnownRuntimeKeys[] = {
        "artifacts", "capabilities", "deploy", "deploy_files", "dlopen_libs", "frameworks",
        "libraries", "library_dirs", "link_library_dirs", "provides",
        "requirements", "runtime_search_dirs", "transitive_needed_dirs",
    };
    if (auto* rt = doc->get_table("runtime"); rt && !rt->empty()) {
        for (auto& [rk, rv] : *rt) {
            if (!rv.is_table()) {
                if (std::ranges::find(kKnownRuntimeKeys, rk) == std::ranges::end(kKnownRuntimeKeys)) {
                    std::string supported;
                    for (auto k : kKnownRuntimeKeys) {
                        if (!supported.empty()) supported += ", ";
                        supported += k;
                    }
                    m.schemaWarnings.push_back(std::format(
                        "[runtime] has unsupported key '{}' (ignored). Supported "
                        "keys: {}. A [runtime.<capability>] table declares a "
                        "provider override and is not a key.", rk, supported));
                }
                continue;  // flat keys handled above
            }
            auto& tt = rv.as_table();
            if (auto it = tt.find("provider"); it != tt.end() && it->second.is_string())
                m.runtimeConfig.providerOverrides[rk] = it->second.as_string();
        }
    }

    // [resources] — metadata and assets compiled into the artifact (mcpp#365).
    // See types.cppm for why the section is not named after Windows and why it
    // is not conditionable.
    if (auto v = doc->get_string("resources.icon"))          m.resources.icon = *v;
    if (auto v = doc->get_string_array("resources.files"))
        for (auto& s : *v) m.resources.files.emplace_back(s);
    if (auto v = doc->get_string_array("resources.extra-inputs"))
        for (auto& s : *v) m.resources.extraInputs.emplace_back(s);
    if (auto* res = doc->get_table("resources"); res && !res->empty()) {
        // `version-info` is two things by design: `= false` opts out, and a
        // `[resources.version-info]` table both opts IN and supplies overrides.
        if (auto it = res->find("version-info"); it != res->end()) {
            if (it->second.is_bool()) {
                m.resources.versionInfo = it->second.as_bool();
            } else if (it->second.is_table()) {
                m.resources.versionInfo = true;
                auto& vi = it->second.as_table();
                auto str = [&](const char* k, std::string& dst) {
                    if (auto f = vi.find(k); f != vi.end() && f->second.is_string())
                        dst = f->second.as_string();
                };
                str("company",           m.resources.info.company);
                str("product",           m.resources.info.product);
                str("description",       m.resources.info.description);
                str("copyright",         m.resources.info.copyright);
                str("original-filename", m.resources.info.originalFilename);
                str("internal-name",     m.resources.info.internalName);
                static constexpr std::string_view kKnownVersionInfoKeys[] = {
                    "company", "product", "description", "copyright",
                    "original-filename", "internal-name",
                };
                for (auto& [k, _] : vi) {
                    bool known = false;
                    for (auto kk : kKnownVersionInfoKeys) if (k == kk) { known = true; break; }
                    if (!known)
                        m.schemaWarnings.push_back(std::format(
                            "[resources.version-info] has unsupported key '{}' (ignored). "
                            "Fields: company, product, description, copyright, "
                            "original-filename, internal-name.", k));
                }
            } else {
                return std::unexpected(error(origin,
                    "[resources].version-info must be a boolean (`false` to opt out) "
                    "or a [resources.version-info] table of overrides"));
            }
        }
        static constexpr std::string_view kKnownResourceKeys[] = {
            "icon", "files", "extra-inputs", "version-info",
        };
        for (auto& [k, _] : *res) {
            bool known = false;
            for (auto kk : kKnownResourceKeys) if (k == kk) { known = true; break; }
            if (!known)
                m.schemaWarnings.push_back(std::format(
                    "[resources] has unsupported key '{}' (ignored). Keys: icon, "
                    "files, extra-inputs, version-info.", k));
        }
    }

    // [test] — which files are test programs (#634 A5), and the code page
    // they run in on Windows.
    //
    // Two keys. A suite compiled from several sources is a package of its own,
    // as any program that must diverge from its siblings is (see `Target`);
    // what a project could not say before was only WHERE its test programs
    // are, which mattered once `tests/` belonged to another build system.
    // A wrong type is an error, because the author's value is in front of
    // them; an unknown key is a warning, so a manifest written for a later
    // mcpp still loads on this one.
    if (auto* testValue = doc->get("test"); testValue && !testValue->is_table()) {
        return std::unexpected(error(origin,
            "[test] must be a table, e.g. [test] discover = [\"tests/**/*.cpp\"]"));
    }
    if (auto* tt = doc->get_table("test")) {
        for (auto& [key, value] : *tt) {
            if (key == "windows_code_page") {
                // A test exercises the code it links, and that code may run in
                // a declared code page (mcpp.exe does): the test program has to
                // be able to say the same, or it measures another environment.
                if (!value.is_string())
                    return std::unexpected(error(origin,
                        "[test] windows_code_page must be a string"));
                const std::string v = value.as_string();
                if (auto list = windows_code_page_problem(v); !list.empty())
                    return std::unexpected(error(origin, std::format(
                        "[test] windows_code_page = \"{}\" is not one of {}", v, list)));
                m.testWindowsCodePage = v;
                continue;
            }
            if (key == "windows_long_paths") {
                if (!value.is_bool())
                    return std::unexpected(error(origin,
                        "[test] windows_long_paths must be true or false"));
                m.testWindowsLongPaths = value.as_bool();
                continue;
            }
            // Design 2026-10-26 §24.4 item 6: the beginning every discovered
            // test program takes from a dependency's entry target, and the
            // symbol each test image is entered at. Each test file still has a
            // name of its own, so `main` here is only ever `{ from }`.
            if (key == "main") {
                const bool accepted = value.is_table() && value.as_table().size() == 1
                    && value.as_table().contains("from")
                    && value.as_table().at("from").is_string();
                if (!accepted)
                    return std::unexpected(error(origin,
                        "[test] main is `{ from = \"<dependency>/<entry>\" }`: the entry "
                        "target of a dependency that every discovered test program begins "
                        "in, each test file then being an ordinary source of its program"));
                const std::string from = value.as_table().at("from").as_string();
                if (auto msg = main_from_problem(from); !msg.empty())
                    return std::unexpected(error(origin, "[test] main: " + msg));
                m.testMainFrom = from;
                continue;
            }
            if (key == "start") {
                if (!value.is_string())
                    return std::unexpected(error(origin,
                        "[test] start must be a string, the symbol each test image is entered at"));
                if (auto msg = start_symbol_problem(value.as_string()); !msg.empty())
                    return std::unexpected(error(origin, "[test] start: " + msg));
                m.testStart = value.as_string();
                continue;
            }
            if (key == "programs") {
                if (!value.is_string() || (value.as_string() != "file" && value.as_string() != "directory"
                                           && value.as_string() != "package"))
                    return std::unexpected(error(origin,
                        "[test] programs is \"file\" (a test program per file, the default), "
                        "\"directory\" (the files of one directory are one program) or \"package\" "
                        "(the files the package discovers are one program)"));
                m.testPrograms = value.as_string();
                continue;
            }
            if (key == "store") {
                if (!value.is_string() || value.as_string().empty())
                    return std::unexpected(error(origin,
                        "[test] store is a directory relative to the project, or \"none\""));
                m.testStore = value.as_string();
                continue;
            }
            if (key == "split") {
                if (!value.is_string() || (value.as_string() != "file" && value.as_string() != "case"
                                           && value.as_string() != "none" && value.as_string() != "auto"))
                    return std::unexpected(error(origin,
                        "[test] split is \"file\" (a process per file of a program's cases, the default), "
                        "\"case\" (a process per case), \"auto\" (a process per file, and a file the run "
                        "store measured longer than its share divided into groups of its cases) or \"none\" "
                        "(one process)"));
                m.testSplit = value.as_string();
                continue;
            }
            if (key == "link") {
                if (!value.is_string() || (value.as_string() != "used" && value.as_string() != "objects"))
                    return std::unexpected(error(origin,
                        "[test] link is \"used\" (the linker keeps what a test reaches, the default) or "
                        "\"objects\" (every object whole)"));
                m.testLink = value.as_string();
                continue;
            }
            if (key == "features") {
                // A feature the package does not declare is refused, as
                // `--features` refuses it: the table is read only when this
                // package is tested, so no consumer's engine reads it.
                bool listOk = value.is_array();
                if (listOk)
                    for (auto& e : value.as_array())
                        if (!e.is_string() || e.as_string().empty()) { listOk = false; break; }
                if (!listOk)
                    return std::unexpected(error(origin,
                        "[test] features must be an array of feature names, e.g. [\"ktx2\"]"));
                m.testFeatures.clear();
                for (auto& e : value.as_array()) {
                    const auto& f = e.as_string();
                    if (!m.featuresMap.contains(f)) {
                        std::string known;
                        for (auto const& [name, _] : m.featuresMap) {
                            if (name == "default") continue;
                            known += (known.empty() ? "" : ", ") + name;
                        }
                        return std::unexpected(error(origin, std::format(
                            "[test] features names '{}', which [features] does not declare{}", f,
                            known.empty() ? std::string("; this package declares no features")
                                          : std::format(" (declared: {})", known))));
                    }
                    if (std::ranges::find(m.testFeatures, f) == m.testFeatures.end())
                        m.testFeatures.push_back(f);
                }
                continue;
            }
            if (key == "files") {
                auto entries = read_file_entries(value, "[test] files");
                if (!entries) return std::unexpected(error(origin, entries.error()));
                m.testFiles = std::move(*entries);
                continue;
            }
            if (key != "discover") {
                m.schemaWarnings.push_back(std::format(
                    "[test] has unsupported key '{}' (ignored). Supported keys: "
                    "discover, features, files, link, main, programs, split, start, store, windows_code_page, "
                    "windows_long_paths.", key));
                continue;
            }
            bool ok = value.is_array();
            if (ok) {
                for (auto& e : value.as_array())
                    if (!e.is_string() || e.as_string().empty()) { ok = false; break; }
            }
            if (!ok) {
                return std::unexpected(error(origin,
                    "[test] discover must be an array of non-empty glob strings, "
                    "e.g. [\"tests/**/*.cpp\", \"!tests/fixtures/**\"]; an empty "
                    "array discovers no test"));
            }
            m.testDiscover.clear();
            for (auto& e : value.as_array()) m.testDiscover.push_back(e.as_string());
            m.testDiscoverDeclared = true;
        }
    }

    // [hooks] — project build lifecycle commands (#496). Parsed HERE rather
    // than by the module that runs them, for the reason Appendix A of
    // docs/04-mcpp-toml.md states: mcpp.toml has one grammar and one parser.
    // A second reader of the same file would report ITS syntax errors in its
    // own vocabulary — a typo in [package] arriving as "invalid hook
    // configuration" — and would sit outside the warning/--strict policy every
    // other section is subject to.
    if (auto* hooksValue = doc->get("hooks");
        hooksValue && !hooksValue->is_table()) {
        return std::unexpected(error(origin,
            "[hooks] must be a table of lifecycle commands"));
    }
    if (auto* ht = doc->get_table("hooks")) {
        // Bounded above as well as below: the value becomes a
        // std::chrono::seconds deadline, and "a timeout so large it is not
        // one" is a mistake worth naming rather than honouring. One constant,
        // used by both the table-level default and the per-event override, so
        // the two cannot disagree about what they accept.
        constexpr std::int64_t kMaxHookTimeout = 24 * 60 * 60;

        // Values are the author's own and visible in front of them: a wrong
        // type is an error, not a silent default. An unrecognised KEY is a
        // warning (--strict makes it an error), same split as [build] — so a
        // manifest written for a later mcpp still loads on this one.
        //
        // A command is a string or a table. `spanning` says which INTERVAL the
        // event names, and that decides which table keys exist: a self-closing
        // interval can be bounded (`timeout_seconds`) but can never be
        // restarted (`loop`), and a spanning one is the reverse. A key offered
        // to the wrong event is an error naming the right one — accepted and
        // ignored, it would read as "the feature does not work".
        auto read_command = [&](std::string_view key, HookCommand& out,
                                bool spanning) -> std::optional<ManifestError> {
            auto it = ht->find(key);
            if (it == ht->end()) return std::nullopt;

            auto const& value = it->second;
            if (value.is_string()) {
                if (value.as_string().empty())
                    return error(origin, std::format(
                        "[hooks].{} must be a non-empty command string", key));
                out.cmd = value.as_string();
                return std::nullopt;
            }
            if (!value.is_table())
                return error(origin, std::format(
                    "[hooks].{} must be a command string or a table with `cmd`",
                    key));

            auto const& t = value.as_table();
            auto ci = t.find("cmd");
            if (ci == t.end() || !ci->second.is_string()
                || ci->second.as_string().empty())
                return error(origin, std::format(
                    "[hooks].{}.cmd must be a non-empty command string", key));
            out.cmd = ci->second.as_string();

            if (auto ti = t.find("timeout_seconds"); ti != t.end()) {
                if (spanning)
                    return error(origin, std::format(
                        "[hooks].{}.timeout_seconds does not apply: this "
                        "command runs for as long as the build, which bounds "
                        "it", key));
                if (!ti->second.is_int() || ti->second.as_int() <= 0
                    || ti->second.as_int() > kMaxHookTimeout)
                    return error(origin, std::format(
                        "[hooks].{}.timeout_seconds must be a positive integer "
                        "(seconds, at most {})", key, kMaxHookTimeout));
                out.timeoutSeconds = static_cast<int>(ti->second.as_int());
            }
            if (auto li = t.find("loop"); li != t.end()) {
                if (!spanning)
                    return error(origin, std::format(
                        "[hooks].{}.loop does not apply: this command's "
                        "interval ends when it exits, so there is nothing to "
                        "restart. `during_build` is the event that spans the "
                        "build", key));
                if (!li->second.is_bool())
                    return error(origin,
                        std::format("[hooks].{}.loop must be a boolean", key));
                out.loop = li->second.as_bool();
            }

            static constexpr std::string_view kSelfClosingKeys[] = {
                "cmd", "timeout_seconds" };
            static constexpr std::string_view kSpanningKeys[] = { "cmd", "loop" };
            for (auto& [k, _] : t) {
                bool known = false;
                if (spanning) {
                    for (auto kk : kSpanningKeys) if (k == kk) known = true;
                } else {
                    for (auto kk : kSelfClosingKeys) if (k == kk) known = true;
                }
                if (!known)
                    m.schemaWarnings.push_back(std::format(
                        "[hooks].{} has unsupported key '{}' (ignored). Keys: {}.",
                        key, k, spanning ? "cmd, loop" : "cmd, timeout_seconds"));
            }
            return std::nullopt;
        };
        for (auto [key, out, spanning] : std::initializer_list<
                 std::tuple<std::string_view, HookCommand*, bool>>{
                 {"build_start",    &m.hooks.buildStart,    false},
                 {"build_failed",   &m.hooks.buildFailed,   false},
                 {"build_finished", &m.hooks.buildFinished, false},
                 {"during_build",   &m.hooks.duringBuild,   true}}) {
            if (auto e = read_command(key, *out, spanning))
                return std::unexpected(*e);
        }

        if (auto it = ht->find("timeout_seconds"); it != ht->end()) {
            if (!it->second.is_int() || it->second.as_int() <= 0
                || it->second.as_int() > kMaxHookTimeout)
                return std::unexpected(error(origin, std::format(
                    "[hooks].timeout_seconds must be a positive integer "
                    "(seconds, at most {})", kMaxHookTimeout)));
            m.hooks.timeoutSeconds = static_cast<int>(it->second.as_int());
        }

        for (auto [key, out] : std::initializer_list<
                 std::pair<std::string_view, bool*>>{
                 {"enabled",     &m.hooks.enabled},
                 {"side_effect", &m.hooks.sideEffect}}) {
            auto it = ht->find(key);
            if (it == ht->end()) continue;
            if (!it->second.is_bool())
                return std::unexpected(error(origin, std::format(
                    "[hooks].{} must be a boolean", key)));
            *out = it->second.as_bool();
        }

        // THE EXPERIMENTAL GATE, AND THE WHOLE OF IT.
        //
        // `[hooks]` is experimental, so it may not decide whether a build
        // succeeded. Asking for `side_effect = true` is refused rather than
        // downgraded, because the two possible silent behaviours are both
        // worse than an error: honouring it ships an experimental feature with
        // a veto over every build, and ignoring it leaves a project believing
        // its build is gated on a notifier when nothing is.
        //
        // Everything under this line already implements both values. Deleting
        // this block is what promoting the feature consists of.
        if (m.hooks.sideEffect)
            return std::unexpected(error(origin,
                "[hooks].side_effect = true is not available yet: [hooks] is "
                "experimental and cannot decide whether a build succeeded. A "
                "failing hook is reported as a warning and the build keeps its "
                "own result. Remove the key (the default is false) — it is "
                "reserved so that manifests do not have to change when the "
                "feature is promoted."));

        static constexpr std::string_view kKnownHookKeys[] = {
            "build_start", "build_failed", "build_finished", "during_build",
            "timeout_seconds", "enabled", "side_effect",
        };
        for (auto& [k, _] : *ht) {
            bool known = false;
            for (auto kk : kKnownHookKeys) if (k == kk) { known = true; break; }
            if (!known)
                m.schemaWarnings.push_back(std::format(
                    "[hooks] has unsupported key '{}' (ignored). Keys: "
                    "build_start, build_failed, build_finished, during_build, "
                    "timeout_seconds, enabled, side_effect.", k));
        }
    }

    // [platform] — the section that makes a package a PLATFORM (SPEC-013;
    // design 2026-10-28 §4): the configuration of a class of targets, read
    // by the engine before the toolchain is decided. And [host] — the
    // platform of the host graph (§6.1).
    if (auto* pt = doc->get_table("platform")) {
        mcpp::manifest::platform::Reader rd{origin, mcpp::manifest::platform::Tier::Platform,
                                            &m.schemaWarnings};
        auto st = rd.statement(*pt);
        if (!st) return std::unexpected(error(origin, st.error()));
        if (!st->targets.set && st->providers.empty())
            return std::unexpected(error(origin,
                "[platform] names the targets it serves: targets = [\"<triple>\", ...], or its "
                "providers: [[platform.provider]] serves = [...]"));
        // The rows it defines and the providers it states, checked against the
        // rows as the engine reads them (SPEC-016 §5).
        auto findings = mcpp::manifest::platform::check_statement(
            *st, mcpp::manifest::platform::platform_name(m.package.name));
        if (!findings.errors.empty())
            return std::unexpected(error(origin, findings.errors.front()));
        for (auto& w : findings.warnings) m.schemaWarnings.push_back(std::move(w));
        m.platform = std::move(*st);
        m.platformDeclared = true;
    }
    if (auto* ht = doc->get_table("host")) {
        mcpp::manifest::platform::Reader rd{origin, mcpp::manifest::platform::Tier::Manifest,
                                            &m.schemaWarnings};
        auto ov = rd.override_(*ht, "");
        if (!ov) return std::unexpected(error(origin, ov.error()));
        m.hostPlatform = std::move(*ov);
    }
    // [defaults."<capability>"] — the provider of a required capability when
    // nothing else provides it (mcpp#911 G7): `<selector> = "<package>@<version>"`
    // or a dependency table, the selector a target selector (`linux`,
    // `cfg(os = "freebsd")`, a triple, `*`).
    if (auto* dt = doc->get_table("defaults")) {
        mcpp::manifest::platform::Reader rd{origin, mcpp::manifest::platform::Tier::Manifest,
                                            &m.schemaWarnings};
        for (auto const& [cap, body] : *dt) {
            if (!body.is_table())
                return std::unexpected(error(origin, std::format(
                    "[defaults.\"{}\"] must be a table of <target selector> = <package>, for example "
                    "linux = \"openkal-linux@^0.25\"", cap), body.position));
            for (auto const& [sel, v] : body.as_table()) {
                auto r = rd.ref(v, std::format("[defaults.\"{}\"].{}", cap, toml_header_key(sel)), false, false);
                if (!r) return std::unexpected(error(origin, r.error(), v.position));
                m.capabilityDefaults.push_back({ cap, sel, std::move(*r), static_cast<int>(v.position.line) });
            }
        }
    }

    // [lib] — library root convention (cargo-style).
    if (auto v = doc->get_string("lib.path")) {
        m.lib.path = *v;
    }
    // Reported like `[build]` and `[package]` do (#734, E12). Before this a
    // misspelt `path` was accepted without a word, and the lib root silently
    // fell back to the convention.
    if (auto* lt = doc->get_table("lib")) {
        for (auto& [key, ignored] : *lt) {
            (void)ignored;
            if (key == "path") continue;
            m.schemaWarnings.push_back(std::format(
                "[lib] has unsupported key '{}' (ignored). Supported keys: path.", key));
        }
    }

    // [pack] — `mcpp pack` configuration. See docs/10-pack-and-release.md.
    if (auto v = doc->get_string("pack.default_mode")) {
        const auto& s = *v;
        if (s != "system" && s != "vendored" && s != "self-contained" && s != "static"
            && s != "bundle-project" && s != "bundle-all") {
            return std::unexpected(error(origin, std::format(
                "[pack].default_mode = '{}' invalid; expected 'system' | 'vendored' | "
                "'self-contained' | 'static' (aliases: 'bundle-project', 'bundle-all')", s)));
        }
        m.packConfig.defaultMode = s;
    }
    if (auto v = doc->get_bool("pack.strip"))
        m.packConfig.strip = *v;
    if (auto v = doc->get_string("pack.debug_symbols"))
        m.packConfig.debugSymbols = *v;
    if (auto v = doc->get_string_array("pack.include"))
        m.packConfig.include = *v;
    if (auto v = doc->get_string_array("pack.exclude"))
        m.packConfig.exclude = *v;
    // [pack.bundle-project] sub-table for fine-grained PEP 600 overrides.
    if (auto v = doc->get_string_array("pack.bundle-project.also_skip"))
        m.packConfig.alsoSkip = *v;
    if (auto v = doc->get_string_array("pack.bundle-project.force_bundle"))
        m.packConfig.forceBundle = *v;
    // The three axes' defaults, the signer and `universal` (SPEC-014). The
    // values are checked where the command reads them, with the flags that
    // take the same words.
    // A string or a list, `"static,shared"` as `--linkage` takes it.
    {
        std::vector<std::string> linkage;
        if (auto v = doc->get_string("pack.linkage")) {
            for (std::size_t at = 0; at <= v->size();) {
                const auto comma = std::min(v->find(',', at), v->size());
                linkage.push_back(v->substr(at, comma - at));
                at = comma + 1;
            }
        } else if (auto a = doc->get_string_array("pack.linkage")) linkage = *a;
        for (auto const& form : linkage)
            if (form != "static" && form != "shared")
                return std::unexpected(error(origin, std::format(
                    "[pack].linkage = '{}' invalid; expected 'static' | 'shared'", form)));
        m.packConfig.linkage = std::move(linkage);
    }
    if (auto v = doc->get_string("pack.toolchains")) m.packConfig.toolchains = { *v };
    else if (auto a = doc->get_string_array("pack.toolchains")) m.packConfig.toolchains = *a;
    if (auto v = doc->get_string("pack.features")) m.packConfig.features = { *v };
    else if (auto a = doc->get_string_array("pack.features")) m.packConfig.features = *a;
    // `[pack] format` and `[pack] systems`: a string or a list (design
    // 2026-10-29 §4.1, §4.6), checked with the flags that take the same words.
    if (auto v = doc->get_string("pack.format")) m.packConfig.format = { *v };
    else if (auto a = doc->get_string_array("pack.format")) m.packConfig.format = *a;
    if (auto v = doc->get_string("pack.systems")) m.packConfig.systems = { *v };
    else if (auto a = doc->get_string_array("pack.systems")) m.packConfig.systems = *a;
    if (auto v = doc->get_string("pack.compress")) m.packConfig.compress = *v;
    if (auto v = doc->get_string_array("pack.sign")) {
        if (v->empty())
            return std::unexpected(error(origin, std::string(
                "[pack].sign is an argv, `{}` the file signed; it is empty")));
        m.packConfig.sign = *v;
    }
    if (auto v = doc->get_bool("pack.universal")) m.packConfig.universal = *v;
    // `[pack] descriptions`: which descriptions for other build systems a
    // library package carries (design 2026-11-27 §3.12.2 one).
    if (auto v = doc->get_string_array("pack.descriptions")) {
        for (auto const& d : *v)
            if (d != "pkg-config" && d != "cps")
                return std::unexpected(error(origin, std::format(
                    "[pack].descriptions: '{}' is not a description mcpp writes; expected 'pkg-config' "
                    "| 'cps'", d)));
        m.packConfig.descriptions = *v;
    } else if (doc->get_string("pack.descriptions")) {
        return std::unexpected(error(origin, std::string(
            "[pack].descriptions is a list: `descriptions = [\"pkg-config\", \"cps\"]`, or `[]` for none")));
    }
    // `[pack] targets` (SPEC-015 §3.3): a string or a list; each a target or a
    // target set. A set's members are known only with the platform the
    // command selects, so a set is checked for its form here and expanded
    // where the command reads it.
    {
        std::vector<std::string> targets;
        if (auto v = doc->get_string("pack.targets")) targets.push_back(*v);
        else if (auto a = doc->get_string_array("pack.targets")) targets = *a;
        for (auto const& t : targets) {
            if (mcpp::toolchain::target_set::is_set_spelling(t) || mcpp::toolchain::triple::parse(t))
                continue;
            return std::unexpected(error(origin, std::format(
                "[pack].targets: '{}' is neither a target (`x86_64-linux-musl`) nor a target set "
                "(`openkal`, `linux-musl`)", t)));
        }
        m.packConfig.targets = std::move(targets);
    }

    // [target.<triple>] — per-target overrides. We accept both GCC
    // (x86_64-linux-musl) and Rust-style (x86_64-unknown-linux-musl)
    // triple forms; the latter is canonicalised by stripping the
    // `-unknown-` segment so both keys map to the same entry.
    auto canon_triple = [](std::string s) {
        constexpr std::string_view kUnknown = "-unknown-";
        if (auto p = s.find(kUnknown); p != std::string::npos)
            s.replace(p, kUnknown.size(), "-");
        return s;
    };
    if (auto* tt = doc->get_table("target")) {
        for (auto& [triple, val] : *tt) {
            if (!val.is_table()) continue;
            auto& body = val.as_table();
            TargetEntry e;
            if (auto it = body.find("toolchain"); it != body.end() && it->second.is_string())
                e.toolchain = it->second.as_string();
            if (auto it = body.find("linkage"); it != body.end() && it->second.is_string()) {
                e.linkage = it->second.as_string();
                if (e.linkage != "static" && e.linkage != "dynamic") {
                    return std::unexpected(error(origin, std::format(
                        "[target.{}].linkage = '{}' is invalid; expected 'static' or 'dynamic'",
                        triple, e.linkage)));
                }
            }
            // #336 — the C++ runtime contract, same axis as `linkage` (both
            // describe the produced artifact's run-time dependencies) and so
            // the same scoping. Only the scalar form here: a per-target,
            // per-role matrix is a surface nobody has asked for, and
            // [build].cxx_runtime already covers the role split.
            if (auto it = body.find("cxx_runtime"); it != body.end() && it->second.is_string()) {
                e.cxxRuntime = it->second.as_string();
                if (e.cxxRuntime != "self-contained"
                    && e.cxxRuntime != "toolchain-coupled"
                    && e.cxxRuntime != "host-coupled") {
                    return std::unexpected(error(origin, std::format(
                        "[target.{}].cxx_runtime = '{}' is invalid; expected one of "
                        "\"self-contained\", \"toolchain-coupled\", \"host-coupled\"",
                        triple, e.cxxRuntime)));
                }
            }
            // WHICH PREBUILT C LIBRARY DIRECTORY THIS TARGET TAKES, overriding
            // the target table's `sysroot` column. Accepted forms are an xpkg
            // reference (`xim:newlib-arm@4.4`) and the empty string.
            //
            // The empty string is MEANINGFUL and must not be normalised away.
            // What it selects is "no prebuilt directory", which is NOT the same
            // statement as "this program has no C library" — a project whose C
            // library is built from source by a package in its dependency graph
            // writes it too, and has one. Reading it as the stronger claim is a
            // mistake the wording here used to invite.
            //
            // Written into an `std::optional`, so "the key is absent" (inherit
            // the target row) stays distinguishable from "the key is present and
            // empty". Collapsing the two is how a kernel project would silently
            // get picolibc back.
            //
            // THE TABLE FORM NAMES A DIRECTORY (design 2026-10-23 §3.1):
            // `{ path = "…", provides = [...] }`. A relative path is relative
            // to this file, so it is made absolute here, where the file is
            // known, and travels as `path:<dir>` -- the spelling the
            // environment uses too. Which forms a row accepts is decided where
            // the target is known (`mcpp.toolchain.base::refusal`); this
            // parser decides only that the value is a sysroot at all.
            if (auto it = body.find("sysroot"); it != body.end()) {
                e.sysrootLine = static_cast<int>(it->second.position.line);
                if (it->second.is_string()) {
                    std::string s = it->second.as_string();
                    if (auto why = sysroot_refusal(triple, s))
                        return std::unexpected(error(origin, *why));
                    e.sysroot = std::move(s);
                    e.sysrootDeclared = true;
                } else if (it->second.is_table()) {
                    std::string path;
                    for (auto& [k, v] : it->second.as_table()) {
                        if (k == "path" && v.is_string()) {
                            path = v.as_string();
                        } else if (k == "provides" && v.is_array()) {
                            for (auto& el : v.as_array()) {
                                if (!el.is_string())
                                    return std::unexpected(error(origin, std::format(
                                        "[target.{}].sysroot.provides must contain only strings, "
                                        "e.g. provides = [\"mcpp:c-abi=glibc\"]", triple)));
                                e.sysrootProvides.push_back(el.as_string());
                            }
                        } else {
                            return std::unexpected(error(origin, std::format(
                                "[target.{}].sysroot: '{}' is not a key of a sysroot table; "
                                "the keys are `path` (a string) and `provides` (an array of "
                                "capabilities)", triple, k)));
                        }
                    }
                    if (path.empty())
                        return std::unexpected(error(origin, std::format(
                            "[target.{}].sysroot is a table without `path`; write "
                            "{{ path = \"<dir>\" }}, or a string for a package or a locator",
                            triple)));
                    e.sysroot = "path:" + absolute_sysroot_path(origin, path).generic_string();
                    e.sysrootDeclared = true;
                } else {
                    return std::unexpected(error(origin, std::format(
                        "[target.{}].sysroot must be a string or {{ path = \"<dir>\" }}",
                        triple)));
                }
            }
            // `run_under` -- the wrapper that reaches the execution host
            // (design 2026-10-23 §3.7). An array, like `runner`, and composed
            // in front of it: `<run_under…> <runner…> <artifact> <args>`.
            if (auto it = body.find("run_under"); it != body.end()) {
                if (!it->second.is_array())
                    return std::unexpected(error(origin, std::format(
                        "[target.{}].run_under must be an array of strings, "
                        "e.g. run_under = [\"remote-run\", \"team-mac\", \"--\"]", triple)));
                for (auto& el : it->second.as_array()) {
                    if (!el.is_string())
                        return std::unexpected(error(origin, std::format(
                            "[target.{}].run_under must contain only strings", triple)));
                    e.runUnder.push_back(el.as_string());
                }
                if (e.runUnder.empty())
                    return std::unexpected(error(origin, std::format(
                        "[target.{}].run_under is empty; leave it out to run on this "
                        "machine", triple)));
                e.runUnderLine = static_cast<int>(it->second.position.line);
            }

            // `min_api_level` — the oldest OS release the artifact must run
            // on, for a target whose compiler takes it inside the triple.
            // Refused rather than coerced when it is not a positive integer:
            // a level is a number, and a string that looks like one would be
            // a second spelling of the same key.
            if (auto it = body.find("min_api_level"); it != body.end()) {
                auto n = it->second.is_int()
                           ? std::optional<std::int64_t>(it->second.as_int())
                           : std::nullopt;
                if (!n || *n <= 0) {
                    return std::unexpected(error(origin, std::format(
                        "[target.{}].min_api_level must be a positive integer, "
                        "e.g. min_api_level = 24", triple)));
                }
                e.minApiLevel = static_cast<int>(*n);
            }

            // `runner` — the argv template `mcpp run` uses for a target whose
            // artifact cannot execute here. An ARRAY, so it is neither a
            // scalar (the unknown-key sweep below skips it by type) nor part
            // of the conditional sub-table channel.
            // `runner` — the argv template `mcpp run` uses for a target whose
            // artefact cannot execute here. An ARRAY, so it is neither a
            // scalar (the unknown-key sweep below skips it by type) nor part
            // of the conditional sub-table channel.
            bool runnerAdjusts = false;   // a table without `cmd` (`{ enabled = true }`)
            if (auto it = body.find("runner"); it != body.end()) {
                // The table form, `{ cmd = [...], host = "same-arch", exclusive =
                // true }`, is the platform reader's (SPEC-013 §2.3); its command
                // is the template here as well.
                if (!it->second.is_array() && (it->second.is_table() || it->second.is_bool())) {
                    mcpp::manifest::platform::Reader rd{origin, mcpp::manifest::platform::Tier::Manifest,
                                                        &m.schemaWarnings};
                    auto r = rd.runner(it->second, std::format("[target.{}].runner", triple), true);
                    if (!r) return std::unexpected(error(origin, r.error()));
                    e.runner = r->cmd;
                    runnerAdjusts = !r->set;
                } else if (!it->second.is_array()) {
                    return std::unexpected(error(origin, std::format(
                        "[target.{}].runner must be an array of strings, {{ cmd = [...], "
                        "host = \"same-arch\" }}, or true / false (enable the runner stated for the row), "
                        "e.g. runner = [\"qemu-system-riscv64\", \"-kernel\"]",
                        triple)));
                }
                if (it->second.is_array()) for (auto& el : it->second.as_array()) {
                    if (!el.is_string()) {
                        return std::unexpected(error(origin, std::format(
                            "[target.{}].runner must contain only strings", triple)));
                    }
                    e.runner.push_back(el.as_string());
                }
                if (e.runner.empty() && !runnerAdjusts) {
                    return std::unexpected(error(origin, std::format(
                        "[target.{}].runner is empty — an empty template would "
                        "run nothing and report success", triple)));
                }
            }

            // `[target.<triple>.runners]` — the NAMED ways of reaching this
            // target's artefact, one key per name.
            //
            // The engine knows none of these names. `flash`, `monitor`,
            // `debug`, `serve`, `deploy`, `submit` are all the same thing to
            // it: an argv a package supplies and `mcpp <name>` performs. A
            // fixed set of keys here would decide, in the engine, which domains
            // are expressible.
            if (auto it = body.find("runners"); it != body.end()) {
                if (!it->second.is_table()) {
                    return std::unexpected(error(origin, std::format(
                        "[target.{}].runners must be a table of name = [argv], "
                        "e.g. [target.{}.runners] then flash = [\"probe-rs\", "
                        "\"download\", \"{{}}\"]", triple, triple)));
                }
                for (auto& [name, val] : it->second.as_table()) {
                    // The table form is the default runner's (R2): the same keys.
                    if (val.is_table()) {
                        mcpp::manifest::platform::Reader rd{origin, mcpp::manifest::platform::Tier::Manifest,
                                                            &m.schemaWarnings};
                        auto r = rd.runner(val, std::format("[target.{}.runners].{}", triple, name), true);
                        if (!r) return std::unexpected(error(origin, r.error()));
                        if (r->set) e.namedRunners[name] = r->cmd;
                        continue;
                    }
                    if (!val.is_array()) {
                        return std::unexpected(error(origin, std::format(
                            "[target.{}.runners].{} must be an array of strings or {{ cmd = [...] }}",
                            triple, name)));
                    }
                    std::vector<std::string> argv;
                    for (auto& el : val.as_array()) {
                        if (!el.is_string()) {
                            return std::unexpected(error(origin, std::format(
                                "[target.{}.runners].{} must contain only strings",
                                triple, name)));
                        }
                        argv.push_back(el.as_string());
                    }
                    if (argv.empty()) {
                        return std::unexpected(error(origin, std::format(
                            "[target.{}.runners].{} is empty — an empty template "
                            "would do nothing and report success", triple, name)));
                    }
                    e.namedRunners[name] = std::move(argv);
                }
            }

            // THE PLATFORM KEYS (SPEC-013 §2.3; design 2026-10-28 §5): which
            // platform this selector's targets use (`platform`), and the fields
            // of it this table overrides with the platform's own key names
            // (`layers`, `tools`, `carrier`, `link`, plus `runner` and
            // `runners` above). One reader, mcpp.manifest.platform_toml, reads
            // them here, in a platform package's `[platform]` and in `[host]`.
            bool platformKeys = false;
            if (auto it = body.find("platform"); it != body.end()) {
                if (!it->second.is_string() && !it->second.is_table())
                    return std::unexpected(error(origin, std::format(
                        "[target.{}].platform must be \"<name>@<version>\", \"none\", or a table "
                        "such as {{ path = \"<dir>\" }}", triple)));
                platformKeys = true;
            }
            if (auto it = body.find("layers"); it != body.end()) {
                if (!it->second.is_table())
                    return std::unexpected(error(origin, std::format(
                        "[target.{}].layers must be a table, e.g. [target.{}.layers] c-abi = \"<package>@<version>\"", triple, triple)));
                platformKeys = true;
            }
            if (auto it = body.find("tools"); it != body.end()) {
                if (!it->second.is_table())
                    return std::unexpected(error(origin, std::format(
                        "[target.{}].tools must be a table, e.g. [target.{}.tools] okld = {{ path = \"<dir>\" }}", triple, triple)));
                platformKeys = true;
            }
            if (auto it = body.find("carrier"); it != body.end()) {
                if (!it->second.is_table())
                    return std::unexpected(error(origin, std::format(
                        "[target.{}].carrier must be a table, e.g. carrier = {{ package = \"<package>@<version>\", section = \"<name>\" }}", triple)));
                platformKeys = true;
            }
            if (auto it = body.find("link"); it != body.end()) {
                if (!it->second.is_table())
                    return std::unexpected(error(origin, std::format(
                        "[target.{}].link must be a table, e.g. [target.{}.link] start = \"<symbol>\"", triple, triple)));
                platformKeys = true;
            }
            // The priority of a provider for the rows this selector matches
            // (SPEC-016 §4.3): data the selection orders candidates by.
            if (auto it = body.find("priority"); it != body.end()) {
                if (!it->second.is_table())
                    return std::unexpected(error(origin, std::format(
                        "[target.{}].priority must be a table, e.g. [target.{}.priority] mingw = 200", triple, triple)));
                platformKeys = true;
            }
            if (platformKeys || body.contains("runner") || body.contains("runners")) {
                mcpp::manifest::platform::Reader rd{origin, mcpp::manifest::platform::Tier::Manifest,
                                                    &m.schemaWarnings};
                auto ov = rd.override_(body, canon_triple(triple));
                if (!ov) return std::unexpected(error(origin, ov.error()));
                m.platformOverrides.push_back(std::move(*ov));
            }

            // Unsupported scalar and array keys are REPORTED, not dropped.
            // `[targets.<name>]` has done this since #249; this table did not,
            // so a key that looks plausible — `cxx_runtime_tests` was the real
            // one — was accepted in silence and had no effect (#418).
            //
            // SUB-TABLES ARE CHECKED AGAINST A LIST A TEST DERIVES FROM THE
            // PARSER. The sub-tables here are the conditional channel
            // (`[target.<pred>.build]`, `.dependencies`, `.targets`, ...) and
            // TOML presents each as a key of this table. The first version of
            // this check hand-listed them and warned about
            // `[target.'cfg(unix)'.dependencies]`, a documented feature with
            // its own e2e, and the next version skipped every table-valued
            // key. That made a misspelled section (`.dependecies`) and a
            // section an older engine does not know (`.targets`, #634) do
            // nothing without a word, which is the failure this sweep exists
            // to report. `kKnownTargetTables` is written next to the scalar
            // lists, and tests/unit/test_target_scalar_keys.cpp reads the
            // parse sites of the whole loop body by source text and checks the
            // list in both directions, so a new section added to the parser
            // without the list fails that test instead of being reported as
            // unsupported.
            //
            // Scalars AND arrays (#544). The sweep used to skip arrays, which
            // kept it from reporting `runner` as unsupported while honouring
            // it — but it also let `runnerX = [...]` pass in silence, and its
            // list of supported keys omitted the one array this table reads.
            // Two lists, one per type, so an array typo is reported and a
            // correctly spelled array is not; the message prints both in one
            // alphabetical line, because a reader of the warning should not
            // have to know a key's type to find it there.
            // #610 / #630 item 5 — `min_api_level` was parsed above but
            // missing from this list, so a correctly spelled key was reported
            // as unsupported and, under `--strict`, turned into a hard error.
            // tests/unit/test_manifest.cpp reads the parse sites above by
            // source text and checks both directions against these two
            // arrays, so a sixth key added to the parser without a matching
            // entry here fails that test instead of shipping silently again.
            static constexpr std::string_view kKnownTargetScalars[] = {
                "cxx_runtime", "linkage", "min_api_level", "platform", "sysroot", "toolchain",
            };
            static constexpr std::string_view kKnownTargetArrays[] = { "requires", "run_under", "runner" };
            static constexpr std::string_view kKnownTargetTables[] = {
                "abi", "build", "build-dependencies", "carrier", "dependencies",
                "defines", "dev-dependencies", "feature-deps", "feature-mutex-groups",
                "feature-requires-abi", "feature-xlings", "layers", "link", "priority",
                "requires_abi", "runners", "runtime", "targets", "test", "tools", "xlings",
            };
            for (auto& [key, value] : body) {
                if (value.is_table()) {
                    if (std::ranges::find(kKnownTargetTables, key)
                        != std::end(kKnownTargetTables))
                        continue;
                    // A scalar or an array key whose value may also be written
                    // as a table (`sysroot = { path = ... }`, `runner = { cmd =
                    // [...] }`) is a value, not a section; it was parsed, or
                    // refused, above.
                    if (std::ranges::find(kKnownTargetScalars, key)
                        != std::end(kKnownTargetScalars)
                        || std::ranges::find(kKnownTargetArrays, key)
                        != std::end(kKnownTargetArrays))
                        continue;
                    std::string tables;
                    for (auto name : kKnownTargetTables) {
                        if (!tables.empty()) tables += ", ";
                        tables += name;
                    }
                    m.schemaWarnings.push_back(std::format(
                        "[target.{}.{}] is not a section mcpp reads (ignored). "
                        "The sections of a [target.<selector>] table are: {}.",
                        toml_header_key(triple), key, tables));
                    continue;
                }
                // A known key's type is its parse site's to check (above): the
                // sweep asks the name. Asking by the value's type reported
                // `runner = true`, a form the parser reads (2026.11.17.1), as an
                // unsupported key, because a boolean is not an array.
                if (std::ranges::find(kKnownTargetScalars, key) != std::end(kKnownTargetScalars)
                    || std::ranges::find(kKnownTargetArrays, key) != std::end(kKnownTargetArrays))
                    continue;
                m.schemaWarnings.push_back(std::format(
                    "[target.{}] has unsupported key '{}' (ignored). Supported keys: "
                    "cxx_runtime, linkage, min_api_level, platform, run_under, runner, sysroot, "
                    "toolchain, plus the [target.<triple>.runners] table for named runners and "
                    "the platform's layers, tools, carrier, link and priority tables. "
                    "Per-role contracts go in [build].cxx_runtime's table form.",
                    triple, key));
            }
            // `[target.<pred>] requires = [...]` (design 2026-10-26 §6.3): the
            // target-axis form of `[package] requires`, symmetric with
            // `requires_abi`; handed to this selector's conditional config
            // below and unioned in when the predicate matches.
            std::vector<std::string> targetRequires, targetPrivateRequires;
            if (auto rq = body.find("requires"); rq != body.end()) {
                if (!rq->second.is_array())
                    return std::unexpected(error(origin, std::format(
                        "[target.{}] requires must be an array of capabilities", triple)));
                if (auto r = read_requires(rq->second, std::format("[target.{}]", triple),
                                           targetRequires, targetPrivateRequires); !r)
                    return std::unexpected(error(origin, r.error()));
                for (auto const& entry : targetRequires)
                    if (auto cap = mcpp::targetside::parse_capability(entry); !cap)
                        m.unknownCapabilities.push_back(entry);
            }
            m.targetOverrides[canon_triple(triple)] = std::move(e);

            // [target.<predicate>.{build,dependencies,...}] — platform-conditional
            // config (L1). `triple` is the predicate key (cfg(...) or a bare
            // triple); stored deferred, evaluated against the resolved target in
            // prepare_build.
            ConditionalConfig cc;
            cc.predicate = triple;
            cc.requires_ = std::move(targetRequires);
            cc.privateRequires = std::move(targetPrivateRequires);
            // `[target.<pred>.runtime]` — the dialect-neutral link intent. Two
            // keys only, and the same two `[runtime]` already has at the top
            // level: this makes them per-target, it does not invent a vocabulary.
            // `[target.<pred>.abi]` -- graph-wide ABI switches as typed members
            // rather than flags (design 2026-09-12, section 5.2; `exceptions`
            // added by section 2.1, A1). Two members, and an unknown one is
            // refused naming both, so the table cannot become a second flag
            // list.
            if (auto ait = body.find("abi"); ait != body.end()) {
                if (!ait->second.is_table())
                    return std::unexpected(error(origin, std::format(
                        "[target.{}].abi must be a table, e.g. `[target.{}.abi]` "
                        "with `threads = true`", triple, triple)));
                for (auto& [ak, av] : ait->second.as_table()) {
                    if (ak != "threads" && ak != "exceptions" && ak != "longjmp")
                        return std::unexpected(error(origin, std::format(
                            "[target.{}.abi] has no member '{}'; the members are: "
                            "threads, exceptions, longjmp", triple, ak)));
                    // `exceptions` also takes the model on Emscripten (design
                    // 2026-10-29 §6): "wasm" or "js"; `true` keeps "js".
                    const bool model = ak == "exceptions" && av.is_string()
                        && (av.as_string() == "wasm" || av.as_string() == "js");
                    // `longjmp` is a model only (2026.11.12.1): "wasm" or
                    // "js", no boolean -- the engine's default is the
                    // toolchain's own ("js"), and an absent member is that
                    // default rather than a switch turned off.
                    if (ak == "longjmp") {
                        if (!av.is_string()
                            || (av.as_string() != "wasm" && av.as_string() != "js"))
                            return std::unexpected(error(origin, std::format(
                                "[target.{}.abi].longjmp must be \"wasm\" or \"js\"",
                                triple)));
                        cc.abiLongjmpModel    = av.as_string();
                        cc.abiLongjmpDeclared = true;
                        continue;
                    }
                    if (!av.is_bool() && !model)
                        return std::unexpected(error(origin, ak == "exceptions"
                            ? std::format("[target.{}.abi].exceptions must be true, false, "
                                          "\"wasm\" or \"js\"", triple)
                            : std::format("[target.{}.abi].{} must be true or false", triple, ak)));
                    if (ak == "threads") {
                        cc.abiThreads = av.as_bool();
                        cc.abiThreadsDeclared = true;
                    } else {
                        cc.abiExceptions = model || av.as_bool();
                        cc.abiExceptionsModel = model ? av.as_string() : std::string();
                        cc.abiExceptionsDeclared = true;
                    }
                }
            }
            // `[target.<pred>.targets.<name>] kind` (#634, A1) -- the per-row
            // form of `[targets.<name>] kind`: only `kind`, and only between
            // the two library forms. A row may decide how a library is linked;
            // it may not decide which targets exist or what a program is.
            // Bad values are refused, as `[targets.<name>] kind` refuses its
            // own, because a package that states a form and silently does not
            // get it is the defect this table exists to remove. Whether the
            // name is a library target of this package is checked in `load`,
            // after target inference, where the target list is complete.
            if (auto tit = body.find("targets"); tit != body.end()) {
                if (!tit->second.is_table())
                    return std::unexpected(error(origin, std::format(
                        "[target.{0}].targets must be a table of target names, "
                        "e.g. `[target.{0}.targets.<name>]` with `kind = \"shared\"`",
                        toml_header_key(triple))));
                for (auto& [tname, tval] : tit->second.as_table()) {
                    const auto header = std::format("[target.{}.targets.{}]",
                                                    toml_header_key(triple), tname);
                    if (!tval.is_table())
                        return std::unexpected(error(origin, std::format(
                            "{} must be a table with `kind = \"lib\"` or "
                            "`kind = \"shared\"`", header)));
                    auto& row = tval.as_table();
                    for (auto& [rk, rv] : row)
                        if (rk != "kind" && rk != "linkage" && rk != "main" && rk != "start")
                            m.schemaWarnings.push_back(std::format(
                                "{} has unsupported key '{}' (ignored). A row "
                                "states a library's form (`kind` or `linkage`) or a "
                                "program's beginning (`main`, `start`); every other key "
                                "of a target is declared once, under [targets.{}].",
                                header, rk, tname));
                    RowTargetKind rowTarget;
                    // A program's or an entry's beginning on this row (design
                    // 2026-10-26 §24.3): the file, or `{ from }`, and the symbol
                    // the image is entered at. Whether the name is such a
                    // target is checked in `load`.
                    if (auto mit = row.find("main"); mit != row.end()) {
                        if (mit->second.is_string()) {
                            rowTarget.main = mit->second.as_string();
                        } else if (mit->second.is_table() && mit->second.as_table().size() == 1
                                   && mit->second.as_table().contains("from")
                                   && mit->second.as_table().at("from").is_string()) {
                            const std::string from = mit->second.as_table().at("from").as_string();
                            if (auto msg = main_from_problem(from); !msg.empty())
                                return std::unexpected(error(origin, std::format(
                                    "{} main: {}", header, msg)));
                            rowTarget.mainFrom = from;
                        } else if (mit->second.is_bool() && !mit->second.as_bool()) {
                            // mcpp#981: on this row the image has no program
                            // start; the plan decides whether the row admits it.
                            rowTarget.mainNone = true;
                        } else {
                            return std::unexpected(error(origin, std::format(
                                "{} main is a file, `{{ from = \"<dependency>/<entry>\" }}`, or "
                                "`false` for an image with no program start", header)));
                        }
                    }
                    if (auto sit = row.find("start"); sit != row.end()) {
                        if (!sit->second.is_string())
                            return std::unexpected(error(origin, std::format(
                                "{} start must be a string, the symbol the image is entered at",
                                header)));
                        if (auto msg = start_symbol_problem(sit->second.as_string()); !msg.empty())
                            return std::unexpected(error(origin, std::format(
                                "{} start: {}", header, msg)));
                        rowTarget.start = sit->second.as_string();
                    }
                    // mcpp#981: a row with no program start replaces the
                    // target's beginning on that row, and with it what
                    // [targets.<n>] states about that beginning; in the row
                    // itself, `start` contradicts it.
                    if (rowTarget.mainNone && rowTarget.start)
                        return std::unexpected(error(origin, std::format(
                            "{}: `main = false` states that the image has no program start, "
                            "and `start` names the symbol one is entered at", header)));
                    rowTarget.beginningStatement = header;
                    auto kit = row.find("kind");
                    auto lit = row.find("linkage");
                    // `linkage` (#642 E1): the row's DEFAULT form. A row states
                    // one statement, a constraint or a default, and the last
                    // matching statement replaces the earlier one when rows are
                    // merged, so a row that states both would ask the merge to
                    // keep two answers to one question.
                    if (kit != row.end() && lit != row.end())
                        return std::unexpected(error(origin, std::format(
                            "{} states both `kind` and `linkage`. A row states one: "
                            "`kind = \"shared\"` constrains the library to the "
                            "shared form, `linkage = \"shared\"` makes it the "
                            "default a consumer may override", header)));
                    if (lit != row.end()) {
                        if (!lit->second.is_string())
                            return std::unexpected(error(origin, std::format(
                                "{} linkage must be \"static\" or \"shared\"", header)));
                        // The target's kind is not known here (targets are
                        // inferred later), so only the value is checked; `load`
                        // refuses a row that names a program target.
                        if (auto msg = library_linkage_problem(
                                header, lit->second.as_string(), Target::Library);
                            !msg.empty())
                            return std::unexpected(error(origin, msg));
                        rowTarget.statesForm = true;
                        rowTarget.linkage = lit->second.as_string();
                        rowTarget.statement = std::format(
                            "{} linkage = \"{}\"", header, rowTarget.linkage);
                    } else if (kit != row.end()) {
                        if (!kit->second.is_string())
                            return std::unexpected(error(origin, std::format(
                                "{} must set `kind = \"lib\"`, `kind = \"shared\"` or "
                                "`linkage = \"static\" | \"shared\"`", header)));
                        const auto& kindText = kit->second.as_string();
                        if (kindText == "lib" || kindText == "library")
                            rowTarget.kind = Target::Library;
                        else if (kindText == "shared" || kindText == "dylib"
                              || kindText == "so" || kindText == "shlib")
                            rowTarget.kind = Target::SharedLibrary;
                        else
                            return std::unexpected(error(origin, std::format(
                                "{} kind = \"{}\": a row chooses between the library "
                                "forms only, `lib` and `shared`", header, kindText)));
                        rowTarget.statesForm = true;
                        rowTarget.statement = std::format("{} kind = \"{}\"", header, kindText);
                    } else if (!rowTarget.main && !rowTarget.mainFrom && !rowTarget.mainNone && !rowTarget.start) {
                        return std::unexpected(error(origin, std::format(
                            "{} must set `kind = \"lib\" | \"shared\"` or "
                            "`linkage = \"static\" | \"shared\"` for a library, or "
                            "`main` or `start` for a program or an entry", header)));
                    }
                    if (rowTarget.statesForm && (rowTarget.main || rowTarget.mainFrom || rowTarget.mainNone
                                                  || rowTarget.start))
                        return std::unexpected(error(origin, std::format(
                            "{} states a library's form and a program's beginning; a "
                            "target is one or the other", header)));
                    if (rowTarget.statement.empty()) rowTarget.statement = header;
                    cc.targetKinds[std::string(tname)] = std::move(rowTarget);
                }
            }
            // `[target.<pred>] requires_abi = { ... }` -- design 2026-09-12
            // (the UI framework record), section 2.6, A6: the requirement can
            // sit on the TARGET axis, because the sources it gates
            // (`[target.<pred>.build] sources`) are selected by this same
            // predicate. A DIRECT key of the selector table (an inline-table
            // VALUE), not a sub-section -- which is why the unsupported-key
            // sweep above does not have to name it: that sweep skips every
            // table-valued key, on the reasoning that a table is the
            // conditional channel, and an inline table is the same TOML value
            // shape as a dotted sub-section. Stored on `cc` and unioned into
            // the package's requirement set by `merge_conditional_config`
            // when the predicate matches the resolved target, keeping the
            // selector text so a refusal can name what asked.
            //
            // MEASURED: an mcpp before this change (2026.9.12.2) neither
            // warns nor errors on this key -- it is a table, so the same
            // "skip tables" sweep already silently drops it there too. The
            // design record's claim that an older engine warns
            // "[target.cfg(linux)] has unsupported key 'requires_abi'
            // (ignored)" does not hold for 2026.9.12.2; verified by running
            // it against `[target.'cfg(linux)'] requires_abi = { threads =
            // true }`, which built with no diagnostic at all.
            if (auto rait2 = body.find("requires_abi"); rait2 != body.end()) {
                if (!rait2->second.is_table())
                    return std::unexpected(error(origin, std::format(
                        "[target.{}] requires_abi must be a table such as "
                        "`{{ threads = true }}`", triple)));
                for (auto& [ak, av] : rait2->second.as_table()) {
                    if ((ak != "threads" && ak != "exceptions") || !av.is_bool())
                        return std::unexpected(error(origin, std::format(
                            "[target.{}].requires_abi.{}: the members are "
                            "`threads`, `exceptions`, booleans", triple, ak)));
                    if (ak == "threads") cc.requiresAbiThreads = av.as_bool();
                    else cc.requiresAbiExceptions = av.as_bool();
                }
            }
            // `[target.<pred>.feature-requires-abi] <feature> = { ... }` --
            // the per-feature form of the same requirement, on the target
            // axis. Named after `feature-deps` and `feature-xlings` below,
            // the two existing per-target-per-feature tables. The feature is
            // registered UNCONDITIONALLY, exactly as `feature-deps` does a
            // few dozen lines down: whether the predicate matches decides
            // whether the requirement counts, not whether the feature exists.
            if (auto frait = body.find("feature-requires-abi");
                frait != body.end() && frait->second.is_table()) {
                for (auto& [fname, fval] : frait->second.as_table()) {
                    if (!fval.is_table())
                        return std::unexpected(error(origin, std::format(
                            "[target.{}.feature-requires-abi.{}] must be a "
                            "table such as `{{ threads = true }}`", triple, fname)));
                    for (auto& [ak, av] : fval.as_table()) {
                        if ((ak != "threads" && ak != "exceptions") || !av.is_bool())
                            return std::unexpected(error(origin, std::format(
                                "[target.{}.feature-requires-abi.{}].{}: the "
                                "members are `threads`, `exceptions`, booleans",
                                triple, fname, ak)));
                        if (ak == "threads")
                            cc.featureRequiresAbiThreads[std::string(fname)] = av.as_bool();
                        else
                            cc.featureRequiresAbiExceptions[std::string(fname)] = av.as_bool();
                    }
                    m.featuresMap.try_emplace(std::string(fname),
                                              std::vector<std::string>{});
                }
            }
            if (auto rit = body.find("runtime"); rit != body.end() && rit->second.is_table()) {
                auto& rt = rit->second.as_table();
                if (auto f = rt.find("link_library_dirs"); f != rt.end() && f->second.is_array())
                    for (auto& v : f->second.as_array())
                        if (v.is_string()) cc.linkLibraryDirs.emplace_back(v.as_string());
                if (auto f = rt.find("libraries"); f != rt.end() && f->second.is_array())
                    for (auto& v : f->second.as_array())
                        if (v.is_string()) cc.libraries.push_back(v.as_string());
                if (auto f = rt.find("frameworks"); f != rt.end() && f->second.is_array())
                    for (auto& v : f->second.as_array())
                        if (v.is_string()) cc.frameworks.push_back(v.as_string());
                // Three keys, and therefore a fourth key is a typo. The sweep over
                // `[target.<pred>]` above cannot reach here: it skips tables,
                // because tables are its conditional channel — so this table's
                // own keys were swept by nothing.
                //
                // ONE LIST, USED BY THE CHECK AND PRINTED BY THE MESSAGE. The
                // `[build]` sweep a few hundred lines above carries the note
                // explaining why: its message was once a third hand-written copy
                // and had drifted from both others, so the only spelling that
                // turned the feature on was the one reported as unsupported.
                static constexpr std::string_view kKnownCondRuntimeKeys[] = {
                    "frameworks", "libraries", "link_library_dirs",
                };
                for (auto& [rk, _] : rt) {
                    if (std::ranges::find(kKnownCondRuntimeKeys, rk)
                        != std::ranges::end(kKnownCondRuntimeKeys)) continue;
                    std::string supported;
                    for (auto k : kKnownCondRuntimeKeys) {
                        if (!supported.empty()) supported += ", ";
                        supported += k;
                    }
                    m.schemaWarnings.push_back(std::format(
                        "[target.{}.runtime] has unsupported key '{}' (ignored). "
                        "Supported keys: {}. This table is the dialect-neutral "
                        "link intent; other [runtime] keys are not per-target.",
                        triple, rk, supported));
                }
            }
            if (auto bit = body.find("build"); bit != body.end() && bit->second.is_table()) {
                auto& bt = bit->second.as_table();
                auto read_list = [&](const char* key, std::vector<std::string>& out) {
                    if (auto f = bt.find(key); f != bt.end() && f->second.is_array())
                        for (auto& v : f->second.as_array())
                            if (v.is_string()) out.push_back(v.as_string());
                };
                auto read_paths = [&](const char* key,
                                      std::vector<std::filesystem::path>& out) {
                    if (auto f = bt.find(key); f != bt.end() && f->second.is_array())
                        for (auto& v : f->second.as_array())
                            if (v.is_string()) out.emplace_back(v.as_string());
                };
                read_list("cflags",   cc.inputs.cflags);
                read_list("cxxflags", cc.inputs.cxxflags);
                read_list("ldflags",  cc.inputs.ldflags);
                // A constrained entry (`{ glob, accel }`) is refused here rather
                // than skipped: read_list keeps strings only, and a table that
                // silently vanished would be a device glob nobody ever narrowed.
                if (auto f = bt.find("sources"); f != bt.end() && f->second.is_array())
                    for (auto& v : f->second.as_array())
                        if (!v.is_string()) {
                            return std::unexpected(error(origin,
                                "[target.'cfg(...)'.build].sources entries must be "
                                "plain globs; a constrained entry ({ glob, accel }) "
                                "belongs in [build].sources"));
                        }
                read_list("sources",  cc.inputs.sources);
                // #717: a GRAPH-WIDE switch, not a per-package build input --
                // read into `cc.dialectCxxflags` (a ConditionalConfig member of
                // its own), never into `cc.inputs`. See that member's comment
                // for why it is kept apart from BuildInputs.
                read_list("dialect_cxxflags", cc.dialectCxxflags);
                // #296: package-level macros are a build input like any other,
                // so the cfg axis carries them too — a platform-only macro
                // (`[target.'cfg(windows)'.build] defines = ["USE_WIN32"]`)
                // must reach the scan and the compile exactly like an
                // unconditional one.
                read_list("defines",  cc.inputs.defines);
                // #258: per-glob flags and include dirs, through the SAME entry
                // grammar `[build].flags` uses — a conditional section is just
                // a set of build inputs, so it reads the same way.
                read_paths("include_dirs",       cc.inputs.includeDirs);
                read_paths("include_dirs_after", cc.inputs.includeDirsAfter);
                // #540: two BuildInputs members the list below claimed to carry
                // and this loop never read.
                //
                // `std-module-flags` is the one #494 moved into `[build]` FOR
                // this axis — its comment on the struct member says membership
                // "is what makes the cfg axis carry it", with `-D_GNU_SOURCE`
                // right for musl and glibc and wrong for picolibc as the case.
                // The member and the merge landed; the read did not.
                //
                // `private_include_dirs` is worse: the xpkg descriptor's
                // `target_cfg` block, the OTHER grammar for this same axis,
                // accepts it (xpkg.cppm) — so one spelling of a conditional
                // private include dir worked and the other reported the key as
                // unsupported.
                read_list ("std-module-flags",     cc.inputs.stdModuleFlags);
                read_paths("private_include_dirs", cc.inputs.privateIncludeDirs);
                if (auto f = bt.find("flags"); f != bt.end()) {
                    if (auto err = parse_glob_flags_value(
                            f->second,
                            std::format("[target.{}.build].flags", triple),
                            cc.inputs.globFlags))
                        return std::unexpected(error(origin, *err));
                }
                // The conditional axis carries BuildInputs, plus the one
                // graph-wide member `dialect_cxxflags` (#717; ConditionalConfig,
                // not BuildInputs), so its vocabulary is exactly those members —
                // a key outside them (`static_stdlib`, `target`, a profile knob)
                // is not conditionable and would otherwise vanish without a
                // word, the #296 failure mode. MUST stay in sync with the reads
                // above and with types.cppm's BuildInputs and ConditionalConfig.
                const auto kKnownConditionalBuildKeys = conditional_build_keys();
                for (auto& [key, _] : bt) {
                    bool known = false;
                    for (auto k : kKnownConditionalBuildKeys)
                        if (key == k) { known = true; break; }
                    if (!known) {
                        // THE LIST IN THE MESSAGE IS THE SAME LIST, for the
                        // reason spelled out at kKnownBuildKeys: a hand-written
                        // second copy of a vocabulary drifts, and the drift
                        // surfaces as a message that names the wrong set. This
                        // one had spelled the eight keys out in prose and was
                        // two members behind the struct it claims to mirror.
                        std::string supported;
                        for (auto k : kKnownConditionalBuildKeys) {
                            if (!supported.empty()) supported += ", ";
                            supported += k;
                        }
                        m.schemaWarnings.push_back(std::format(
                            "[target.{}.build] has unsupported key '{}' (ignored). "
                            "A conditional section may only contribute build INPUTS: "
                            "{}. Selection knobs "
                            "(target, linkage) and profile settings are resolved "
                            "before the predicate is evaluated and cannot be "
                            "conditioned; the C++ runtime contract IS "
                            "per-target, but it is spelled "
                            "[target.<triple>].cxx_runtime, beside `linkage`.",
                            triple, key, supported));
                    }
                }
            }
            // `[target.<sel>.defines.<MACRO>]` rewrites default, min and max.
            // The declaration's type, suffix, scope and values stay where
            // they were written.
            if (auto dit = body.find("defines"); dit != body.end() && dit->second.is_table()) {
                for (auto const& [name, val] : dit->second.as_table()) {
                    const auto where = std::format("[target.{}.defines.{}]",
                                                   toml_header_key(triple), name);
                    if (!val.is_table()) {
                        m.defineOwnerErrors.push_back(std::format(
                            "{} is a table [define-owner]", where));
                        continue;
                    }
                    auto declared = m.assignableDefines.find(name);
                    if (declared == m.assignableDefines.end()) {
                        m.defineOwnerErrors.push_back(std::format(
                            "{} names no [defines.{}] [define-owner]", where, name));
                        continue;
                    }
                    auto patch = parse_define_patch(where, val.as_table(), declared->second.type);
                    if (!patch) m.defineOwnerErrors.push_back(std::move(patch.error()));
                    else cc.definePatches.emplace(name, std::move(*patch));
                }
            }
            // `[target.<sel>.feature-mutex-groups.<group>]` (or `.<gate>.<group>`)
            // rewrites `default` only, and cannot conflict with `required = true`.
            if (auto fmit = body.find("feature-mutex-groups");
                fmit != body.end() && fmit->second.is_table()) {
                auto apply_one_patch = [&](const std::string& groupKey, const t::Table& ptbl) {
                    const auto where = std::format("[target.{}.feature-mutex-groups.{}]",
                                                   toml_header_key(triple), groupKey);
                    auto declared = m.featureMutexGroups.find(groupKey);
                    if (declared == m.featureMutexGroups.end()) {
                        m.featureMutexGroupOwnerErrors.push_back(std::format(
                            "{} names no [feature-mutex-groups.{}] [feature-mutex-group-owner]",
                            where, groupKey));
                        return;
                    }
                    auto patch = parse_feature_mutex_group_patch(where, ptbl);
                    if (!patch) {
                        m.featureMutexGroupOwnerErrors.push_back(std::move(patch.error()));
                        return;
                    }
                    if (patch->hasDefault) {
                        if (declared->second.required) {
                            m.featureMutexGroupOwnerErrors.push_back(std::format(
                                "{} sets `default` on a `required = true` group "
                                "[feature-mutex-group-owner]", where));
                            return;
                        }
                        if (std::ranges::find(declared->second.members, patch->defaultMember)
                            == declared->second.members.end()) {
                            m.featureMutexGroupOwnerErrors.push_back(std::format(
                                "{} default '{}' is not in members [feature-mutex-group-owner]",
                                where, patch->defaultMember));
                            return;
                        }
                    }
                    cc.featureMutexGroupPatches[groupKey] = std::move(*patch);
                };
                for (auto const& [k, val] : fmit->second.as_table()) {
                    const auto where = std::format("[target.{}.feature-mutex-groups.{}]",
                                                   toml_header_key(triple), k);
                    if (!val.is_table()) {
                        m.featureMutexGroupOwnerErrors.push_back(std::format(
                            "{} must be a table [feature-mutex-group-owner]", where));
                        continue;
                    }
                    const auto& tbl = val.as_table();
                    const bool anySubtable = std::ranges::any_of(tbl, [](const auto& kv) {
                        return kv.second.is_table();
                    });
                    const bool anyNonTable = std::ranges::any_of(tbl, [](const auto& kv) {
                        return !kv.second.is_table();
                    });
                    if (anySubtable && anyNonTable) {
                        m.featureMutexGroupOwnerErrors.push_back(std::format(
                            "{} mixes group keys with gated subtables [feature-mutex-group-owner]",
                            where));
                        continue;
                    }
                    if (anySubtable) {
                        for (auto const& [subName, subVal] : tbl)
                            apply_one_patch(std::format("{}.{}", k, subName), subVal.as_table());
                    } else {
                        apply_one_patch(k, tbl);
                    }
                }
            }
            // [target.<predicate>.{dependencies,dev-dependencies,build-dependencies}]
            // parsed via the shared table-based loader (same selectors/namespaces
            // as the global [dependencies]) into the deferred config, under the
            // table's full name so that a message and the resolution record
            // name the conditional table rather than the unconditional one.
            // [target.<predicate>.test] (mcpp#942): the test programs of the
            // targets the predicate selects, appended to `[test] discover`.
            // Only `discover`: the other `[test]` keys shape the test build
            // rather than add to its inputs, which is all a conditional
            // section contributes.
            if (auto t = body.find("test"); t != body.end()) {
                if (!t->second.is_table())
                    return std::unexpected(error(origin, std::format(
                        "[target.{}.test] must be a table", triple)));
                for (auto& [tk, tv] : t->second.as_table()) {
                    if (tk == "files") {
                        auto entries = read_file_entries(tv, std::format("[target.{}.test] files", triple));
                        if (!entries) return std::unexpected(error(origin, entries.error()));
                        for (auto& e : *entries) cc.testFiles.push_back(std::move(e));
                        continue;
                    }
                    if (tk != "discover") {
                        m.schemaWarnings.push_back(std::format(
                            "[target.{}.test] has unsupported key '{}' (ignored). A conditional "
                            "section contributes test programs and their files only: discover, files.",
                            triple, tk));
                        continue;
                    }
                    bool listOk = tv.is_array();
                    if (listOk)
                        for (auto& e : tv.as_array())
                            if (!e.is_string() || e.as_string().empty()) { listOk = false; break; }
                    if (!listOk)
                        return std::unexpected(error(origin, std::format(
                            "[target.{}.test] discover must be an array of non-empty glob strings, "
                            "e.g. [\"!tests/native/**\"]", triple)));
                    for (auto& e : tv.as_array()) cc.testDiscover.push_back(e.as_string());
                }
            }
            // The conditional tables of dependencies, by the same enumeration
            // as the unconditional ones.
            //
            // [target.<predicate>.feature-deps.<feature>] (#359). The feature
            // itself is registered UNCONDITIONALLY: whether the platform
            // matches decides what the feature pulls in, not whether the
            // feature exists. Otherwise requesting it on a non-matching
            // platform would trip the unknown-feature diagnostic. Its lookup
            // keeps the spelling this table has always been resolved against;
            // only the name a reader sees changes, which used to arrive in
            // double brackets.
            for (auto const& t : dependency_tables_in(std::as_const(body), triple)) {
                const auto name = dependency_table_name(t.kind);
                if (t.kind != DependencyTableKind::Feature) {
                    auto& out = t.kind == DependencyTableKind::Dev   ? cc.devDependencies
                              : t.kind == DependencyTableKind::Build ? cc.buildDependencies
                                                                     : cc.dependencies;
                    if (auto r = load_deps_table(std::format("target.{}.{}", toml_header_key(triple), name),
                                                 *t.table, out, name); !r)
                        return std::unexpected(r.error());
                    mark_required_quoting(out);
                    continue;
                }
                if (auto r = load_deps_table(
                        std::format("target.{}.feature-deps.{}", toml_header_key(triple), t.feature),
                        *t.table, cc.featureDeps[t.feature],
                        std::format("[target.{}.feature-deps.{}]", triple, t.feature)); !r)
                    return std::unexpected(r.error());
                m.featuresMap.try_emplace(t.feature, std::vector<std::string>{});
            }
            // `[target.<sel>.xlings.workspace]` and
            // `[target.<sel>.feature-xlings.<f>]` — the TARGET axis of the tool
            // plane (SPEC-004 §4). Same shape as `build` and `feature-deps`
            // above, because a condition is written in one place in this file:
            // outside, on the selector.
            //
            // THE VALUE HERE MUST NOT CARRY PLATFORM KEYS. The selector already
            // said which targets this applies to; a `{ linux = ... }` object
            // inside it states the same fact a second time, and two statements
            // of one fact can disagree. `platform_values` is therefore NOT
            // reused: the object form is refused, in a message that names the
            // outer selector.
            auto read_xlings_table =
                [&](std::string_view where, const auto& tbl,
                    std::vector<XlingsEntry>& out)
                -> std::expected<void, ManifestError> {
                // target -> the spelling it was written under, so a duplicate
                // can name both rather than pick one. Same check the top-level
                // table makes: `"xim:cmake" = "3.28"` and `cmake = "xim:3.28"`
                // are one package written twice, and TOML cannot see that.
                std::map<std::string, std::string> writtenAs;
                for (auto& [k, val] : tbl) {
                    auto scoped = split_when(val);
                    if (!scoped) return std::unexpected(error(origin,
                        std::format("{} {}: {}", where, k, scoped.error())));
                    // `split_when` has already taken `version` and `when`, so a
                    // value that is STILL a table is a platform table -- the
                    // condition written a second time. Refused rather than
                    // resolved: the selector outside already answered which
                    // targets this applies to, and two answers can disagree.
                    if (scoped->value->is_table()) {
                        std::string keys;
                        for (auto const& [pk, _] : scoped->value->as_table()) {
                            if (!keys.empty()) keys += ", ";
                            keys += pk;
                        }
                        return std::unexpected(error(origin, std::format(
                            "{} {}: the value carries platform keys ({}), but "
                            "[target.{}] already says which targets this "
                            "applies to. Writing the condition twice lets the "
                            "two disagree. Use a plain version string here, or "
                            "move the entry to the top-level [xlings], where "
                            "platform keys select the HOST.",
                            where, k, keys, triple)));
                    }
                    if (!scoped->value->is_string())
                        return std::unexpected(error(origin, std::format(
                            "{} {}: expected a version string", where, k)));
                    auto entry = make_xlings_entry(k, scoped->value->as_string());
                    if (!entry) return std::unexpected(error(origin,
                        std::format("{} {}: {}", where, k, entry.error())));
                    if (auto prev = writtenAs.find(entry->target);
                        prev != writtenAs.end())
                        return std::unexpected(error(origin, std::format(
                            "{} names '{}' twice, as '{}' and as '{}'; "
                            "write it once", where, entry->target,
                            prev->second, k)));
                    writtenAs.emplace(entry->target, k);
                    if (scoped->when != ToolWhen::Always)
                        cc.xlings.depWhen[entry->address()] = scoped->when;
                    if (scoped->onRequest) cc.xlings.onRequest.insert(entry->address());
                    out.push_back(*entry);
                }
                return {};
            };
            if (auto xit = body.find("xlings");
                xit != body.end() && xit->second.is_table()) {
                // The one table under its two names, as at the top level (D10).
                if (xit->second.as_table().contains("dependencies") && xit->second.as_table().contains("workspace"))
                    return std::unexpected(error(origin, std::format(
                        "[target.{0}.xlings.dependencies] and [target.{0}.xlings.workspace] are one table "
                        "under two names (the second is its earlier name); write every entry under "
                        "[target.{0}.xlings.dependencies]", triple)));
                for (auto& [k, v] : xit->second.as_table()) {
                    if (k == "dependencies" || k == "workspace") {
                        if (!v.is_table())
                            return std::unexpected(error(origin, std::format(
                                "[target.{}.xlings.{}] must be a table "
                                "of package = version", triple, k)));
                        std::vector<XlingsEntry> entries;
                        if (auto r = read_xlings_table(
                                std::format("[target.{}.xlings.{}]", triple, k),
                                v.as_table(), entries);
                            !r) return std::unexpected(r.error());
                        for (auto const& e : entries) {
                            // `workspace` is keyed by TARGET and `deps` carries
                            // the address, exactly as the top-level table
                            // stores them -- the merge folds these into the
                            // same two containers, so the key discipline has to
                            // be the same one on both axes.
                            cc.xlings.workspace[e.target] = e.pin();
                            cc.xlings.deps.push_back(e.address());
                        }
                        continue;
                    }
                    if (k == "overrides") {
                        if (!v.is_table())
                            return std::unexpected(error(origin, std::format(
                                "[target.{}.xlings.overrides] must be a table of "
                                "package = path", triple)));
                        for (auto& [ok, ov] : v.as_table()) {
                            auto o = read_xlings_override(ok, ov);
                            if (!o) return std::unexpected(error(origin, std::format(
                                "[target.{}.xlings.overrides] {}: {}", triple, ok, o.error())));
                            cc.xlings.overrides.insert_or_assign(std::move(o->first),
                                                                 std::move(o->second));
                        }
                        continue;
                    }
                    // `subos` names the project's environment, of which there
                    // is one per project rather than one per target. Refused
                    // rather than ignored: a silently dropped environment is
                    // the failure #531 was filed for.
                    //
                    // AND THE REFUSAL NAMES THE TABLE THAT DOES ACCEPT A TOOL.
                    // Its first version said only "Only `workspace` is
                    // conditional on a target", and a reader who had written
                    // `deps` read that as "a tool cannot be declared per
                    // target" -- the 2026-09-11 record did, and recorded a gap
                    // that did not exist. `workspace` IS the per-target tool
                    // declaration: its entries join the same install list
                    // `deps` feeds, and only when this target is built.
                    return std::unexpected(error(origin, std::format(
                        "[target.{}.xlings] does not accept '{}'. A tool this "
                        "target needs is declared under "
                        "[target.{}.xlings.dependencies] as `\"<package>\" = "
                        "\"<version>\"`, and is installed only when this target "
                        "is built; where it comes from instead is "
                        "[target.{}.xlings.overrides]. `subos` names the "
                        "project's environment and belongs in the top-level "
                        "[xlings].", triple, k, triple, triple)));
                }
            }
            if (auto fit = body.find("feature-xlings");
                fit != body.end() && fit->second.is_table()) {
                for (auto& [fname, fval] : fit->second.as_table()) {
                    if (!fval.is_table()) continue;
                    std::vector<XlingsEntry> entries;
                    if (auto r = read_xlings_table(
                            std::format("[target.{}.feature-xlings.{}]",
                                        triple, fname),
                            fval.as_table(), entries);
                        !r) return std::unexpected(r.error());
                    auto& dst = cc.xlings.featureDeps[std::string(fname)];
                    for (auto const& e : entries) {
                        // `featurePins` is keyed by ADDRESS, unlike `workspace`
                        // above: a pin only reaches the materialised file when
                        // its feature is active, so it is carried beside the
                        // address that would install it.
                        dst.push_back(e.address());
                        cc.xlings.featurePins[e.address()] = e.pin();
                    }
                    // Same rule as `feature-deps` directly above: the feature
                    // is registered UNCONDITIONALLY, because whether the
                    // target matches decides what the feature pulls in, not
                    // whether the feature exists.
                    m.featuresMap.try_emplace(std::string(fname),
                                              std::vector<std::string>{});
                }
            }
            // `is_empty(ConditionalConfig)` and not a disjunction written here:
            // this list omitted `libraries` and `linkLibraryDirs`, so a
            // predicate carrying only a `[target.<pred>.runtime]` table was
            // parsed and then dropped. See the note on that member.
            if (!mcpp::manifest::is_empty(cc))
                m.conditionalConfigs.push_back(std::move(cc));
        }
        // The order they apply in: a more specific selector later, so it wins
        // (SPEC-004 §3.1.1, #728). The loop above iterates a `std::map`, which
        // is lexical order; that order is kept only as the tie-break.
        mcpp::manifest::cfg::order_by_specificity(m.conditionalConfigs);
    }

    // [workspace] — multi-package workspace support (0.0.11+).
    if (doc->get_table("workspace")) {
        m.workspace.present = true;
        if (auto v = doc->get_string_array("workspace.members"))
            m.workspace.members = *v;
        if (auto v = doc->get_string_array("workspace.exclude"))
            m.workspace.exclude = *v;

        // [workspace.package] — package metadata every member inherits unless
        // it declares its own. `name` is absent on purpose: two members cannot
        // share one, and a workspace able to set it would be describing a
        // single package.
        if (auto* wpkg = doc->get_table("workspace.package")) {
            auto& inh = m.workspace.inherited;
            // Both spellings, for the same reason `[package] standard` takes
            // both: the integer form is what people write.
            std::optional<std::string> wsStd;
            if (auto v = doc->get_string("workspace.package.standard")) wsStd = *v;
            else if (auto n = doc->get_int("workspace.package.standard"))
                wsStd = std::format("c++{}", *n);
            if (wsStd) {
                // Normalised HERE so a member inheriting it gets the same
                // canonical spelling a member declaring it would, and so an
                // invalid value is reported against the line that wrote it
                // rather than against whichever member inherited it first.
                auto cfg = normalize_package_standard(*wsStd);
                if (!cfg) return std::unexpected(error(origin, std::format(
                    "[workspace.package].standard: {}", cfg.error())));
                inh.standard = cfg->canonical;
                inh.standardDeclared = true;
            }
            if (auto v = doc->get_string("workspace.package.version"))
                inh.version = *v;
            if (auto v = doc->get_string("workspace.package.license"))
                inh.license = *v;
            if (auto v = doc->get_string("workspace.package.description"))
                inh.description = *v;
            if (auto v = doc->get_string("workspace.package.repo"))
                inh.repo = *v;
            if (auto v = doc->get_string_array("workspace.package.authors"))
                inh.authors = *v;
            if (wpkg->contains("mcpp")) {
                auto v = doc->get_string("workspace.package.mcpp");
                if (!v) return std::unexpected(error(origin,
                    "[workspace.package].mcpp must be a string such as \">=2026.9.29.1\""));
                auto floor = parse_mcpp_floor(*v);
                if (!floor) return std::unexpected(error(origin,
                    std::format("[workspace.package].mcpp: {}", floor.error())));
                inh.mcppFloor = *floor;
            }
            static constexpr std::string_view kKnown[] = {
                "standard", "version", "license", "description", "repo", "authors",
                "mcpp",
            };
            for (auto& [key, ignored] : *wpkg) {
                (void)ignored;
                if (std::ranges::find(kKnown, key) != std::end(kKnown)) continue;
                // REFUSED, not ignored. A key in a table whose entire purpose
                // is to propagate is either propagated or reported; silently
                // dropping it produces a workspace that looks configured and
                // is not, which is the defect this table was added to fix.
                return std::unexpected(error(origin, std::format(
                    "[workspace.package] has no key '{}'. Supported: "
                    "standard, version, license, description, repo, authors, mcpp. "
                    "`name` is per-member by definition.", key)));
            }
        }

        // [workspace.build] — the inheritable subset of [build], read through
        // the one table that states it (`kWorkspaceBuildKeys`). The known-key
        // check and the list in the error message come from the same table,
        // so a key cannot be parsed by one and refused by the other.
        if (auto* wbuild = doc->get_table("workspace.build")) {
            auto& b = m.workspace.inherited.build;
            m.workspace.inherited.buildPresent = true;
            if (auto r = read_inheritable_build(*doc, "workspace.build", b, origin); !r)
                return std::unexpected(r.error());
            auto known = [](std::string_view key) {
                return std::ranges::any_of(kWorkspaceBuildKeys,
                    [&](const WorkspaceBuildKey& row) { return row.key == key; });
            };
            for (auto& [key, ignored] : *wbuild) {
                (void)ignored;
                if (known(key)) continue;
                // `allow_host_libs` is named explicitly because refusing it is
                // a decision and not an omission: it turns a correctness gate
                // off, and a workspace root that could set it once would
                // disable that gate for members added later by someone who
                // never read this file. Keys that say HOW TO BUILD are
                // inheritable; keys that say WHICH CHECK NOT TO RUN stay with
                // the package whose artifact it is.
                if (key == "allow_host_libs")
                    return std::unexpected(error(origin,
                        "[workspace.build] allow_host_libs is not inheritable. "
                        "It disables the hermetic-link check for a specific "
                        "artifact, so it belongs in that package's own [build] "
                        "table where the person turning it off owns the result."));
                std::string supported;
                for (auto const& row : kWorkspaceBuildKeys)
                    supported += std::format("{}{}", supported.empty() ? "" : ", ",
                                             row.key);
                return std::unexpected(error(origin, std::format(
                    "[workspace.build] has no key '{}' (or it is not "
                    "inheritable). Supported: {}.", key, supported)));
            }
        }

        // [workspace.dependencies] — versions that members inherit via .workspace = true.
        if (auto* wdeps = doc->get_table("workspace.dependencies")) {
            for (auto& [k, v] : *wdeps) {
                if (v.is_string()) {
                    auto selector = parse_dep_selector(
                        "workspace.dependencies", k, k);
                    if (!selector) return std::unexpected(selector.error());
                    if (auto r = assign_dep("workspace.dependencies",
                                            m.workspace.dependencies,
                                            *selector, v,
                                            k.find('.') != std::string::npos,
                                            false); !r) {
                        return std::unexpected(r.error());
                    }
                    continue;
                }
                if (!v.is_table()) continue;
                auto& sub = v.as_table();
                // #224: a flat (non-namespaced, non-dotted) key whose value is
                // an inline dep-spec table — `ylib = { path = "..." }` — must
                // be recognized as ONE dependency spec here, same as
                // load_deps_table's (1') branch does for [dependencies].
                // Without this check it falls into load_selector_dep_table
                // below, which treats "path"/"version"/etc. as nested
                // selector path components and silently mis-files the entry
                // under a key like "ylib.path" instead of "ylib".
                if (looks_like_inline_dep_spec(sub)) {
                    auto selector = parse_dep_selector(
                        "workspace.dependencies", k, k);
                    if (!selector) return std::unexpected(selector.error());
                    if (auto r = assign_dep("workspace.dependencies",
                                            m.workspace.dependencies,
                                            *selector, v,
                                            k.find('.') != std::string::npos,
                                            false); !r) {
                        return std::unexpected(r.error());
                    }
                    continue;
                }
                if (is_namespace_table("workspace.dependencies", k)) {
                    if (auto r = load_nested_dep_table("workspace.dependencies",
                                                       m.workspace.dependencies,
                                                       k, k, sub); !r) {
                        return std::unexpected(r.error());
                    }
                } else {
                    if (auto r = load_selector_dep_table("workspace.dependencies",
                                                         m.workspace.dependencies,
                                                         k, sub); !r) {
                        return std::unexpected(r.error());
                    }
                }
            }
        }

        // [workspace.toolchain|indices|profile|target|xlings] — THE WORKSPACE
        // LAYER (SPEC-004 §9.10, W1-W3): what every member receives. The
        // document under `workspace.` is read by this same reader, so each
        // mirror has the keys, subtables and selectors of the table it
        // mirrors; what it refuses is stated below, once.
        {
            const auto* ws = doc->get_table("workspace");
            static constexpr std::string_view kWorkspaceKeys[] = {
                "members", "exclude", "package", "build", "dependencies",
                "toolchain", "indices", "profile", "target", "xlings",
            };
            static constexpr std::string_view kMirrored[] = {
                "toolchain", "indices", "profile", "target", "xlings",
            };
            // An unknown table under [workspace] used to be dropped without a
            // word: a workspace that looked configured and was not, the defect
            // a propagating table is refused for (docs/07 §4.1).
            for (auto const& [key, value] : *ws) {
                (void)value;
                if (std::ranges::find(kWorkspaceKeys, key) != std::end(kWorkspaceKeys)) continue;
                return std::unexpected(error(origin, std::format(
                    "[workspace] has no key or table '{}'. It holds members, exclude, "
                    "and the tables members receive: [workspace.package], "
                    "[workspace.build], [workspace.dependencies], [workspace.toolchain], "
                    "[workspace.indices], [workspace.profile.<name>], "
                    "[workspace.target.<selector>], [workspace.xlings]", key)));
            }
            t::Table layerRoot;
            for (auto k : kMirrored) {
                auto it = ws->find(k);
                if (it == ws->end()) continue;
                layerRoot.emplace(std::string(k), it->second);
                m.workspace.layerTables.emplace_back(k);
            }
            if (!layerRoot.empty()) {
                // Keys that describe one package are not shared: a member's
                // targets, dependencies and the safety gates it turns off are
                // its own (W2).
                if (auto it = layerRoot.find("target"); it != layerRoot.end() && it->second.is_table()) {
                    static constexpr std::string_view kPackageOnly[] = {
                        "targets", "dependencies", "dev-dependencies", "build-dependencies",
                        "feature-mutex-groups", "requires_abi", "feature-requires-abi",
                    };
                    for (auto const& [sel, row] : it->second.as_table()) {
                        if (!row.is_table()) continue;
                        for (auto const& [key, value] : row.as_table()) {
                            if (std::ranges::find(kPackageOnly, key) != std::end(kPackageOnly))
                                return std::unexpected(error(origin, std::format(
                                    "[workspace.target.{}] cannot hold `{}`: it describes one "
                                    "package. Write it in the member's own [target.{}].",
                                    sel, key, sel), value.position));
                            if (key == "build" && value.is_table()
                                && value.as_table().contains("allow_host_libs"))
                                return std::unexpected(error(origin, std::format(
                                    "[workspace.target.{}.build] allow_host_libs is not "
                                    "inheritable. It disables the hermetic-link check for a "
                                    "specific artifact, so it belongs in that package's own "
                                    "table where the person turning it off owns the result.",
                                    sel), value.position));
                            // The keys of a shared `.build` are the shared
                            // keys a condition may carry (the registry):
                            // sources and per-glob flags name one package's
                            // files.
                            if (key == "build" && value.is_table()) {
                                for (auto const& [bk, bv] : value.as_table()) {
                                    const auto shared = shared_conditional_build_keys();
                                    if (std::ranges::find(shared, bk) != shared.end()) continue;
                                    std::string supported;
                                    for (auto k : shared)
                                        supported += std::format("{}{}", supported.empty() ? "" : ", ", k);
                                    return std::unexpected(error(origin, std::format(
                                        "[workspace.target.{}.build] has no key '{}' (or it is "
                                        "not inheritable). Supported: {}.", sel, bk, supported),
                                        bv.position));
                                }
                            }
                        }
                    }
                }
                if (auto it = layerRoot.find("xlings"); it != layerRoot.end()
                    && it->second.is_table() && it->second.as_table().contains("subos"))
                    return std::unexpected(error(origin,
                        "[workspace.xlings] cannot hold `subos`: the workspace root's own "
                        "[xlings] subos is the one every member already runs in.",
                        it->second.position));
                // On a workspace root without [package], the root-position
                // table and its mirror would both speak to the members.
                if (!pkg_t) {
                    for (auto const& name : m.workspace.layerTables) {
                        bool both = false;
                        if (name == "xlings") {
                            if (auto* x = doc->get_table("xlings"))
                                both = std::ranges::any_of(*x, [](auto const& kv) {
                                    return kv.first != "subos";
                                });
                        } else {
                            both = doc->get(name) != nullptr;
                        }
                        if (both)
                            return std::unexpected(error(origin, std::format(
                                "[{0}] and [workspace.{0}] both state what every member "
                                "receives; write it once, as [workspace.{0}]", name)));
                    }
                }
                std::set<std::string, std::less<>> explicitTables;
                for (auto const& e : doc->explicit_tables()) {
                    if (!e.starts_with("workspace.")) continue;
                    auto rest = std::string_view(e).substr(std::string_view("workspace.").size());
                    for (auto k : kMirrored)
                        if (rest == k || rest.starts_with(std::string(k) + "."))
                            explicitTables.emplace(rest);
                }
                const t::Document layerDoc(std::move(layerRoot), std::move(explicitTables));
                auto layer = parse_document(layerDoc, origin,
                                            LoadContext{.insideWorkspace = true,
                                                        .workspaceLayer = true});
                if (!layer) {
                    auto e = std::move(layer).error();
                    e.message = "in the workspace layer ([workspace.*]): " + e.message;
                    return std::unexpected(std::move(e));
                }
                for (auto const& w : layer->schemaWarnings)
                    m.schemaWarnings.push_back(
                        w.starts_with("[") ? "[workspace." + w.substr(1) : w);
                m.layer = std::make_shared<const Manifest>(std::move(*layer));
            }
        }

        // W7: a workspace root without [package] holds no package, so a table
        // that describes one acts on nothing here. Recorded; the loader warns,
        // and refuses under --strict.
        if (!pkg_t && !ctx.workspaceLayer) {
            // The package's own tables, from the registry, and [build].
            std::vector<std::pair<std::string_view, std::string_view>> kPackageTables{
                {"build", "workspace.build"}};
            for (auto const& row : kKeyRegistry)
                if (row.key.empty() && row.scope == KeyScope::Package
                    && row.table.find('.') == std::string_view::npos)
                    kPackageTables.emplace_back(row.table,
                        row.table == "dependencies" ? "workspace.dependencies" : "");
            auto note = [&](std::string table, std::string mirror) {
                m.virtualRootPackageTables.push_back(mirror.empty()
                    ? std::format("[{}] is written on a workspace root without [package], "
                                  "so it acts on no package; write it in a member", table)
                    : std::format("[{}] is written on a workspace root without [package], "
                                  "so it acts on no package; write it in a member, or as "
                                  "[{}] to give it to every member", table, mirror));
            };
            for (auto const& [table, mirror] : kPackageTables)
                if (doc->get(table)) note(std::string(table), std::string(mirror));
            if (auto* targets = doc->get_table("target"))
                for (auto const& [sel, row] : *targets) {
                    if (!row.is_table()) continue;
                    for (std::string_view sub : {"build", "abi", "runtime", "targets", "dependencies",
                                                 "dev-dependencies", "build-dependencies"}) {
                        if (!row.as_table().contains(sub)) continue;
                        const bool shared = sub == "build" || sub == "abi" || sub == "runtime";
                        note(std::format("target.{}.{}", toml_header_key(sel), sub),
                             shared ? std::format("workspace.target.{}.{}", toml_header_key(sel), sub)
                                    : std::string());
                    }
                }
        }
    }

    // [indices] — custom package index repositories.
    //
    // Accepted forms:
    //   acme = "git@gitlab.example.com:platform/mcpp-index.git"       # short: value = url
    //   acme-stable = { url = "git@...", tag = "v2.0" }               # long: inline table
    //   local-dev = { path = "<path>/my-packages" }                  # local path
    //   mcpplibs = { url = "https://...", rev = "abc123" }            # pin built-in
    if (auto* indices_t = doc->get_table("indices")) {
        for (auto& [k, v] : *indices_t) {
            // R6: `default` (canonical spelling) or the empty-quoted key `""`
            // redirects the DEFAULT namespace (bare `gtest = "1.15.2"` deps,
            // not routed through any explicit namespace prefix) rather than
            // declaring a literal index named "default". Normalize both
            // spellings to kDefaultNamespace so prepare.cppm's lookups
            // (usesBuiltinIndex / findIndexForNs) key on the same string
            // dependency resolution already uses for the default namespace.
            bool isDefaultAlias = (k.empty() || k == "default");
            std::string key = isDefaultAlias ? std::string(kDefaultNamespace) : k;
            mcpp::pm::IndexSpec spec;
            // `spec.name` mirrors the (normalized) map key: several call
            // sites (config.cppm's ensure_project_index_dir, prepare.cppm's
            // install-target formatting) key xlings' project-index identity
            // off whichever of {map key, spec.name} they happen to iterate,
            // so the two must always agree — same invariant as every other
            // [indices] entry, "default"/"" included.
            spec.name = key;

            if (v.is_string()) {
                // Short form: key = "url"
                spec.url = v.as_string();
            } else if (v.is_table()) {
                auto& sub = v.as_table();
                if (auto it = sub.find("url");    it != sub.end() && it->second.is_string()) spec.url    = it->second.as_string();
                if (auto it = sub.find("rev");    it != sub.end() && it->second.is_string()) spec.rev    = it->second.as_string();
                if (auto it = sub.find("tag");    it != sub.end() && it->second.is_string()) spec.tag    = it->second.as_string();
                if (auto it = sub.find("branch"); it != sub.end() && it->second.is_string()) spec.branch = it->second.as_string();
                if (auto it = sub.find("path");   it != sub.end() && it->second.is_string()) spec.path   = it->second.as_string();
                if (auto it = sub.find("artifact"); it != sub.end() && it->second.is_string()) spec.artifact = it->second.as_string();
                if (auto it = sub.find("source");   it != sub.end() && it->second.is_string()) spec.source   = it->second.as_string();
                for (auto const& [entryKey, _] : sub) {
                    static constexpr std::string_view kIndexKeys[] = {
                        "url", "rev", "tag", "branch", "path", "artifact", "source", "overlay" };
                    if (std::ranges::find(kIndexKeys, entryKey) == std::end(kIndexKeys))
                        m.schemaWarnings.push_back(std::format(
                            "[indices].{} has the key '{}', which is not a key of an index (ignored); "
                            "an index states url, rev, tag, branch, path, artifact, source and overlay",
                            k, entryKey));
                }
                if (auto it = sub.find("overlay"); it != sub.end()) {
                    if (!it->second.is_bool())
                        return std::unexpected(error(origin, std::format(
                            "[indices].{}.overlay must be true or false", k)));
                    spec.overlay = it->second.as_bool();
                    if (spec.overlay && spec.path.empty())
                        return std::unexpected(error(origin, std::format(
                            "[indices].{}: `overlay = true` is a property of a `path` index; a git index "
                            "replaces its namespace", k)));
                }
                if (spec.url.empty() && spec.path.empty()) {
                    return std::unexpected(error(origin, std::format(
                        "[indices].{} must specify 'url' or 'path'", k)));
                }
            } else {
                return std::unexpected(error(origin, std::format(
                    "[indices].{} must be a string (url) or inline table", k)));
            }

            // R6's design goal for the default-namespace redirect is
            // pointing the default namespace at a LOCAL index checkout
            // (`path = ...`), so the index repo itself can test module
            // packages against an unpublished tree. A `url` form silently
            // no-ops instead of redirecting: is_builtin() (index_spec.cppm)
            // still returns true whenever `path` is empty, so every
            // consumer (prepare.cppm's readLuaContent/useProjectEnv/
            // findRawInstalled, config.cppm's ensure_project_index_dir)
            // falls through to the builtin/global registry and just
            // ignores the configured url — no error, nothing redirected.
            // Reject it loudly at parse time instead of accepting a no-op.
            // This only fires for the `default`/`""` ALIAS; a literal
            // `[indices] mcpplibs = { url = ..., rev = ... }` (pin the
            // builtin registry to a commit) is a different key spelling
            // and must keep working unchanged.
            if (isDefaultAlias && spec.path.empty()) {
                return std::unexpected(error(origin, std::format(
                    "[indices] default-namespace redirect currently supports only "
                    "'path = ...' (a local index checkout), not 'url'; got url = '{}'. "
                    "Use a named namespace for a remote custom index.", spec.url)));
            }

            // `default`, `""`, and a literal `mcpplibs` key all normalize to
            // the same map slot (kDefaultNamespace). Without a duplicate
            // check, declaring more than one of these silently clobbers
            // whichever was assigned last, order-dependent on TOML table
            // iteration. Fail loudly instead.
            if (m.indices.contains(key)) {
                return std::unexpected(error(origin, std::format(
                    "[indices] '{}' collides with an existing default-namespace entry "
                    "(default/\"\"/mcpplibs all map to the same slot)", k)));
            }

            m.indices[key] = std::move(spec);
        }
    }

    note_define_collisions(m);
    validate_feature_mutex_groups(m);
    return m;
}
}  // namespace

// M5.0: inject defaults and auto-infer targets when fields are absent.
// Mutates manifest in-place; called from load() with the project root.
namespace {

void apply_defaults_and_infer(Manifest& m, const std::filesystem::path& root) {
    // Default sources glob (covers .cppm/.cpp/.cc/.c plus assembly under
    // src/). Assembly in the tree almost certainly wants building; a project
    // that vendors foreign-syntax .asm can `!`-exclude it.
    const auto extTable =
        mcpp::extension_table_for(m.buildConfig.moduleExtensions);
    // `!sourcesDeclared` and not `sources.empty()`: an author who wrote
    // `sources = []` asked for NOTHING, and filling the default glob over that
    // answers a question they already answered. That is not hypothetical — a
    // binary distribution package ships prebuilt artifacts and, in the
    // header-only shape, nothing to compile at all; the glob would sweep up
    // whatever happens to sit under `src/` and compile it into the consumer's
    // build, where it can collide with the prebuilt library's own symbols.
    if (!m.buildConfig.sourcesDeclared) {
        // Derived from the extension table rather than written beside it —
        // otherwise declaring `module_extensions = [".ixx"]` would change how
        // `.ixx` is TREATED without changing whether it is FOUND, and the key
        // would appear to do nothing.
        m.buildConfig.sources = mcpp::default_source_globs(extTable);
        m.modules.sources = m.buildConfig.sources;   // legacy mirror
        m.inferredNotes.push_back(mcpp::default_source_globs_note(extTable));
    }

    // Default include_dirs: ["include"] iff <root>/include/ exists.
    if (m.buildConfig.includeDirs.empty()) {
        std::error_code ec;
        if (std::filesystem::is_directory(root / "include", ec)) {
            m.buildConfig.includeDirs.push_back("include");
            m.inferredNotes.push_back("include_dirs [include]");
        }
    }

    // Auto-target inference (only when no [targets] declared). An entry
    // target (design 2026-10-26 §24.3) is the beginning of another package's
    // program and no artifact of this one, so a package that declares only
    // entries still has the library or program its sources infer.
    if (std::ranges::all_of(m.targets, [](const Target& t) { return t.kind == Target::Entry; })) {
        std::error_code ec;
        auto mainCpp = root / "src" / "main.cpp";
        bool hasMain   = std::filesystem::exists(mainCpp, ec);

        // "Is there a module interface under src/" — asked through the table,
        // so a library whose interfaces are all `.ixx` still infers a lib
        // target instead of silently having none.
        //
        // The extension that answered is kept for the inferred-note: saying
        // ".cppm" when the project's interfaces are `.ixx` would be a note that
        // names the wrong thing, and a `.cppm` project still prints exactly
        // what it always did.
        std::string moduleInterfaceExt;
        if (std::filesystem::is_directory(root / "src", ec)) {
            for (auto& e : std::filesystem::recursive_directory_iterator(root / "src", ec)) {
                if (ec) break;
                if (e.is_regular_file(ec) && !ec
                    && mcpp::produces_bmi(mcpp::classify(e.path(), extTable))) {
                    moduleInterfaceExt = e.path().extension().string();
                    break;
                }
            }
        }
        const bool hasModuleInterface = !moduleInterfaceExt.empty();
        // `sources = []` states that the default build compiles nothing, so
        // an interface under `src/` is not a library of that build (#714). It
        // is the shape of a build-logic package: its module is reachable only
        // through a feature that host-module consumers request. Inferring a
        // library anyway made every build of the package -- a bare
        // `mcpp build`, `emit build-database` -- link an archive with no
        // inputs and refuse. A package whose features add a library's sources
        // declares that target in `[targets]`. An accidentally empty glob
        // (`sources = ["srcs/**"]`) is not this case and is still refused as an
        // empty link (#533).
        const bool declaredNothing =
            m.buildConfig.sourcesDeclared && m.buildConfig.sources.empty();

        if (hasMain) {
            // #622 A3: inference stays `Binary`, deliberately. `app` is a
            // platform fact an author states on purpose (an Android build is
            // never an accident), never a default this engine guesses from a
            // bare `src/main.cpp` -- guessing wrong here would silently link
            // a library where the author's `[targets]`-free project expected
            // an executable.
            Target t;
            t.name = m.package.name;
            t.kind = Target::Binary;
            t.main = "src/main.cpp";
            m.targets.push_back(std::move(t));
            m.targetsInferred = true;
            m.inferredNotes.push_back(
                std::format("target {} (bin from src/main.cpp)", m.package.name));
        } else if (hasModuleInterface && !declaredNothing) {
            Target t;
            t.name = m.package.name;
            t.kind = Target::Library;
            m.targets.push_back(std::move(t));
            m.targetsInferred = true;
            m.inferredNotes.push_back(
                std::format("target {} (lib from {} in src/)", m.package.name, moduleInterfaceExt));
        }
        // If neither, no auto-target — caller will error if it needs one.
    }
}

} // namespace

std::string stated_mcpp_floor(std::string_view text) {
    bool inPackage = false;
    std::size_t at = 0;
    while (at <= text.size()) {
        const auto nl = text.find('\n', at);
        std::string_view line = text.substr(at, nl == std::string_view::npos
                                                   ? std::string_view::npos : nl - at);
        at = nl == std::string_view::npos ? text.size() + 1 : nl + 1;
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t'))
            line.remove_prefix(1);
        if (line.starts_with('#')) continue;
        if (line.starts_with('[')) {
            // `[package]` only. A table that merely begins with it, such as
            // `[package.metadata]`, states no floor.
            inPackage = line.starts_with("[package]");
            continue;
        }
        if (!inPackage || !line.starts_with("mcpp")) continue;
        auto rest = line.substr(4);
        while (!rest.empty() && (rest.front() == ' ' || rest.front() == '\t'))
            rest.remove_prefix(1);
        if (!rest.starts_with('=')) continue;      // `mcpp_something = ...`
        rest.remove_prefix(1);
        while (!rest.empty() && (rest.front() == ' ' || rest.front() == '\t'))
            rest.remove_prefix(1);
        if (rest.empty() || rest.front() != '"') continue;
        rest.remove_prefix(1);
        const auto end = rest.find('"');
        if (end == std::string_view::npos) continue;
        std::string_view value = rest.substr(0, end);
        // The grammar of the key is `">=V"`, and a bare `"V"` is read the same
        // way the parsed form reads it.
        if (value.starts_with(">=")) value.remove_prefix(2);
        while (!value.empty() && value.front() == ' ') value.remove_prefix(1);
        return std::string(value);
    }
    return {};
}

std::expected<Manifest, ManifestError> load(const std::filesystem::path& path,
                                            LoadContext ctx) {
    std::ifstream is(path);
    if (!is) {
        return std::unexpected(ManifestError{
            std::format("cannot open '{}'", path.string()),
            path, 0, 0});
    }
    std::stringstream ss;
    ss << is.rdbuf();
    const std::string text = ss.str();
    auto m = parse_string(text, path, ctx);
    if (!m) {
        // A KEY THIS ENGINE DOES NOT KNOW MAY BE A KEY OF A NEWER ONE, and the
        // package says which engine it was written for. Without this the reader
        // of a new plugin collection on an old engine is told
        // `unknown key 'provision' in a scoped entry` and nothing about the
        // version -- measured with mcpp-plugins 0.19.0 on mcpp 2026.10.1.2,
        // where the floor check never runs because it needs the document this
        // very parse failed to produce.
        const auto floor = stated_mcpp_floor(text);
        const auto need = floor.empty() ? std::nullopt : mcpp::xpkg_version::parse(floor);
        const auto have = mcpp::xpkg_version::parse(mcpp::MCPP_VERSION);
        if (need && have && mcpp::xpkg_version::compare(*have, *need) < 0)
            m.error().message += std::format(
                "\n       This package requires mcpp >= {}, and this is mcpp {}, so the "
                "key may be\n"
                "       one a newer engine reads.\n"
                "       hint: pin \"mcpp\": \"{}\" (or newer) in .xlings.json and run "
                "`xlings install`, or\n       run `xlings install mcpp@{}`",
                floor, mcpp::MCPP_VERSION, floor, floor);
        return m;
    }

    // M5.0: defaults + target inference (uses filesystem context relative to mcpp.toml).
    apply_defaults_and_infer(*m, path.parent_path());

    // `[features].<f>.tools` names this package's own programs (mcpp#709), and
    // an inferred target exists only after the inference above.
    for (auto it = m->featureTools.begin(); it != m->featureTools.end(); ++it) {
        for (auto const& name : it->second) {
            const Target* target = nullptr;
            for (std::size_t i = 0; i < m->targets.size(); ++i)
                if (m->targets[i].name == name) { target = &m->targets[i]; break; }
            if (target != nullptr && target->kind == Target::Binary) continue;
            std::string bins;
            for (std::size_t i = 0; i < m->targets.size(); ++i)
                if (m->targets[i].kind == Target::Binary)
                    bins += (bins.empty() ? "" : ", ") + m->targets[i].name;
            return std::unexpected(ManifestError{std::format(
                "[features.{}] tools names '{}', which is not a `kind = \"bin\"` "
                "target of this package (its bin targets: {}). A feature makes "
                "the package's own programs available as host tools.",
                it->first, name, bins.empty() ? std::string("none") : bins),
                path, 0, 0});
        }
    }

    // A `[target.<sel>.targets.<name>]` row names a target, and an undeclared
    // library target exists only after the inference above, so the name is
    // checked here rather than where the row is parsed.
    for (auto const& cc : m->conditionalConfigs) {
        // Plain loops, no structured binding and no projection: clang 20.1.7 on
        // the MSVC ABI crashed generating this function (0xC0000005 in LLVM IR
        // generation) with `for (auto const& [name, row] : ...)` and a
        // member-pointer projection, the class the 2026-09-12 directives.cppm
        // crash recorded without isolating the trigger.
        for (auto it = cc.targetKinds.begin(); it != cc.targetKinds.end(); ++it) {
            const std::string& name = it->first;
            const RowTargetKind& row = it->second;
            const Target* target = nullptr;
            for (std::size_t i = 0; i < m->targets.size(); ++i)
                if (m->targets[i].name == name) { target = &m->targets[i]; break; }
            if (target == nullptr) {
                std::string names;
                for (std::size_t i = 0; i < m->targets.size(); ++i) {
                    if (!names.empty()) names += ", ";
                    names += m->targets[i].name;
                }
                return std::unexpected(ManifestError{std::format(
                    "{} names no target of this package (its targets: {})",
                    row.statement, names.empty() ? std::string("none") : names),
                    path, 0, 0});
            }
            // A row states a library's form, or a program's or an entry's
            // beginning (design 2026-10-26 §24.3), and each only of the
            // target it describes.
            if (!row.statesForm) {
                // Every file a target names as `main` on any row is a
                // beginning; recorded on the target, whichever row is built.
                if (row.main)
                    for (auto& t : m->targets)
                        if (t.name == name) t.otherMains.push_back(*row.main);
                if (!target->is_program() && target->kind != Target::Entry)
                    return std::unexpected(ManifestError{std::format(
                        "{}: '{}' is a library target, and `main` and `start` describe "
                        "the beginning of a program or an entry",
                        row.beginningStatement, name), path, 0, 0});
                if ((row.mainFrom || row.mainNone) && target->kind == Target::Entry)
                    return std::unexpected(ManifestError{std::format(
                        "{}: '{}' is an entry target, which is itself the translation "
                        "unit; its `main` names a file", row.beginningStatement, name),
                        path, 0, 0});
                if (row.mainFrom && (!target->cflags.empty() || !target->cxxflags.empty()
                                     || !target->defines.empty()))
                    return std::unexpected(ManifestError{std::format(
                        "{}: `main = {{ from = \"{}\" }}` makes the entry translation unit "
                        "the dependency's, and [targets.{}] states flags for the target's "
                        "own entry", row.beginningStatement, *row.mainFrom, name),
                        path, 0, 0});
                continue;
            }
            if (target->kind != Target::Library
                && target->kind != Target::SharedLibrary)
                return std::unexpected(ManifestError{row.linkage.empty()
                    ? std::format(
                          "{}: '{}' is a program target, and a row chooses between "
                          "the library forms only, `lib` and `shared`",
                          row.statement, name)
                    : std::format(
                          "{}: '{}' is a program target, which has no link form for "
                          "a consumer to choose, and `linkage` applies to a library "
                          "target", row.statement, name),
                    path, 0, 0});
        }
    }
    return m;
}

std::string default_template(std::string_view packageName) {
    // M5.0: minimal mcpp.toml — convention over configuration.
    // sources / target / standard are all auto-inferred. Users add fields as
    // they grow out of the defaults.
    return std::format(R"([package]
name        = "{}"
version     = "0.1.0"
description = "A modular C++23 package"
license     = "Apache-2.0"
)", packageName);
}

std::size_t assignment_end(std::string_view text, std::size_t lineStart) {
    int depth = 0;
    char quote = '\0';
    bool comment = false;
    for (std::size_t i = lineStart; i < text.size(); ++i) {
        const char c = text[i];
        if (c == '\n') {
            comment = false;
            if (depth <= 0 && quote == '\0') return i;
            continue;
        }
        if (comment) continue;
        if (quote != '\0') {
            if (c == '\\' && quote == '"') ++i;
            else if (c == quote) quote = '\0';
            continue;
        }
        if (c == '"' || c == '\'') quote = c;
        else if (c == '#') comment = true;
        else if (c == '{' || c == '[') ++depth;
        else if (c == '}' || c == ']') --depth;
    }
    return text.size();
}

namespace {

// The text editor's view of a manifest: a section is a `[header]` line and
// the lines up to the next header; an entry is the `key = value` that begins a
// line of it and ends where its value closes (`assignment_end`).
struct SectionSpan {
    std::size_t headerStart;
    std::size_t headerEnd;
    std::size_t bodyStart;
    std::size_t sectionEnd;
};

std::string_view trim_line(std::string_view line) {
    while (!line.empty()
           && (line.front() == ' ' || line.front() == '\t')) {
        line.remove_prefix(1);
    }
    while (!line.empty()
           && (line.back() == ' ' || line.back() == '\t'
               || line.back() == '\r')) {
        line.remove_suffix(1);
    }
    return line;
}

bool section_header_matches(std::string_view line, std::string_view header) {
    line = trim_line(line);
    if (!line.starts_with(header)) return false;
    line.remove_prefix(header.size());
    line = trim_line(line);
    return line.empty() || line.front() == '#';
}

std::optional<SectionSpan> find_section(std::string_view text, std::string_view header) {
    std::optional<SectionSpan> result;
    std::size_t lineStart = 0;
    while (lineStart <= text.size()) {
        auto newline = text.find('\n', lineStart);
        auto lineEnd = newline == std::string_view::npos
            ? text.size() : newline;
        auto line = text.substr(lineStart, lineEnd - lineStart);
        if (!result && section_header_matches(line, header)) {
            result = SectionSpan{
                .headerStart = lineStart,
                .headerEnd = lineEnd,
                .bodyStart = newline == std::string_view::npos
                    ? lineEnd : lineEnd + 1,
                .sectionEnd = text.size(),
            };
        } else if (result) {
            auto stripped = trim_line(line);
            if (!stripped.empty() && stripped.front() == '[') {
                result->sectionEnd = lineStart;
                break;
            }
        }
        if (newline == std::string_view::npos) break;
        lineStart = newline + 1;
    }
    return result;
}

std::optional<std::pair<std::size_t, std::size_t>>
key_line_span(std::string_view text, const SectionSpan& section, std::string_view key) {
    const auto quotedKey = std::format("\"{}\"", key);
    std::size_t lineStart = section.bodyStart;
    while (lineStart < section.sectionEnd) {
        auto newline = text.find('\n', lineStart);
        auto lineEnd = newline == std::string_view::npos
            ? text.size() : newline;
        if (lineEnd > section.sectionEnd) lineEnd = section.sectionEnd;
        auto line = trim_line(text.substr(lineStart, lineEnd - lineStart));
        auto assignment_for = [&](std::string_view candidate) {
            if (!line.starts_with(candidate)) return false;
            auto rest = line.substr(candidate.size());
            while (!rest.empty()
                   && (rest.front() == ' ' || rest.front() == '\t')) {
                rest.remove_prefix(1);
            }
            return !rest.empty() && rest.front() == '=';
        };
        if (!line.starts_with('#')
            && (assignment_for(key) || assignment_for(quotedKey))) {
            return std::pair{lineStart, assignment_end(text, lineStart)};
        }
        if (newline == std::string_view::npos
            || newline >= section.sectionEnd) break;
        lineStart = newline + 1;
    }
    return std::nullopt;
}

// The assignments of a section, each with its key as written (quotes taken off)
// and its span: what an entry is ordered among.
struct KeyLine {
    std::string key;
    std::size_t start = 0;
    std::size_t end = 0;
};

std::vector<KeyLine> key_lines(std::string_view text, const SectionSpan& section) {
    std::vector<KeyLine> out;
    std::size_t at = section.bodyStart;
    while (at < section.sectionEnd) {
        const auto newline = std::min(text.find('\n', at), text.size());
        const auto line = trim_line(text.substr(at, std::min(newline, section.sectionEnd) - at));
        const auto eq = line.find('=');
        if (line.empty() || line.front() == '#' || eq == std::string_view::npos) {
            at = newline + 1;
            continue;
        }
        auto key = trim_line(line.substr(0, eq));
        if (key.size() >= 2 && key.front() == '"' && key.back() == '"') key = key.substr(1, key.size() - 2);
        const auto end = std::min(assignment_end(text, at), section.sectionEnd);
        out.push_back(KeyLine{std::string(key), at, end});
        at = end + 1;
    }
    return out;
}

// An entry placed in name order among the section's keys: before the first key
// that sorts after it, else after the last key, else first in the body.
void insert_ordered(std::string& text, const SectionSpan& section, std::string_view key,
                    const std::string& entry) {
    const auto keys = key_lines(text, section);
    for (auto const& k : keys)
        if (k.key > key) {
            text.insert(k.start, entry + "\n");
            return;
        }
    if (keys.empty()) {
        if (section.bodyStart == section.headerEnd) text.insert(section.bodyStart, "\n" + entry);
        else                                         text.insert(section.bodyStart, entry + "\n");
        return;
    }
    const auto after = keys.back().end;
    if (after >= text.size()) text += "\n" + entry;
    else                      text.insert(after + 1, entry + "\n");
}

// Whether `dotted` is the shorter of two keys at one path (`mcpplibs.mtest`
// beside `mcpplibs.mtest.gtest`): some key of the section continues it at a
// dot. TOML takes the two only with the shorter quoted (docs/05).
bool dotted_prefix_of_another(std::string_view text, const SectionSpan& section, std::string_view dotted) {
    return std::ranges::any_of(key_lines(text, section), [&](const KeyLine& k) {
        return k.key.starts_with(std::string(dotted) + ".");
    });
}

// The section's keys that `dotted` continues at a dot, written quoted where
// they are not: the shorter key of each pair is the quoted one.
void quote_prefix_keys(std::string& text, const SectionSpan& section, std::string_view dotted) {
    const auto keys = key_lines(text, section);
    for (auto it = keys.rbegin(); it != keys.rend(); ++it) {
        if (!dotted.starts_with(it->key + ".")) continue;
        const auto lead = text.find_first_not_of(" \t", it->start);
        if (lead == std::string::npos || text[lead] == '"') continue;
        if (std::string_view(text).substr(lead, it->key.size()) != it->key) continue;
        text.replace(lead, it->key.size(), std::format("\"{}\"", it->key));
    }
}


} // namespace

std::expected<std::string, std::string>
upsert_dependency_text(std::string_view source,
                       const DependencyTextEdit& edit) {
    auto original = parse_string(source);
    if (!original) {
        return std::unexpected(std::format(
            "invalid manifest before dependency edit: {}",
            original.error().format()));
    }

    if (edit.namespace_.empty()) {
        return std::unexpected(
            "dependency edit requires a canonical non-empty namespace");
    }
    const auto spelling = edit.namespace_ == kDefaultNamespace
        ? edit.shortName
        : std::format("{}.{}", edit.namespace_, edit.shortName);
    auto selector = mcpp::pm::parse_package_selector(spelling);
    if (!selector) return std::unexpected(selector.error().message);
    auto coordinate = mcpp::pm::normalize_package_selector(*selector);
    if (coordinate.namespace_ != edit.namespace_
        || coordinate.shortName != edit.shortName) {
        return std::unexpected(std::format(
            "dependency edit identity ({}, {}) is not canonical",
            edit.namespace_, edit.shortName));
    }
    if (edit.version.empty()) {
        return std::unexpected("dependency edit version is empty");
    }
    for (unsigned char ch : edit.version) {
        if (ch < 0x20 || ch == 0x7f || ch == '"' || ch == '\\') {
            return std::unexpected(
                "dependency edit version contains an unsafe TOML character");
        }
    }
    for (auto const& featureName : edit.features) {
        auto feature = mcpp::pm::parse_package_selector(featureName);
        if (!feature || feature->namespace_) {
            return std::unexpected(std::format(
                "dependency feature '{}' must be one safe atom", featureName));
        }
    }

    auto quoted_list = [](const std::vector<std::string>& items) {
        std::string list;
        for (auto const& item : items) {
            if (!list.empty()) list += ", ";
            list += std::format("\"{}\"", item);
        }
        return list;
    };
    std::string value;
    if (edit.features.empty()) {
        value = std::format("\"{}\"", edit.version);
    } else {
        value = std::format("{{ version = \"{}\", features = [{}] }}", edit.version,
                            quoted_list(edit.features));
    }

    if (edit.table == DependencyTableKind::Feature)
        return std::unexpected("dependency edit names a feature table, which `mcpp add` does not write");
    std::string text(source);
    const std::string table(dependency_table_name(edit.table));
    const std::string baseHeader = std::format("[{}]", table);
    const bool defaultNamespace = edit.namespace_ == kDefaultNamespace;
    const std::string subHeader = std::format("[{}.{}]", table, edit.namespace_);
    const std::string dotted = std::format("{}.{}", edit.namespace_, edit.shortName);

    auto erase_span = [&](std::pair<std::size_t, std::size_t> span) {
        auto end = span.second;
        if (end < text.size() && text[end] == '\n') ++end;
        text.erase(span.first, end - span.first);
    };
    auto insert_in = [&](const SectionSpan& section, const std::string& entry) {
        if (section.bodyStart == section.headerEnd) text.insert(section.bodyStart, "\n" + entry);
        else                                         text.insert(section.bodyStart, entry + "\n");
    };

    // A HEADER THAT REOPENS THE DOTTED TABLE (mcpp#964). The entries of
    // `[<table>.<ns>]` move into `[<table>]` as dotted keys, comments with them,
    // and the header goes: the one form both TOML and this file then hold.
    if (!defaultNamespace) {
        auto doc = mcpp::libs::toml::parse(source);
        const auto path = std::format("{}.{}", table, edit.namespace_);
        if (doc && std::ranges::any_of(doc->redefinitions(), [&](auto const& r) { return r.path == path; }))
            if (auto sub = find_section(text, subHeader)) {
                std::string moved;
                std::size_t at = sub->bodyStart;
                while (at < sub->sectionEnd) {
                    const auto stripped = trim_line(std::string_view(text).substr(at, text.find('\n', at) - at));
                    const auto end = std::min(stripped.empty() || stripped.front() == '#'
                                                  ? std::min(text.find('\n', at), text.size())
                                                  : assignment_end(text, at),
                                              sub->sectionEnd);
                    auto line = std::string(text.substr(at, end - at));
                    if (!stripped.empty() && stripped.front() != '#') {
                        const auto lead = line.find_first_not_of(" \t");
                        line = std::format("{}.{}", edit.namespace_, line.substr(lead));
                    }
                    if (!trim_line(line).empty()) moved += line + "\n";
                    at = end < text.size() ? end + 1 : end;
                }
                text.erase(sub->headerStart, sub->sectionEnd - sub->headerStart);
                while (text.ends_with("\n\n")) text.pop_back();
                if (auto base = find_section(text, baseHeader)) {
                    if (!moved.empty() && moved.back() == '\n') moved.pop_back();
                    insert_in(*base, moved);
                }
            }
    }

    // THE ENTRY IS THE FULL IDENTITY AS A DOTTED KEY, IN NAME ORDER (2026.12.4.1):
    // `mcpplibs.cmdline = "0.2.0"` names one package in every project, where a
    // bare `cmdline` means the default namespace's. A bare key of the same
    // package is replaced by it. A table the manifest writes as a
    // `[<table>.<ns>]` header keeps that form: the short key goes there.
    const std::string shortLine = std::format("{} = {}", edit.shortName, value);
    if (auto sub = find_section(text, subHeader)) {
        // The namespace's own header: the short key there, and no dotted twin.
        if (auto existing = key_line_span(text, *sub, edit.shortName)) {
            text.replace(existing->first, existing->second - existing->first, shortLine);
        } else {
            insert_ordered(text, *sub, edit.shortName, shortLine);
        }
        if (auto base = find_section(text, baseHeader))
            if (auto twin = key_line_span(text, *base, dotted)) erase_span(*twin);
    } else {
        auto base = find_section(text, baseHeader);
        if (base && defaultNamespace)
            if (auto bare = key_line_span(text, *base, edit.shortName)) {
                erase_span(*bare);
                base = find_section(text, baseHeader);
            }
        // THE CANONICAL FORM (mcpp#1043): of a package and a package of its
        // namespace in one table, the shorter key is quoted and only it. A
        // shorter key already here is quoted in place; the new key is quoted
        // when it is the shorter one.
        const bool quoted = base && dotted_prefix_of_another(text, *base, dotted);
        if (base) {
            quote_prefix_keys(text, *base, dotted);
            base = find_section(text, baseHeader);
        }
        const std::string line = std::format("{} = {}", quoted ? std::format("\"{}\"", dotted) : dotted, value);
        if (!base) {
            if (!text.empty() && text.back() != '\n') text += '\n';
            text += std::format("\n{}\n{}\n", baseHeader, line);
        } else if (auto existing = key_line_span(text, *base, dotted)) {
            text.replace(existing->first, existing->second - existing->first, line);
        } else {
            insert_ordered(text, *base, dotted, line);
        }
    }

    auto reparsed = parse_string(text);
    if (!reparsed) {
        return std::unexpected(std::format(
            "dependency edit produced invalid manifest: {}",
            reparsed.error().format()));
    }
    auto const& dependencies = edit.table == DependencyTableKind::Dev   ? reparsed->devDependencies
                             : edit.table == DependencyTableKind::Build ? reparsed->buildDependencies
                                                                        : reparsed->dependencies;
    if (auto doc = mcpp::libs::toml::parse(text); doc && !doc->redefinitions().empty())
        return std::unexpected(std::format(
            "dependency edit would write the table '{}' twice, by a header and by dotted keys",
            doc->redefinitions().front().path));
    auto exact = std::ranges::find_if(
        dependencies, [&](auto const& item) {
            auto const& dep = item.second;
            return dep.namespace_ == edit.namespace_
                && dep.shortName == edit.shortName;
        });
    if (exact == dependencies.end()
        || exact->second.version != edit.version
        || exact->second.features != edit.features) {
        return std::unexpected(std::format(
            "dependency edit did not materialize exact PackageId ({}, {})",
            edit.namespace_, edit.shortName));
    }
    return text;
}


std::expected<std::string, std::string>
upsert_workspace_text(std::string_view source, std::string_view index, std::string_view name,
                      std::string_view version, std::string_view when) {
    if (auto original = parse_string(source); !original)
        return std::unexpected(std::format("invalid manifest before the edit: {}", original.error().format()));
    for (auto const part : {index, name, version, when})
        for (unsigned char ch : part)
            if (ch < 0x20 || ch == 0x7f || ch == '"' || ch == '\\')
                return std::unexpected("the entry holds an unsafe TOML character");
    if (!when.empty() && when != "build" && when != "run" && when != "dev")
        return std::unexpected(std::format("when = '{}' is not a tier; expected build, run or dev", when));
    const auto key = std::format("{}:{}", index, name);
    const auto line = when.empty() ? std::format("\"{}\" = \"{}\"", key, version)
                                   : std::format("\"{}\" = {{ version = \"{}\", when = \"{}\" }}", key, version, when);
    std::string text(source);
    // The table the manifest has, under whichever of its two names it is written (D10); a new
    // one is `[xlings.dependencies]`.
    auto section = find_section(text, "[xlings.dependencies]");
    if (!section) section = find_section(text, "[xlings.workspace]");
    if (section) {
        std::optional<KeyLine> existing;
        for (auto const& k : key_lines(text, *section))
            if (k.key == key || k.key == name) existing = k;
        if (existing) text.replace(existing->start, existing->end - existing->start, line);
        else          insert_ordered(text, *section, key, line);
    } else {
        if (!text.empty() && text.back() != '\n') text += '\n';
        text += std::format("\n[xlings.dependencies]\n{}\n", line);
    }
    auto reparsed = parse_string(text);
    if (!reparsed)
        return std::unexpected(std::format("the edit produced an invalid manifest: {}", reparsed.error().format()));
    if (!reparsed->xlings.workspace.contains(std::string(name)))
        return std::unexpected(std::format("the edit did not state {} in [xlings.{}]", key, reparsed->xlings.table));
    return text;
}

std::expected<std::optional<std::string>, std::string>
remove_workspace_text(std::string_view source, std::string_view index, std::string_view name) {
    if (auto original = parse_string(source); !original)
        return std::unexpected(std::format("invalid manifest before the edit: {}", original.error().format()));
    std::string text(source);
    std::string_view header = "[xlings.dependencies]";
    auto section = find_section(text, header);
    if (!section) section = find_section(text, header = "[xlings.workspace]");
    if (!section) return std::optional<std::string>{};
    const auto key = std::format("{}:{}", index, name);
    std::optional<KeyLine> existing;
    for (auto const& k : key_lines(text, *section))
        if (k.key == key || k.key == name) existing = k;
    if (!existing) return std::optional<std::string>{};
    auto end = existing->end;
    if (end < text.size() && text[end] == '\n') ++end;
    text.erase(existing->start, end - existing->start);
    if (auto after = find_section(text, header); after && key_lines(text, *after).empty()) {
        bool comments = false;
        for (std::size_t at = after->bodyStart; at < after->sectionEnd;) {
            const auto nl = std::min(text.find('\n', at), after->sectionEnd);
            comments = comments || !trim_line(std::string_view(text).substr(at, nl - at)).empty();
            at = nl + 1;
        }
        if (!comments) text.erase(after->headerStart, after->sectionEnd - after->headerStart);
    }
    while (text.ends_with("\n\n")) text.pop_back();
    if (auto reparsed = parse_string(text); !reparsed)
        return std::unexpected(std::format("the edit produced an invalid manifest: {}", reparsed.error().format()));
    return std::optional<std::string>{std::move(text)};
}

std::expected<std::optional<std::string>, std::string>
remove_dependency_text(std::string_view source, std::string_view namespace_,
                       std::string_view shortName, DependencyTableKind table) {
    auto original = parse_string(source);
    if (!original)
        return std::unexpected(std::format("invalid manifest before dependency edit: {}",
                                           original.error().format()));
    if (table == DependencyTableKind::Feature)
        return std::unexpected("dependency edit names a feature table, which `mcpp remove` does not edit");
    std::string text(source);
    const std::string name(dependency_table_name(table));
    const bool defaultNamespace = namespace_ == kDefaultNamespace;
    const auto dotted = std::format("{}.{}", namespace_, shortName);
    bool changed = false;
    auto erase_span = [&](std::pair<std::size_t, std::size_t> span) {
        auto end = span.second;
        if (end < text.size() && text[end] == '\n') ++end;
        text.erase(span.first, end - span.first);
        changed = true;
    };
    // A section with no entry left: only comments and blank lines.
    auto empty_section = [&](const SectionSpan& sec) {
        for (std::size_t at = sec.bodyStart; at < sec.sectionEnd;) {
            const auto nl = std::min(text.find('\n', at), sec.sectionEnd);
            const auto line = trim_line(std::string_view(text).substr(at, nl - at));
            if (!line.empty() && line.front() != '#') return false;
            at = nl + 1;
        }
        return true;
    };

    if (auto base = find_section(text, std::format("[{}]", name))) {
        if (auto span = key_line_span(text, *base, defaultNamespace ? std::string(shortName) : dotted))
            erase_span(*span);
        else if (defaultNamespace)
            if (auto legacy = key_line_span(text, *base, dotted)) erase_span(*legacy);
    }
    if (!defaultNamespace)
        if (auto sub = find_section(text, std::format("[{}.{}]", name, namespace_)))
            if (auto span = key_line_span(text, *sub, shortName)) {
                erase_span(*span);
                if (auto after = find_section(text, std::format("[{}.{}]", name, namespace_));
                    after && empty_section(*after))
                    text.erase(after->headerStart, after->sectionEnd - after->headerStart);
            }
    // An older shape: the default namespace's package as a block of its own,
    // `[<table>.<name>]` holding its source.
    if (!changed && defaultNamespace)
        if (auto block = find_section(text, std::format("[{}.{}]", name, shortName))) {
            text.erase(block->headerStart, block->sectionEnd - block->headerStart);
            changed = true;
        }
    if (!changed) return std::optional<std::string>{};
    while (text.ends_with("\n\n")) text.pop_back();

    auto reparsed = parse_string(text);
    if (!reparsed)
        return std::unexpected(std::format("dependency edit produced invalid manifest: {}",
                                           reparsed.error().format()));
    auto const& family = table == DependencyTableKind::Dev   ? reparsed->devDependencies
                       : table == DependencyTableKind::Build ? reparsed->buildDependencies
                                                             : reparsed->dependencies;
    if (std::ranges::any_of(family, [&](auto const& item) {
            return item.second.namespace_ == namespace_ && item.second.shortName == shortName;
        }))
        return std::unexpected(std::format(
            "dependency edit left the exact PackageId ({}, {}) in [{}]", namespace_, shortName, name));
    return std::optional<std::string>{std::move(text)};
}

// ── the lib root that actually exists ────────────────────────────────────
//
// LIVES HERE, NOT IN mcpp.manifest.types, AND THE REASON IS MEASURED.
// Probing needs the extension table (`mcpp.source_kind`), which this module
// already imports and `types` does not. Adding that import to `types` — a
// module nearly everything depends on — made GCC 16.1 ICE while compiling
// `src/main.cpp`, a file unrelated to the change, and clearing gcm.cache did
// not help. That is the module-poisoning shape this project has hit before: a
// NEW edge into a low-level module whose interface carries std types. So the
// edge is not added; the function moves to where the edge already is.

std::vector<std::filesystem::path> lib_root_candidates(const Manifest& manifest) {
    if (!manifest.lib.path.empty()) return { manifest.lib.path };

    // Convention: `src/<package-tail>.<module-interface-extension>` — ONE
    // candidate per DECLARED extension, not just `.cppm`.
    //
    // A project whose interfaces are `.ixx` says so in
    // `[build] module_extensions`, and the convention used to look only for
    // `src/<tail>.cppm`, a file that does not exist there. Measured on such a
    // package:
    //
    //   $ mcpp pack mathkit
    //        Interface (headers only)      ← the module interface, gone
    //         Withheld (nothing)
    //     Packed …-x86_64-linux-gnu        ← the C-SURFACE tag
    //
    // Both halves silently wrong: nothing publishes the interface, so no
    // consumer can `import mathkit`; and an empty published set is exactly how
    // the packer recognises a C surface, so the package also stops constraining
    // the C++ ABI and the compatibility gate stops checking compiler and
    // stdlib. `mcpp pack` has to follow the project's extension choice on its
    // own — that is what makes `module_extensions` a knob rather than a knob
    // plus a second thing to remember.
    //
    // `extension_table_for` keeps `.cppm` first, so a project that has both
    // keeps today's answer.
    std::string tail = manifest.package.name;
    if (auto p = tail.rfind('.'); p != std::string::npos) tail = tail.substr(p + 1);

    const auto table = mcpp::extension_table_for(manifest.buildConfig.moduleExtensions);
    std::vector<std::filesystem::path> out;
    out.reserve(table.moduleInterface.size());
    for (auto const& ext : table.moduleInterface)
        out.push_back(std::filesystem::path("src") / (tail + ext));
    return out;
}

std::filesystem::path resolve_lib_root_path(const Manifest& manifest,
                                            const std::filesystem::path& projectRoot) {
    auto candidates = lib_root_candidates(manifest);
    std::error_code ec;
    // A Form B `lib` names the file below the archive's wrapping directory
    // the way its `sources` and `include_dirs` do: `*/` stands for that one
    // directory, whatever the archive calls it (mcpp#797).
    if (!manifest.lib.path.empty()) {
        auto it = manifest.lib.path.begin();
        if (it != manifest.lib.path.end() && *it == "*") {
            std::filesystem::path rest;
            for (++it; it != manifest.lib.path.end(); ++it) rest /= *it;
            for (auto const& d : std::filesystem::directory_iterator(projectRoot, ec))
                if (d.is_directory(ec) && std::filesystem::is_regular_file(d.path() / rest, ec))
                    return d.path().lexically_relative(projectRoot) / rest;
        }
    }
    for (auto const& rel : candidates)
        if (std::filesystem::is_regular_file(projectRoot / rel, ec)) return rel;
    // None on disk: hand back the conventional first candidate so the caller's
    // diagnostic names the file it expected rather than nothing at all.
    return candidates.front();
}

} // namespace mcpp::manifest
