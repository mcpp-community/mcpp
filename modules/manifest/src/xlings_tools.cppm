// mcpp.manifest.xlings_tools — the packages of xlings a manifest states: `[xlings.dependencies]`
// and `[feature-xlings.<feature>]` of mcpp.toml, and the same two tables of an index descriptor.
export module mcpp.manifest.xlings_tools;

import std;
import mcpp.libs.toml;
import mcpp.manifest.types;

export namespace mcpp::manifest {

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
std::string_view host_platform_key();

// Retained so the pre-#544 spelling of a `deps` entry keeps parsing while the
// key is deprecated.
std::expected<std::optional<std::string>, std::string>
resolve_host_value(const mcpp::libs::toml::Value& v, std::string_view host);

// One `[xlings.workspace]` entry, normalised.
//
// `target` is the xvm target the shim looks up and the key the file carries;
// `ns` is the index namespace, which qualifies where a version comes from and
// may be written on either half; `version` is empty when the entry asks only
// for presence, which is what `""` means in an authored project file.
struct XlingsEntry {
    std::string ns, target, version;
    // `[<ns>:]<target>[@<version>]` — what `install_packages` is asked for.
    std::string address() const;
    // `[<ns>:]<version>` — what the file's `workspace` object carries. A scope
    // qualifies a version, so with no version there is nothing to qualify.
    std::string pin() const;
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
    std::string authored_line() const;
};

// The inverse: `[<ns>:]<target>[@<version>]` back into its parts. Used by the
// `deps` compatibility path, which receives an address and has to say what the
// equivalent `[xlings.workspace]` line is — and to compare it against one.
XlingsEntry parse_address(std::string_view address);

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

std::expected<WhenSplit, std::string> split_when(const mcpp::libs::toml::Value& v);

// Combine the two halves a namespace may be written on. Both may carry it;
// disagreeing is an error rather than a precedence rule, because a precedence
// rule would make one of the two spellings silently ineffective.
std::expected<XlingsEntry, std::string> make_xlings_entry(std::string_view key, std::string_view value);

// `[xlings.dependencies]` (or `[xlings.workspace]`, its earlier name), named `where` in what it
// says: the packages the project uses, each with the version it uses it at.
std::expected<void, std::string>
read_xlings_packages(const mcpp::libs::toml::Table& table, std::string_view where, XlingsConfig& out);

// `[feature-xlings.<feature>]`, each the same table for one feature of `m`, whose features are
// read before it.
std::expected<void, std::string>
read_feature_xlings(const mcpp::libs::toml::Table& features, Manifest& m);

} // namespace mcpp::manifest

module :private;

import mcpp.toolchain.platform;

namespace mcpp::manifest {

std::string_view host_platform_key() {
    return mcpp::toolchain::platform::xpkg_platform();
}

namespace {

// Split `<scope>:<rest>` on the FIRST colon. xlings writes a namespace this
// way on a version (`"mcpp": "xim:2026.8.30.2"` in a real subos file) and mcpp
// additionally accepts it on the key, so one splitter serves both halves.
std::pair<std::string, std::string> split_scope(std::string_view s) {
    auto pos = s.find(':');
    if (pos == std::string_view::npos) return {"", std::string(s)};
    return {std::string(s.substr(0, pos)), std::string(s.substr(pos + 1))};
}

// Every platform a value speaks for. A plain string yields the single key
// `"*"`, meaning "on every platform"; an object yields its own keys, canonical
// (`macos` folded to `macosx`), with `default` kept as itself.
std::expected<std::vector<std::pair<std::string, std::string>>, std::string>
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
std::optional<std::string>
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

std::expected<ToolWhen, std::string> parse_when(std::string_view w) {
    if (w == "build")  return ToolWhen::Build;
    if (w == "run")    return ToolWhen::Run;
    if (w == "dev")    return ToolWhen::Dev;
    if (w == "always") return ToolWhen::Always;
    return std::unexpected(std::format(
        "when = '{}' is not a tier; expected 'build', 'run' or 'dev' "
        "(omit it for the default, which is every build)", w));
}

} // namespace

std::expected<std::optional<std::string>, std::string>
resolve_host_value(const mcpp::libs::toml::Value& v, std::string_view host) {
    auto vals = platform_values(v);
    if (!vals) return std::unexpected(vals.error());
    return value_for_platform(*vals, host);
}

std::string XlingsEntry::address() const {
    std::string a = ns.empty() ? target : ns + ":" + target;
    if (!version.empty()) a += "@" + version;
    return a;
}

std::string XlingsEntry::pin() const {
    if (version.empty()) return {};
    return ns.empty() ? version : ns + ":" + version;
}

std::string XlingsEntry::authored_line() const {
    auto key = ns.empty() ? target : std::format("\"{}:{}\"", ns, target);
    return std::format("{} = \"{}\"", key, version);
}

XlingsEntry parse_address(std::string_view address) {
    auto at = address.find('@');
    auto head = at == std::string_view::npos ? address : address.substr(0, at);
    auto version = at == std::string_view::npos ? std::string_view{}
                                                : address.substr(at + 1);
    auto [ns, target] = split_scope(head);
    return XlingsEntry{ ns, target, std::string(version) };
}

std::expected<WhenSplit, std::string>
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

std::expected<XlingsEntry, std::string>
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

namespace {

// One entry as this host reads it; nothing where the entry is not of this host.
struct HostEntry { XlingsEntry entry; ToolWhen when = ToolWhen::Always; bool onRequest = false; };

std::expected<std::optional<HostEntry>, std::string>
entry_on_host(const std::string& key, const WhenSplit& scoped,
              const std::vector<std::pair<std::string, std::string>>& values) {
    const auto value = value_for_platform(values, host_platform_key());
    if (!value) return std::nullopt;
    auto entry = make_xlings_entry(key, *value);
    if (!entry) return std::unexpected(entry.error());
    return HostEntry{std::move(*entry), scoped.when, scoped.onRequest};
}

void note_tier(const HostEntry& e, XlingsConfig& out) {
    if (e.when != ToolWhen::Always) out.depWhen[e.entry.address()] = e.when;
    if (e.onRequest) out.onRequest.insert(e.entry.address());
}

} // namespace

std::expected<void, std::string>
read_xlings_packages(const mcpp::libs::toml::Table& table, std::string_view where, XlingsConfig& out) {
    // target -> the spelling it was written under, so a duplicate can name
    // both rather than pick one.
    std::map<std::string, std::string> writtenAs;
    for (auto const& [k, val] : table) {
        auto refuse = [&](std::string_view why) { return std::unexpected(std::format("{} {}: {}", where, k, why)); };
        auto scoped = split_when(val);
        if (!scoped) return refuse(scoped.error());
        auto values = platform_values(*scoped->value);
        if (!values) return refuse(values.error());
        // Every platform, for the descriptor emitter. Resolved per
        // platform rather than stored raw: the emitter wants the answer,
        // and `default` is part of producing it.
        for (auto platform : mcpp::toolchain::platform::xpkg_platforms) {
            auto v = value_for_platform(*values, platform);
            if (!v) continue;
            auto e = make_xlings_entry(k, *v);
            if (!e) return refuse(e.error());
            out.workspaceByPlatform[std::string(platform)].push_back(e->address());
        }
        auto on_host = entry_on_host(k, *scoped, *values);
        if (!on_host) return refuse(on_host.error());
        if (!*on_host) continue;   // not declared on this host
        auto const& entry = (*on_host)->entry;
        if (auto prev = writtenAs.find(entry.target); prev != writtenAs.end())
            return std::unexpected(std::format("{} names '{}' twice, as '{}' and as '{}'; write it once",
                                               where, entry.target, prev->second, k));
        writtenAs.emplace(entry.target, k);
        out.workspace[entry.target] = entry.pin();
        out.deps.push_back(entry.address());
        note_tier(**on_host, out);
    }
    return {};
}

namespace {

std::expected<void, std::string>
read_feature_packages(const std::string& feature, const mcpp::libs::toml::Table& table, XlingsConfig& out) {
    for (auto const& [k, val] : table) {
        auto refuse = [&](std::string_view why) {
            return std::unexpected(std::format("[feature-xlings.{}] {}: {}", feature, k, why)); };
        auto scoped = split_when(val);
        if (!scoped) return refuse(scoped.error());
        auto values = platform_values(*scoped->value);
        if (!values) return refuse(values.error());
        auto on_host = entry_on_host(k, *scoped, *values);
        if (!on_host) return refuse(on_host.error());
        if (!*on_host) continue;
        auto const& entry = (*on_host)->entry;
        out.featureDeps[feature].push_back(entry.address());
        out.featurePins[entry.address()] = entry.pin();
        note_tier(**on_host, out);
    }
    return {};
}

} // namespace

std::expected<void, std::string>
read_feature_xlings(const mcpp::libs::toml::Table& features, Manifest& m) {
    for (auto const& [feature, table] : features) {
        if (!m.featuresMap.contains(feature)) {
            std::string known;
            for (auto const& [f, _] : m.featuresMap) known += (known.empty() ? "" : ", ") + f;
            m.schemaWarnings.push_back(std::format(
                "[feature-xlings.{}] names a feature no [features] table declares, so nothing it lists is "
                "ever installed. {}", feature,
                known.empty() ? std::string("This package declares no features.")
                              : std::format("Declared features: {}.", known)));
        }
        if (!table.is_table())
            return std::unexpected(std::format("[feature-xlings.{}] must be a table of package = version", feature));
        if (auto r = read_feature_packages(feature, table.as_table(), m.xlings); !r) return r;
    }
    return {};
}

} // namespace mcpp::manifest
