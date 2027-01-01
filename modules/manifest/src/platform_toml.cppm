// mcpp.manifest.platform_toml -- the TOML reading of a platform statement
// (SPEC-013 §2; design 2026-10-28 §4, §5.2, §6.1).
//
// One reader for the three places the same keys are written: a platform
// package's `[platform]` section, a `[target.<selector>]` table of a project or
// of config.toml, and `[host]`. The tier and the file travel with every value,
// so a merged statement reports where each of its fields came from.
//
// Type errors are refusals naming the key. A key this engine does not know is
// recorded as a warning (`--strict` refuses it), as `[target.<selector>]`
// does: a package written for a newer engine still loads, and states its floor
// with `[package] mcpp` (R9.8).

export module mcpp.manifest.platform_toml;

import std;
import mcpp.libs.toml;
import mcpp.manifest.platform;
import mcpp.pm.dep_spec;

export namespace mcpp::manifest::platform {

struct Reader {
    std::filesystem::path     file;       // the file the values are written in
    Tier                      tier = Tier::Platform;
    std::vector<std::string>* warnings = nullptr;

    Origin at(const mcpp::libs::toml::Value& v, std::string key) const;
    std::filesystem::path absolute(const std::string& written) const;

    std::expected<std::vector<std::string>, std::string>
    strings(const mcpp::libs::toml::Value& v, std::string_view where) const;

    // A package: `"<name>@<version>"`, a dependency table with `name`, or —
    // where allowed — `false` (a layer the platform does not provide) and
    // `{ program = "<name>" }` (a tool found rather than built).
    std::expected<PackageRef, std::string>
    ref(const mcpp::libs::toml::Value& v, std::string_view where, bool allowOff, bool allowProgram) const;

    // `overriding`: the table of an override tier (this machine's config.toml,
    // the project), which may adjust the runner below it without a command
    // (`{ enabled = true }`).
    std::expected<Runner, std::string> runner(const mcpp::libs::toml::Value& v, std::string_view where,
                                              bool overriding = false) const;

    std::expected<void, std::string>
    flags(const mcpp::libs::toml::Table& t, std::string_view where, Flags& out,
          std::vector<CfgFlags>* cfg) const;

    std::expected<void, std::string>
    link(const mcpp::libs::toml::Table& t, std::string_view where, Link& out) const;

    // One entry of `link.inputs`: `{ file = "..." }` or `{ from = [...], as = "..." }`.
    std::expected<LinkInput, std::string>
    link_input(const mcpp::libs::toml::Value& e, std::string_view key) const;

    std::expected<void, std::string>
    layers(const mcpp::libs::toml::Value& v, std::string_view where,
           std::map<std::string, LayerEntry>& out) const;

    std::expected<void, std::string>
    tools(const mcpp::libs::toml::Value& v, std::string_view where,
          std::map<std::string, ToolEntry>& out) const;

    std::expected<Carrier, std::string> carrier(const mcpp::libs::toml::Value& v, std::string_view where) const;
    std::expected<std::vector<Carrier>, std::string>
    carriers(const mcpp::libs::toml::Value& v, std::string_view where) const;

    // A system's `kernel-abi` table: the measurement and the payload layout.
    std::expected<SystemSpec::KernelAbi, std::string>
    system_kernel_abi(const mcpp::libs::toml::Value& v, std::string_view where) const;

    // A list of `<os>-<arch>` pairs (`runner.hosts`, `carrier.hosts`).
    std::expected<std::vector<std::string>, std::string>
    host_pairs(const mcpp::libs::toml::Value& v, std::string_view where) const;

    // `[platform]` of a platform package.
    std::expected<Statement, std::string> statement(const mcpp::libs::toml::Table& t) const;
    std::expected<RowSpec, std::string> define(const mcpp::libs::toml::Table& t, std::string_view where) const;
    std::expected<ProviderSpec, std::string> provider(const mcpp::libs::toml::Table& t, std::string_view where) const;
    std::expected<PayloadSpec, std::string> payload(const mcpp::libs::toml::Table& t, std::string_view where) const;

    // The platform part of one `[target.<selector>]` table (the keys of
    // `kOverrideKeys`, plus `runner` and `runners`, which the table already
    // had) or of `[host]` (selector empty: `platform` only).
    std::expected<Override, std::string>
    override_(const mcpp::libs::toml::Table& t, std::string_view selector) const;

    void warn(std::string text) const { if (warnings) warnings->push_back(std::move(text)); }
};

// A reference as a dependency of a generated manifest: `<name> = { ... }` beneath `[dependencies.<namespace>]`, its
// source and what it asks of the package. The inverse of the table form that `Reader::ref` reads.
std::string dependency_entry(const PackageRef& r);

} // namespace mcpp::manifest::platform

// ── implementation ──────────────────────────────────────────────────────────

namespace mcpp::manifest::platform {

namespace {

namespace toml = mcpp::libs::toml;

std::string list_of(std::span<const std::string_view> keys) {
    std::string out;
    for (auto k : keys) { if (!out.empty()) out += ", "; out += k; }
    return out;
}

// The containers an object comes in (SPEC-016 §2): a row's and a system's
// `object-format`.
bool is_object_format(std::string_view f) {
    return f == "elf" || f == "mach-o" || f == "pe" || f == "wasm" || f == "coff";
}

bool contains(std::span<const std::string_view> keys, std::string_view k) {
    return std::ranges::find(keys, k) != keys.end();
}

// The first `{tool:<name>}` of `word` whose name is no role, as it is written.
std::optional<std::string> unknown_tool_role(std::string_view word) {
    for (auto t = find_tool_word(word); t; t = find_tool_word(word, t->at + t->size))
        if (!contains(kSealToolRoles, t->name)) return std::string(word.substr(t->at, t->size));
    return std::nullopt;
}

void split_name(PackageRef& r) {
    if (r.name.empty()) return;
    const auto dot = r.name.find('.');
    if (dot == std::string::npos) {
        r.spec.namespace_ = std::string(mcpp::pm::kDefaultNamespace);
        r.spec.shortName = r.name;
        r.spec.namespaceOmitted = true;
    } else {
        r.spec.namespace_ = r.name.substr(0, dot);
        r.spec.shortName = r.name.substr(dot + 1);
        r.spec.namespaceOmitted = false;
    }
}

} // namespace

Origin Reader::at(const toml::Value& v, std::string key) const {
    return Origin{ tier, file.generic_string(), static_cast<int>(v.position.line), std::move(key) };
}

std::filesystem::path Reader::absolute(const std::string& written) const {
    std::filesystem::path p(written);
    if (p.is_relative()) {
        std::error_code ec;
        auto dir = file.parent_path();
        if (dir.is_relative()) dir = std::filesystem::absolute(dir, ec);
        p = dir / p;
    }
    return p.lexically_normal();
}

std::expected<std::vector<std::string>, std::string>
Reader::strings(const toml::Value& v, std::string_view where) const {
    if (!v.is_array())
        return std::unexpected(std::format("{} must be an array of strings", where));
    std::vector<std::string> out;
    for (auto const& e : v.as_array()) {
        if (!e.is_string())
            return std::unexpected(std::format("{} must contain only strings", where));
        out.push_back(e.as_string());
    }
    return out;
}

std::string dependency_entry(const PackageRef& r) {
    auto const& sp = r.spec;
    std::vector<std::string> keys;
    if (!sp.path.empty()) keys.push_back("path = " + toml::escape_string(sp.path));
    else if (!sp.git.empty()) {
        keys.push_back("git = " + toml::escape_string(sp.git));
        keys.push_back(std::format("{} = {}", sp.gitRefKind.empty() ? "rev" : sp.gitRefKind, toml::escape_string(sp.gitRev)));
    } else keys.push_back("version = " + toml::escape_string(sp.version));
    if (!sp.features.empty()) {
        std::string asked;
        for (auto const& f : sp.features) asked += (asked.empty() ? "" : ", ") + toml::escape_string(f);
        keys.push_back("features = [" + asked + "]");
    }
    if (!sp.defaultFeatures) keys.push_back("default-features = false");
    std::string value;
    for (auto const& k : keys) value += (value.empty() ? "" : ", ") + k;
    return std::format("[dependencies.{}]\n{} = {{ {} }}\n", sp.namespace_.empty() ? std::string("mcpplibs") : sp.namespace_,
                       sp.shortName, value);
}

std::expected<PackageRef, std::string>
Reader::ref(const toml::Value& v, std::string_view where, bool allowOff, bool allowProgram) const {
    PackageRef r;
    if (v.is_bool()) {
        if (allowOff && !v.as_bool()) { r.off = true; return r; }
        return std::unexpected(std::format(
            "{} must be a package reference{}", where, allowOff ? " or false" : ""));
    }
    if (v.is_string()) {
        auto parsed = parse_ref_text(v.as_string());
        if (!parsed) return std::unexpected(std::format("{}: {}", where, parsed.error()));
        // A payload supplies a layer; a platform, a tool or a carrier is a
        // package of the graph.
        if (!parsed->payload.empty() && !allowOff)
            return std::unexpected(std::format(
                "{}: '{}' is an ecosystem payload, which supplies a target-side layer; name a "
                "package here (\"<name>@<version>\")", where, parsed->payload));
        return std::move(*parsed);
    }
    if (!v.is_table())
        return std::unexpected(std::format(
            "{} must be \"<name>@<version>\" or a table such as {{ path = \"<dir>\" }}", where));
    auto const& t = v.as_table();
    if (auto it = t.find("program"); it != t.end()) {
        if (!allowProgram)
            return std::unexpected(std::format(
                "{}: `program` names a program found on this machine and is accepted "
                "for a tool only", where));
        if (!it->second.is_string() || it->second.as_string().empty())
            return std::unexpected(std::format("{}.program must be a program name", where));
        if (t.size() != 1)
            return std::unexpected(std::format(
                "{}: {{ program = \"...\" }} takes no other key", where));
        r.program = it->second.as_string();
        return r;
    }
    for (auto const& [k, val] : t) {
        auto key = std::format("{}.{}", where, k);
        auto str = [&]() -> std::expected<std::string, std::string> {
            if (!val.is_string() || val.as_string().empty())
                return std::unexpected(std::format("{} must be a non-empty string", key));
            return val.as_string();
        };
        if (k == "name") {
            auto s = str(); if (!s) return std::unexpected(s.error());
            r.name = *s;
        } else if (k == "version") {
            auto s = str(); if (!s) return std::unexpected(s.error());
            r.spec.version = *s;
        } else if (k == "path") {
            auto s = str(); if (!s) return std::unexpected(s.error());
            r.spec.path = absolute(*s).generic_string();
        } else if (k == "git") {
            auto s = str(); if (!s) return std::unexpected(s.error());
            r.spec.git = *s;
        } else if (k == "rev" || k == "tag" || k == "branch") {
            auto s = str(); if (!s) return std::unexpected(s.error());
            if (!r.spec.gitRefKind.empty())
                return std::unexpected(std::format(
                    "{}: one of rev / tag / branch, not both {} and {}", where, r.spec.gitRefKind, k));
            r.spec.gitRev = *s;
            r.spec.gitRefKind = k;
        } else if (k == "features") {
            auto s = strings(val, key); if (!s) return std::unexpected(s.error());
            r.spec.features = std::move(*s);
        } else if (k == "default-features") {
            if (!val.is_bool())
                return std::unexpected(std::format("{} must be true or false", key));
            r.spec.defaultFeatures = val.as_bool();
            r.spec.defaultFeaturesDeclared = true;
        } else if (k == "published") {
            if (!allowProgram)
                return std::unexpected(std::format(
                    "{}: `published` names the finished program of a tool and is accepted in `tools` only", key));
            auto s = str(); if (!s) return std::unexpected(s.error());
            auto parsed = parse_ref_text(*s);
            if (!parsed || parsed->payload.empty())
                return std::unexpected(std::format(
                    "{} must be an ecosystem payload, \"xim:<name>@<version>\", not '{}'", key, *s));
            r.published = parsed->payload;
        } else {
            warn(std::format(
                "{}: '{}' is not a key of a package reference (ignored); the keys are name, version, "
                "path, git, rev, tag, branch, features, default-features{}",
                where, k, allowProgram ? ", published, or program alone" : ""));
        }
    }
    const int sources = int(!r.spec.version.empty()) + int(!r.spec.path.empty())
                      + int(!r.spec.git.empty());
    if (sources != 1)
        return std::unexpected(std::format(
            "{} must name exactly one source: version, path or git", where));
    if (!r.spec.git.empty() && r.spec.gitRev.empty())
        return std::unexpected(std::format("{}: a git source needs one of rev / tag / branch", where));
    if (r.spec.git.empty() && !r.spec.gitRev.empty())
        return std::unexpected(std::format("{}: {} applies to a git source", where, r.spec.gitRefKind));
    if (!r.spec.version.empty() && r.name.empty())
        return std::unexpected(std::format(
            "{}: a version names the package too: {{ name = \"<name>\", version = \"<version>\" }}, "
            "or \"<name>@<version>\"", where));
    // A repository is not read before its package is fetched, and its URL does
    // not say the package's name; a git reference names it.
    if (!r.spec.git.empty() && r.name.empty())
        return std::unexpected(std::format(
            "{}: a git source names the package too: {{ name = \"<name>\", git = \"<url>\", ... }}",
            where));
    split_name(r);
    return r;
}

std::expected<Runner, std::string> Reader::runner(const toml::Value& v, std::string_view where,
                                                  bool overriding) const {
    Runner r;
    r.origin = at(v, std::string(where));
    r.set = true;
    // `runner = true | false`: an override's consent alone, `{ enabled = ... }`.
    // A runner's statement (a platform's, a provider's) states its command.
    if (v.is_bool()) {
        if (!overriding)
            return std::unexpected(std::format(
                "{} states a runner by its command: an array of strings or {{ cmd = [...] }}; "
                "`true` and `false` enable or disable a runner stated elsewhere", where));
        r.enabled = v.as_bool();
        r.enabledSet = true;
        r.set = false;
        return r;
    }
    if (v.is_array()) {
        auto c = strings(v, where);
        if (!c) return std::unexpected(c.error());
        r.cmd = std::move(*c);
    } else if (v.is_table()) {
        for (auto const& [k, val] : v.as_table()) {
            auto key = std::format("{}.{}", where, k);
            if (k == "cmd") {
                auto c = strings(val, key);
                if (!c) return std::unexpected(c.error());
                r.cmd = std::move(*c);
            } else if (k == "host") {
                if (!val.is_string() || (val.as_string() != "same-arch" && val.as_string() != "any"))
                    return std::unexpected(std::format(
                        "{} must be \"same-arch\" (the artifact runs on a machine of its "
                        "architecture) or \"any\" (the runner reaches it from any machine)", key));
                r.host = val.as_string();
            } else if (k == "exclusive") {
                if (!val.is_bool()) return std::unexpected(std::format("{} must be true or false", key));
                r.exclusive = val.as_bool();
                r.exclusiveSet = true;
            } else if (k == "enabled") {
                if (!val.is_bool()) return std::unexpected(std::format("{} must be true or false", key));
                r.enabled = val.as_bool();
                r.enabledSet = true;
            } else if (k == "longlived") {
                if (!val.is_bool()) return std::unexpected(std::format("{} must be true or false", key));
                r.longlived = val.as_bool();
                r.longlivedSet = true;
            } else if (k == "hosts") {
                auto h = host_pairs(val, key);
                if (!h) return std::unexpected(h.error());
                r.hosts = std::move(*h);
                r.hostsSet = true;
            } else if (k == "requires") {
                auto w = strings(val, key);
                if (!w) return std::unexpected(w.error());
                r.requires_ = std::move(*w);
            } else if (k == "argv0") {
                auto w = strings(val, key);
                if (!w) return std::unexpected(w.error());
                if (std::ranges::none_of(*w, [](const std::string& s) { return s.find("{}") != std::string::npos; }))
                    return std::unexpected(std::format(
                        "{} must place the name with `{{}}`, for example [\"--argv0={{}}\"]", key));
                r.argv0 = std::move(*w);
            } else if (k == "package") {
                if (!val.is_string() || !val.as_string().contains(':') || val.as_string().contains('@'))
                    return std::unexpected(std::format(
                        "{} must name the runner's package, for example \"xim:okrun\"; the version is what "
                        "`floor` answers", key));
                r.package = val.as_string();
            } else if (k == "floor") {
                auto w = strings(val, key);
                if (!w) return std::unexpected(w.error());
                if (w->size() < 2 || std::ranges::none_of(*w, [](const std::string& s) { return s.find("{}") != std::string::npos; }))
                    return std::unexpected(std::format(
                        "{} must be a command of [platform.tools] with the artifact as `{{}}`, for example "
                        "[\"okld\", \"inspect\", \"{{}}\"]", key));
                r.floor = std::move(*w);
            } else if (k == "test_env") {
                if (!val.is_table())
                    return std::unexpected(std::format("{} must be a table of variables, for example {{ NAME = \"1\" }}", key));
                for (auto const& [name, value] : val.as_table()) {
                    if (name.empty() || name.contains('=') || !value.is_string())
                        return std::unexpected(std::format("{}.{} must be a string, the variable's value", key, name));
                    r.testEnv[name] = value.as_string();
                }
            } else if (k == "not_run_exit") {
                if (!val.is_int() || val.as_int() < 1 || val.as_int() > 255)
                    return std::unexpected(std::format(
                        "{} must be a status from 1 to 255, by which the runner says that it ran nothing", key));
                r.notRunExit = static_cast<int>(val.as_int());
            } else if (k == "built-as") {
                if (!val.is_table())
                    return std::unexpected(std::format(
                        "{} must be a table of \"<os>-<arch>\" = \"<triple>\"", key));
                for (auto const& [pair, triple] : val.as_table()) {
                    if (!mcpp::manifest::platform::is_host_pair(pair) || !triple.is_string()
                        || triple.as_string().empty())
                        return std::unexpected(std::format(
                            "{}.{} must name the identity the runner of that host pair is built as, "
                            "for example \"freebsd-x86_64\" = \"x86_64-freebsd-musl\"", key, pair));
                    r.builtAs[pair] = triple.as_string();
                }
            } else {
                warn(std::format(
                    "{}: '{}' is not a key of a runner (ignored); the keys are cmd, host, hosts, "
                    "exclusive, requires, argv0, package, floor, test_env, not_run_exit, enabled, longlived, built-as", where, k));
            }
        }
    } else {
        return std::unexpected(std::format(
            "{} must be an array of strings or {{ cmd = [...], host = \"same-arch\" }}{}", where,
            overriding ? ", or true / false to enable or disable the runner stated for the row" : ""));
    }
    // An override table adjusts the runner below it: without `cmd` it states
    // the keys it writes and replaces no command.
    if (r.cmd.empty() && overriding && v.is_table() && !v.as_table().contains("cmd")) {
        r.set = false;
        return r;
    }
    if (r.cmd.empty())
        return std::unexpected(std::format(
            "{} has an empty command; an empty template would run nothing and report success", where));
    return r;
}

std::expected<void, std::string>
Reader::flags(const toml::Table& t, std::string_view where, Flags& out,
              std::vector<CfgFlags>* cfg) const {
    for (auto const& [k, v] : t) {
        auto key = std::format("{}.{}", where, k);
        if (cfg && v.is_table() && k.starts_with("cfg(") && k.ends_with(")")) {
            CfgFlags c;
            c.predicate = k;
            c.origin = at(v, std::format("{}.'{}'", where, k));
            if (auto r = flags(v.as_table(), std::format("{}.'{}'", where, k), c.flags, nullptr); !r)
                return r;
            cfg->push_back(std::move(c));
            continue;
        }
        std::vector<std::string>* dst =
              k == "cflags"   ? &out.cflags
            : k == "cxxflags" ? &out.cxxflags
            : k == "asmflags" ? &out.asmflags
            : k == "ldflags"  ? &out.ldflags
            : nullptr;
        if (!dst) {
            warn(std::format(
                "{} has unsupported key '{}' (ignored); the keys are {}{}", where, k, list_of(kBuildKeys),
                cfg ? ", and 'cfg(...)' tables of the same keys" : ""));
            continue;
        }
        auto s = strings(v, key);
        if (!s) return std::unexpected(s.error());
        dst->insert(dst->end(), s->begin(), s->end());
    }
    return {};
}

std::expected<LinkInput, std::string>
Reader::link_input(const toml::Value& e, std::string_view key) const {
    if (!e.is_table())
        return std::unexpected(std::format(
            "{} must contain only tables: {{ file = \"...\" }} or "
            "{{ from = [...], as = \"...\" }}", key));
    LinkInput in;
    for (auto const& [ik, iv] : e.as_table()) {
        auto ikey = std::format("{}.{}", key, ik);
        if (ik == "file") {
            if (!iv.is_string() || iv.as_string().empty())
                return std::unexpected(std::format("{} must be a path", ikey));
            in.file = absolute(iv.as_string()).generic_string();
        } else if (ik == "from") {
            auto s = strings(iv, ikey);
            if (!s) return std::unexpected(s.error());
            if (s->empty())
                return std::unexpected(std::format("{} is empty; it names a program", ikey));
            in.from = std::move(*s);
        } else if (ik == "as") {
            if (!iv.is_string() || iv.as_string().empty()
                || iv.as_string().find_first_of("/\\") != std::string::npos)
                return std::unexpected(std::format("{} must be a file name", ikey));
            in.as = iv.as_string();
        } else {
            warn(std::format(
                "{}: '{}' is not a key of a link input (ignored); the keys are file, "
                "or from and as", key, ik));
        }
    }
    if (in.file.empty() == in.from.empty())
        return std::unexpected(std::format(
            "{}: an input is {{ file = \"...\" }} or {{ from = [...], as = \"...\" }}", key));
    if (!in.from.empty() && in.as.empty())
        return std::unexpected(std::format(
            "{}: an input made by a program names the file it is saved as (`as`)", key));
    return in;
}

std::expected<void, std::string>
Reader::link(const toml::Table& t, std::string_view where, Link& out) const {
    for (auto const& [k, v] : t) {
        auto key = std::format("{}.{}", where, k);
        auto text = [&](Text& dst, bool needsName) -> std::expected<void, std::string> {
            if (!v.is_string() || v.as_string().empty())
                return std::unexpected(std::format("{} must be a non-empty string", key));
            // A name pattern holds `{name}` exactly once and names no directory
            // (the rule `mcpp::platform::split_name_pattern` applies).
            const std::string_view s = v.as_string();
            const auto first = s.find("{name}");
            if (needsName && (first == std::string_view::npos
                              || s.find("{name}", first + 1) != std::string_view::npos))
                return std::unexpected(std::format(
                    "{} = \"{}\" names the artifact as {{name}} exactly once; "
                    "for example \"{{name}}.oke\"", key, s));
            if (needsName && s.find_first_of("/\\") != std::string_view::npos)
                return std::unexpected(std::format(
                    "{} = \"{}\" is a file name pattern; it names no directory", key, s));
            dst = Text{ v.as_string(), at(v, key), true };
            return {};
        };
        if (k == "driver") {
            if (!v.is_string() || (v.as_string() != "compiler" && v.as_string() != "lld"))
                return std::unexpected(std::format(
                    "{} must be \"compiler\" (the compiler driver links) or \"lld\" "
                    "(ld.lld itself links, with `flags`)", key));
            out.driver = Text{ v.as_string(), at(v, key), true };
        } else if (k == "flags") {
            auto s = strings(v, key);
            if (!s) return std::unexpected(s.error());
            out.flags = Words{ std::move(*s), at(v, key), true };
        } else if (k == "start") {
            if (auto r = text(out.start, false); !r) return r;
        } else if (k == "script") {
            if (auto r = text(out.script, false); !r) return r;
            out.script.value = absolute(out.script.value).generic_string();
        } else if (k == "exe") {
            if (auto r = text(out.exe, true); !r) return r;
            if (!out.exe.value.starts_with("{name}"))
                return std::unexpected(std::format(
                    "{} = \"{}\": an executable's name begins with the target's name; "
                    "write \"{{name}}<suffix>\", for example \"{{name}}.oke\"", key, out.exe.value));
        } else if (k == "shared") {
            if (auto r = text(out.shared, true); !r) return r;
        } else if (k == "inputs") {
            if (!v.is_array())
                return std::unexpected(std::format(
                    "{} must be an array of {{ file = \"...\" }} or {{ from = [...], as = \"...\" }}", key));
            out.inputs.clear();
            for (auto const& e : v.as_array()) {
                auto in = link_input(e, key);
                if (!in) return std::unexpected(in.error());
                out.inputs.push_back(std::move(*in));
            }
            out.inputsOrigin = at(v, key);
            out.inputsSet = true;
        } else if (k == "seal") {
            if (!v.is_array())
                return std::unexpected(std::format(
                    "{} must be an array of commands, for example [[\"okld\", \"check\", \"{{}}\"]]", key));
            out.seal.clear();
            for (auto const& e : v.as_array()) {
                auto s = strings(e, key + "[]");
                if (!s) return std::unexpected(std::format(
                    "{} must be an array of commands, each an array of strings", key));
                if (s->empty())
                    return std::unexpected(std::format("{} has an empty command", key));
                for (auto const& word : *s)
                    if (auto bad = unknown_tool_role(word))
                        return std::unexpected(std::format(
                            "{}: '{}' names no tool of a toolchain; the roles of {{tool:<role>}} are {}",
                            key, *bad, list_of(kSealToolRoles)));
                out.seal.push_back(std::move(*s));
            }
            out.sealOrigin = at(v, key);
            out.sealSet = true;
        } else {
            warn(std::format(
                "{} has unsupported key '{}' (ignored); the keys are {}", where, k, list_of(kLinkKeys)));
        }
    }
    return {};
}

std::expected<void, std::string>
Reader::layers(const toml::Value& v, std::string_view where,
               std::map<std::string, LayerEntry>& out) const {
    if (!v.is_table())
        return std::unexpected(std::format(
            "{} must be a table of <layer> = <package> | false, for example "
            "c-abi = \"openkal-musl@0.22.6\"", where));
    for (auto const& [k, val] : v.as_table()) {
        auto key = std::format("{}.{}", where, k);
        if (!is_layer(k))
            return std::unexpected(std::format(
                "{}: '{}' is not a target-side layer; the layers are {}", where, k, list_of(kLayers)));
        auto r = ref(val, key, /*allowOff=*/true, /*allowProgram=*/false);
        if (!r) return std::unexpected(r.error());
        out[k] = LayerEntry{ std::move(*r), at(val, key) };
    }
    return {};
}

std::expected<void, std::string>
Reader::tools(const toml::Value& v, std::string_view where,
              std::map<std::string, ToolEntry>& out) const {
    if (!v.is_table())
        return std::unexpected(std::format(
            "{} must be a table of <program> = <package> | {{ program = \"<name>\" }}", where));
    for (auto const& [k, val] : v.as_table()) {
        auto key = std::format("{}.{}", where, k);
        auto r = ref(val, key, /*allowOff=*/false, /*allowProgram=*/true);
        if (!r) return std::unexpected(r.error());
        out[k] = ToolEntry{ std::move(*r), at(val, key) };
    }
    return {};
}

// `kernel-abi.packed = { macro, bits }`: the macro that packs the version and
// the widths of its fields, stated together.
std::expected<void, std::string> read_packed(const mcpp::libs::toml::Value& v, const std::string& key,
                                            SystemSpec::KernelAbi& k) {
    if (!v.is_table()) return std::unexpected(std::format("{} must be {{ macro, bits }}", key));
    for (auto const& [pk, pv] : v.as_table()) {
        if (pk == "macro" && pv.is_string()) { k.packed = pv.as_string(); continue; }
        if (pk != "bits" || !pv.is_array())
            return std::unexpected(std::format("{}: {{ macro = \"<name>\", bits = [<width>, ...] }}", key));
        for (auto const& b : pv.as_array()) {
            if (!b.is_int() || b.as_int() <= 0 || b.as_int() > 32)
                return std::unexpected(std::format("{}.bits holds widths from 1 to 32", key));
            k.bits.push_back(static_cast<int>(b.as_int()));
        }
    }
    if (k.packed.empty() || k.bits.empty())
        return std::unexpected(std::format("{}: `macro` and `bits` are stated together", key));
    return {};
}

std::expected<SystemSpec::KernelAbi, std::string>
Reader::system_kernel_abi(const toml::Value& v, std::string_view where) const {
    if (!v.is_table()) return std::unexpected(std::format("{} must be a table", where));
    SystemSpec::KernelAbi k;
    for (auto const& [kk, kv] : v.as_table()) {
        const auto key = std::format("{}.{}", where, kk);
        if (!contains(kSystemKernelAbiKeys, kk))
            return std::unexpected(std::format("{}: not a key of kernel-abi; the keys are {}", key,
                                               list_of(kSystemKernelAbiKeys)));
        if (kk == "version") {
            auto w = strings(kv, key);
            if (!w) return std::unexpected(w.error());
            k.version = std::move(*w);
        } else if (kk == "packed") {
            if (auto r = read_packed(kv, key, k); !r) return std::unexpected(r.error());
        } else {
            if (!kv.is_string() || kv.as_string().empty())
                return std::unexpected(std::format("{} must be a non-empty string", key));
            (kk == "header" ? k.header : kk == "include" ? k.include
             : kk == "package" ? k.package : k.archInclude) = kv.as_string();
        }
    }
    if (k.header.empty())
        return std::unexpected(std::format("{}: `header` names the header a probe includes", where));
    if (k.version.empty() && k.packed.empty())
        return std::unexpected(std::format("{}: `version` or `packed` says how the version is read", where));
    if (!k.version.empty() && !k.bits.empty() && k.version.size() != k.bits.size())
        return std::unexpected(std::format("{}: `version` and `packed.bits` name the same parts", where));
    if (!k.archInclude.empty() && k.archInclude.find("{arch}") == std::string::npos)
        return std::unexpected(std::format("{}.arch-include names the architecture as {{arch}}", where));
    return k;
}

std::expected<std::vector<std::string>, std::string>
Reader::host_pairs(const toml::Value& v, std::string_view where) const {
    auto w = strings(v, where);
    if (!w) return std::unexpected(w.error());
    for (auto const& p : *w)
        if (!mcpp::manifest::platform::is_host_pair(p))
            return std::unexpected(std::format(
                "{}: '{}' is not a system and an architecture; write \"<os>-<arch>\", "
                "for example \"linux-x86_64\"", where, p));
    return w;
}

// `carrier` is one table or an array of them (design 2026-10-29 §4.5).
std::expected<std::vector<Carrier>, std::string>
Reader::carriers(const toml::Value& v, std::string_view where) const {
    std::vector<Carrier> out;
    if (v.is_table()) {
        auto c = carrier(v, where);
        if (!c) return std::unexpected(c.error());
        out.push_back(std::move(*c));
        return out;
    }
    if (!v.is_array())
        return std::unexpected(std::format(
            "{} must be a table {{ package, section, main }} or an array of them", where));
    std::size_t i = 0;
    for (auto const& e : v.as_array()) {
        auto c = carrier(e, std::format("{}[{}]", where, i++));
        if (!c) return std::unexpected(c.error());
        if (c->build != "row") {
            warn(std::format(
                "{}[{}]: build = \"{}\" is a carrier model this mcpp does not build (skipped); "
                "it builds \"row\"", where, i - 1, c->build));
            continue;
        }
        out.push_back(std::move(*c));
    }
    return out;
}

std::expected<Carrier, std::string> Reader::carrier(const toml::Value& v, std::string_view where) const {
    if (!v.is_table())
        return std::unexpected(std::format(
            "{} must be {{ package = \"<name>@<version>\", section = \"<name>\" }}", where));
    Carrier c;
    c.origin = at(v, std::string(where));
    c.set = true;
    for (auto const& [k, val] : v.as_table()) {
        auto key = std::format("{}.{}", where, k);
        if (k == "package") {
            auto r = ref(val, key, false, false);
            if (!r) return std::unexpected(r.error());
            c.package = std::move(*r);
        } else if (k == "section") {
            if (!val.is_string() || val.as_string().empty())
                return std::unexpected(std::format("{} must be a section name", key));
            c.section = val.as_string();
        } else if (k == "main") {
            if (!val.is_string() || val.as_string().empty())
                return std::unexpected(std::format("{} must be a source file of the package", key));
            c.main = absolute(val.as_string()).generic_string();
        } else if (k == "hosts") {
            auto h = host_pairs(val, key);
            if (!h) return std::unexpected(h.error());
            c.hosts = std::move(*h);
        } else if (k == "build") {
            if (!val.is_string() || val.as_string().empty())
                return std::unexpected(std::format("{} must name a carrier model, for example \"row\"", key));
            c.build = val.as_string();
        } else {
            warn(std::format(
                "{}: '{}' is not a key of a carrier (ignored); the keys are package, section, main, "
                "hosts, build", where, k));
        }
    }
    if (c.package.empty() || c.section.empty() || c.main.empty())
        return std::unexpected(std::format(
            "{} names `package`, `section` and `main` (the program's entry source)", where));
    return c;
}

std::expected<RowSpec, std::string> Reader::define(const toml::Table& t, std::string_view where) const {
    RowSpec r;
    r.origin = Origin{ tier, file.generic_string(), 0, std::string(where) };
    auto text = [&](std::string_view key, std::string& to) -> std::expected<void, std::string> {
        auto it = t.find(key);
        if (it == t.end()) return {};
        if (!it->second.is_string())
            return std::unexpected(std::format("{}.{} must be a string", where, key));
        to = it->second.as_string();
        return {};
    };
    for (auto const& [k, v] : t)
        if (!contains(kDefineKeys, k))
            warn(std::format("{}: '{}' is not a key of a row (ignored); the keys are {}", where, k,
                             list_of(kDefineKeys)));
    for (auto [key, to] : std::initializer_list<std::pair<std::string_view, std::string*>>{
             {"triple", &r.triple}, {"tier", &r.tier}, {"note", &r.note}, {"clang-triple", &r.clangTriple},
             {"gcc-triple", &r.gccTriple},
             {"object-format", &r.objectFormat}, {"family", &r.family}, {"data-model", &r.dataModel},
             {"exe-suffix", &r.exeSuffix}, {"shared-suffix", &r.sharedSuffix}, {"loader", &r.loader},
             {"execution", &r.execution}, {"exceptions", &r.exceptions}, {"march", &r.march}, {"mabi", &r.mabi},
             {"code-model", &r.codeModel}, {"multilib", &r.multilib}, {"link-emulation", &r.linkEmulation}})
        if (auto e = text(key, *to); !e) return std::unexpected(e.error());
    for (auto [key, to] : std::initializer_list<std::pair<std::string_view, std::vector<std::string>*>>{
             {"flags", &r.flags}, {"descriptor-keys", &r.descriptorKeys}, {"companions", &r.companions},
             {"link-without-main", &r.linkWithoutMain}, {"interfaces", &r.interfaces}})
        if (auto it = t.find(key); it != t.end()) {
            auto w = strings(it->second, std::format("{}.{}", where, key));
            if (!w) return std::unexpected(w.error());
            *to = std::move(*w);
        }
    r.interfacesStated = t.find("interfaces") != t.end();
    for (auto [key, to] : std::initializer_list<std::pair<std::string_view, bool*>>{
             {"standard", &r.standard}, {"exact", &r.exact}, {"exe-suffix-fixed", &r.exeSuffixFixed}})
        if (auto it = t.find(key); it != t.end()) {
            if (!it->second.is_bool()) return std::unexpected(std::format("{}.{} must be true or false", where, key));
            *to = it->second.as_bool();
        }
    if (auto it = t.find("dlopen-static-tls"); it != t.end()) {
        if (!it->second.is_int() || it->second.as_int() <= 0)
            return std::unexpected(std::format("{}.dlopen-static-tls is a positive number of bytes", where));
        r.dlopenStaticTls = it->second.as_int();
    }
    // `arch-os` or `arch-os-env`, each segment of letters, digits, `_` and `.`.
    std::size_t segments = 1;
    for (char c : r.triple) segments += c == '-';
    if (r.triple.empty() || segments < 2 || segments > 3 || r.triple.starts_with('-') || r.triple.ends_with('-')
        || r.triple.find("--") != std::string::npos)
        return std::unexpected(std::format("{}.triple must be `arch-os` or `arch-os-env`, for example "
                                           "\"x86_64-freebsd\"", where));
    if (r.tier != "verified" && r.tier != "preview" && r.tier != "planned")
        return std::unexpected(std::format("{}.tier is verified, preview or planned", where));
    // Unstated, the format is the row's system's, then ELF (SPEC-016 §2.3).
    if (!r.objectFormat.empty() && !is_object_format(r.objectFormat))
        return std::unexpected(std::format("{}.object-format is elf, mach-o, pe, wasm or coff", where));
    return r;
}

std::expected<ProviderSpec, std::string> Reader::provider(const toml::Table& t, std::string_view where) const {
    ProviderSpec p;
    p.origin = Origin{ tier, file.generic_string(), 0, std::string(where) };
    for (auto const& [k, v] : t) {
        const auto key = std::format("{}.{}", where, k);
        // A provider's base, as the platform's own (`[platform] sysroot`): a
        // package, or `{ path = "<dir>" }` relative to the platform's manifest.
        if (k == "sysroot" && v.is_table()) {
            std::string path;
            for (auto const& [sk, sv] : v.as_table()) {
                if (sk == "path" && sv.is_string()) path = sv.as_string();
                else warn(std::format("{}: '{}' is not a key of a provider's sysroot table (ignored); "
                                      "the key is path", key, sk));
            }
            if (path.empty()) return std::unexpected(std::format("{} is a table without `path`", key));
            p.sysroot = "path:" + absolute(path).generic_string();
        } else if (k == "runner") {
            auto r = runner(v, key);
            if (!r) return std::unexpected(r.error());
            p.runner = std::move(*r);
        } else if (k == "tier" || k == "system-headers") {
            if (!v.is_string()) return std::unexpected(std::format("{} must be a string", key));
            (k == "tier" ? p.tier : p.systemHeaders) = v.as_string();
        } else if (k == "name" || k == "toolchain" || k == "sysroot" || k == "linkage" || k == "execution"
            || k == "base") {
            if (!v.is_string())
                return std::unexpected(k == "sysroot"
                    ? std::format("{} must be a string or {{ path = \"<dir>\" }}", key)
                    : std::format("{} must be a string", key));
            (k == "name" ? p.name : k == "toolchain" ? p.toolchain : k == "sysroot" ? p.sysroot
             : k == "linkage" ? p.linkage : k == "base" ? p.base : p.execution) = v.as_string();
        } else if (k == "serves" || k == "hosts" || k == "pairs") {
            auto w = strings(v, key);
            if (!w) return std::unexpected(w.error());
            (k == "serves" ? p.serves : k == "hosts" ? p.hosts : p.pairs) = std::move(*w);
        } else if (k == "priority") {
            if (!v.is_int()) return std::unexpected(std::format("{} must be an integer", key));
            p.priority = static_cast<int>(v.as_int());
        } else if (k == "hosted") {
            if (!v.is_bool()) return std::unexpected(std::format("{} must be true or false", key));
            p.hosted = v.as_bool();
        } else if (k == "layers") {
            if (auto r = layers(v, key, p.layers); !r) return std::unexpected(r.error());
        } else if (k == "link") {
            if (!v.is_table()) return std::unexpected(std::format("{} must be a table", key));
            if (auto r = link(v.as_table(), key, p.link); !r) return std::unexpected(r.error());
        } else {
            warn(std::format("{}: '{}' is not a key of a provider (ignored); the keys are {}", where, k,
                             list_of(kProviderKeys)));
        }
    }
    if (p.serves.empty())
        return std::unexpected(std::format("{} serves nothing: write serves = [\"<triple>\", ...]", where));
    if (!p.linkage.empty() && p.linkage != "static" && p.linkage != "dynamic")
        return std::unexpected(std::format("{}.linkage is static or dynamic", where));
    if (p.base != "platform" && p.base != "none")
        return std::unexpected(std::format("{}.base is \"platform\" or \"none\"", where));
    if (!p.tier.empty() && p.tier != "verified" && p.tier != "preview" && p.tier != "planned")
        return std::unexpected(std::format("{}.tier is verified, preview or planned", where));
    return p;
}

std::expected<PayloadSpec, std::string> Reader::payload(const toml::Table& t, std::string_view where) const {
    PayloadSpec p;
    p.origin = Origin{ tier, file.generic_string(), 0, std::string(where) };
    for (auto const& [k, v] : t) {
        const auto key = std::format("{}.{}", where, k);
        if (!contains(kPayloadKeys, k)) {
            warn(std::format("{}: '{}' is not a key of a payload (ignored); the keys are {}", where, k,
                             list_of(kPayloadKeys)));
        } else if (k == "aliases" || k == "serves" || k == "hosts" || k == "frontends") {
            auto w = strings(v, key);
            if (!w) return std::unexpected(w.error());
            (k == "aliases" ? p.aliases : k == "serves" ? p.serves : k == "hosts" ? p.hosts : p.frontends)
                = std::move(*w);
        } else if (k == "family-version") {
            if (!v.is_bool()) return std::unexpected(std::format("{} must be true or false", key));
            p.familyVersion = v.as_bool();
        } else if (k == "tools") {
            // The table of a project's `[toolchain] tools`, under the payload root
            // (design 2026-12-21 D5).
            if (!v.is_table()) return std::unexpected(std::format("{} must be a table of role = program", key));
            for (auto const& [role, prog] : v.as_table()) {
                if (!prog.is_string() || prog.as_string().empty())
                    return std::unexpected(std::format("{}.{} must be a non-empty string", key, role));
                p.tools.push_back(role);
                p.tools.push_back(prog.as_string());
            }
        } else {
            if (!v.is_string() || v.as_string().empty())
                return std::unexpected(std::format("{} must be a non-empty string", key));
            (k == "name" ? p.name : k == "family" ? p.family : k == "frontend-dir" ? p.frontendDir
                                                                                 : p.buildsFor) = v.as_string();
        }
    }
    if (p.name.empty())
        return std::unexpected(std::format("{} names no package: write name = \"<package>\"", where));
    if (p.family != "gcc" && p.family != "llvm" && p.family != "msvc")
        return std::unexpected(std::format("{}.family is gcc, llvm or msvc", where));
    if (p.serves.empty())
        return std::unexpected(std::format("{} serves nothing: write serves = [\"<triple>\", ...]", where));
    if (p.frontends.empty())
        return std::unexpected(std::format("{} names no frontend: write frontends = [\"<program>\", ...]", where));
    return p;
}

std::expected<Statement, std::string> Reader::statement(const toml::Table& t) const {
    Statement s;
    for (auto const& [k, v] : t) {
        auto key = std::format("[platform].{}", k);
        if (k == "targets") {
            auto w = strings(v, key);
            if (!w) return std::unexpected(w.error());
            if (w->empty()) return std::unexpected(std::format("{} names no target", key));
            s.targets = Words{ std::move(*w), at(v, key), true };
        } else if (k == "toolchain") {
            if (!v.is_string() || v.as_string().empty())
                return std::unexpected(std::format(
                    "{} must be a toolchain, for example \"llvm@23.1.3\"", key));
            s.toolchain = Text{ v.as_string(), at(v, key), true };
        } else if (k == "sysroot") {
            if (v.is_string()) {
                s.sysroot = Text{ v.as_string(), at(v, key), true };
            } else if (v.is_table()) {
                std::string path;
                for (auto const& [sk, sv] : v.as_table()) {
                    if (sk == "path" && sv.is_string()) path = sv.as_string();
                    else if (sk == "provides") {
                        auto p = strings(sv, key + ".provides");
                        if (!p) return std::unexpected(p.error());
                        s.sysrootProvides = std::move(*p);
                    } else warn(std::format(
                        "{}: '{}' is not a key of a sysroot table (ignored); the keys are path, provides",
                        key, sk));
                }
                if (path.empty())
                    return std::unexpected(std::format("{} is a table without `path`", key));
                s.sysroot = Text{ "path:" + absolute(path).generic_string(), at(v, key), true };
            } else {
                return std::unexpected(std::format("{} must be a string or {{ path = \"<dir>\" }}", key));
            }
        } else if (k == "runner") {
            auto r = runner(v, key);
            if (!r) return std::unexpected(r.error());
            s.runner = std::move(*r);
        } else if (k == "runners") {
            if (!v.is_table())
                return std::unexpected(std::format("{} must be a table of <name> = [argv] or <name> = {{ cmd = [argv] }}", key));
            for (auto const& [rk, rv] : v.as_table()) {
                auto r = runner(rv, std::format("{}.{}", key, rk));
                if (!r) return std::unexpected(r.error());
                s.runners[rk] = std::move(*r);
            }
        } else if (k == "carrier") {
            auto c = carriers(v, key);
            if (!c) return std::unexpected(c.error());
            s.carriers = std::move(*c);
        } else if (k == "descriptor_keys") {
            auto w = strings(v, key);
            if (!w) return std::unexpected(w.error());
            if (w->empty()) return std::unexpected(std::format("{} names no key", key));
            // The keys are the blocks a descriptor may have: the built-in ones, and
            // any a platform's rows name (SPEC-016 §7); a key is a word.
            for (auto const& d : *w)
                if (d.empty() || std::ranges::any_of(d, [](char c) {
                        return !std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '-'; }))
                    return std::unexpected(std::format(
                        "{}: '{}' is not a descriptor block name; the built-in ones are {}", key, d,
                        list_of(kDescriptorKeys)));
            s.descriptorKeys = Words{ std::move(*w), at(v, key), true };
        } else if (k == "plugin") {
            // The platform's program is its package's build program, which a
            // package names `build.mcpp` (SPEC-007); no other file is run.
            if (!v.is_string() || v.as_string() != "build.mcpp")
                return std::unexpected(std::format(
                    "{} must be \"build.mcpp\": the platform's program is its package's build program", key));
            s.plugin = Text{ absolute(v.as_string()).generic_string(), at(v, key), true };
        } else if (k == "plugin_phases") {
            auto w = strings(v, key);
            if (!w) return std::unexpected(w.error());
            if (w->empty()) return std::unexpected(std::format("{} names no phase", key));
            for (auto const& phase : *w)
                if (!contains(kPluginPhases, phase))
                    return std::unexpected(std::format(
                        "{}: '{}' is not a phase of a platform's program; the phases are {}",
                        key, phase, list_of(kPluginPhases)));
            s.pluginPhases = Words{ std::move(*w), at(v, key), true };
        } else if (k == "interface") {
            auto w = strings(v, key);
            if (!w) return std::unexpected(w.error());
            if (w->empty() || w->front().empty() || std::ranges::find(*w, "{request}") == w->end())
                return std::unexpected(std::format(
                    "{} is a program and its words, one of them \"{{request}}\"", key));
            s.interfaceProgram = Words{ std::move(*w), at(v, key), true };
        } else if (k == "universal") {
            if (!v.is_bool())
                return std::unexpected(std::format("{} must be true or false", key));
            s.universal = Flag{ v.as_bool(), at(v, key), true };
        } else if (k == "layers") {
            if (auto r = layers(v, "[platform.layers]", s.layers); !r) return std::unexpected(r.error());
        } else if (k == "tools") {
            if (auto r = tools(v, "[platform.tools]", s.tools); !r) return std::unexpected(r.error());
        } else if (k == "build") {
            if (!v.is_table()) return std::unexpected(std::format("{} must be a table", key));
            s.buildOrigin = at(v, "[platform.build]");
            if (auto r = flags(v.as_table(), "[platform.build]", s.build, &s.buildCfg); !r)
                return std::unexpected(r.error());
        } else if (k == "link") {
            if (!v.is_table()) return std::unexpected(std::format("{} must be a table", key));
            if (auto r = link(v.as_table(), "[platform.link]", s.link); !r)
                return std::unexpected(r.error());
        } else if (k == "versions") {
            if (!v.is_table())
                return std::unexpected(std::format("{} must be a table of <package> = \"<version>\"", key));
            for (auto const& [vk, vv] : v.as_table()) {
                if (!vv.is_string() || vv.as_string().empty())
                    return std::unexpected(std::format("[platform.versions].{} must be a version", vk));
                s.versions[vk] = vv.as_string();
            }
            s.versionsOrigin = at(v, "[platform.versions]");
        } else if (k == "priority") {
            if (!v.is_int())
                return std::unexpected(std::format("{} must be an integer", key));
            s.priority = static_cast<int>(v.as_int());
            s.prioritySet = true;
        } else if (k == "system") {
            if (!v.is_array())
                return std::unexpected(std::format("{} is an array of tables: write [[platform.system]]", key));
            std::size_t i = 0;
            for (auto const& e : v.as_array()) {
                const auto where = std::format("[[platform.system]] #{}", ++i);
                if (!e.is_table()) return std::unexpected(std::format("{} must be a table", where));
                SystemSpec sys;
                sys.origin = Origin{ tier, file.generic_string(), 0, where };
                for (auto const& [sk, sv] : e.as_table()) {
                    if (!contains(kSystemKeys, sk)) {
                        warn(std::format("{}: '{}' is not a key of a system (ignored); the keys are {}",
                                         where, sk, list_of(kSystemKeys)));
                        continue;
                    }
                    if (sk == "command-scripts") {
                        auto w = strings(sv, std::format("{}.command-scripts", where));
                        if (!w) return std::unexpected(w.error());
                        sys.commandScripts = std::move(*w);
                        continue;
                    }
                    if (sk == "resources") {
                        if (!sv.is_bool())
                            return std::unexpected(std::format("{}.resources must be a boolean", where));
                        sys.resources = sv.as_bool();
                        continue;
                    }
                    if (sk == "interfaces") {
                        auto w = strings(sv, std::format("{}.interfaces", where));
                        if (!w) return std::unexpected(w.error());
                        sys.interfaces = std::move(*w);
                        sys.interfacesStated = true;
                        continue;
                    }
                    if (sk == "kernel-abi") {
                        auto r = system_kernel_abi(sv, std::format("{}.kernel-abi", where));
                        if (!r) return std::unexpected(r.error());
                        sys.kernelAbi = std::move(*r);
                        continue;
                    }
                    if (!sv.is_string())
                        return std::unexpected(std::format("{}.{} must be a string", where, sk));
                    (sk == "name" ? sys.name : sk == "uname" ? sys.uname
                     : sk == "object-format" ? sys.objectFormat
                     : sk == "exe-suffix" ? sys.exeSuffix : sys.sharedSuffix) = sv.as_string();
                }
                if (!sys.objectFormat.empty() && !is_object_format(sys.objectFormat))
                    return std::unexpected(
                        std::format("{}.object-format is elf, mach-o, pe, wasm or coff", where));
                if (sys.name.empty())
                    return std::unexpected(std::format("{} names no system: write name = \"<os>\"", where));
                s.systems.push_back(std::move(sys));
            }
        } else if (k == "define" || k == "provider" || k == "payload") {
            if (!v.is_array())
                return std::unexpected(std::format(
                    "{} is an array of tables: write [[platform.{}]]", key, k));
            std::size_t i = 0;
            for (auto const& e : v.as_array()) {
                const auto where = std::format("[[platform.{}]] #{}", k, ++i);
                if (!e.is_table()) return std::unexpected(std::format("{} must be a table", where));
                if (k == "define") {
                    auto r = define(e.as_table(), where);
                    if (!r) return std::unexpected(r.error());
                    s.defines.push_back(std::move(*r));
                } else if (k == "payload") {
                    auto r = payload(e.as_table(), where);
                    if (!r) return std::unexpected(r.error());
                    s.payloads.push_back(std::move(*r));
                } else {
                    auto r = provider(e.as_table(), where);
                    if (!r) return std::unexpected(r.error());
                    s.providers.push_back(std::move(*r));
                }
            }
        } else if (k == "hosted") {
            if (!v.is_table()) return std::unexpected(std::format("{} must be a table", key));
            s.hosted.set = true;
            for (auto const& [hk, hv] : v.as_table()) {
                auto hkey = std::format("[platform.hosted].{}", hk);
                if (hk == "targets") {
                    auto w = strings(hv, hkey);
                    if (!w) return std::unexpected(w.error());
                    s.hosted.targets = Words{ std::move(*w), at(hv, hkey), true };
                } else if (hk == "toolchain") {
                    if (!hv.is_string() || hv.as_string().empty())
                        return std::unexpected(std::format("{} must be a toolchain", hkey));
                    s.hosted.toolchain = Text{ hv.as_string(), at(hv, hkey), true };
                } else if (hk == "layers") {
                    if (auto r = layers(hv, "[platform.hosted.layers]", s.hosted.layers); !r)
                        return std::unexpected(r.error());
                } else {
                    warn(std::format(
                        "[platform.hosted] has unsupported key '{}' (ignored); a host triple takes "
                        "the platform's {} only", hk, list_of(kHostedKeys)));
                }
            }
        } else {
            warn(std::format("[platform] has unsupported key '{}' (ignored). The keys are: {}.",
                             k, list_of(kPlatformKeys)));
        }
    }
    if (s.pluginPhases.set && !s.plugin.set)
        return std::unexpected(
            "[platform].plugin_phases names when the platform's program runs, and [platform] "
            "states no `plugin`");
    return s;
}

std::expected<Override, std::string>
Reader::override_(const toml::Table& t, std::string_view selector) const {
    Override o;
    o.selector = std::string(selector);
    const std::string where = selector.empty()
        ? std::string("[host]") : std::format("[target.{}]", selector);
    for (auto const& [k, v] : t) {
        auto key = std::format("{}.{}", where, k);
        if (k == "platform") {
            if (v.is_string() && v.as_string() == "none") {
                o.platformNone = true;
            } else if (v.is_string() && v.as_string().starts_with("builtin:")) {
                // A built-in provider by name (SPEC-016 §4): no platform package.
                o.platformNone = true;
                o.platformBuiltin = v.as_string().substr(8);
                if (o.platformBuiltin.empty())
                    return std::unexpected(std::format("{}: `builtin:` names no provider", key));
            } else {
                auto r = ref(v, key, false, false);
                if (!r) return std::unexpected(r.error());
                o.platform = std::move(*r);
            }
            o.platformOrigin = at(v, key);
            o.platformSet = true;
        } else if (k == "priority" && !selector.empty()) {
            if (!v.is_table())
                return std::unexpected(std::format(
                    "{} must be a table of <provider> = <integer>, for example mingw = 200", key));
            for (auto const& [pk, pv] : v.as_table()) {
                if (!pv.is_int())
                    return std::unexpected(std::format("{}.{} must be an integer", key, pk));
                o.priority[pk] = static_cast<int>(pv.as_int());
            }
            o.priorityOrigin = at(v, key);
        } else if (selector.empty()) {
            // `[host]` selects the host graph's platform and nothing else.
            warn(std::format(
                "[host] has unsupported key '{}' (ignored); it holds `platform`, the host graph's platform",
                k));
        } else if (k == "layers") {
            if (auto r = layers(v, key, o.fields.layers); !r) return std::unexpected(r.error());
        } else if (k == "tools") {
            if (auto r = tools(v, key, o.fields.tools); !r) return std::unexpected(r.error());
        } else if (k == "carrier") {
            auto c = carriers(v, key);
            if (!c) return std::unexpected(c.error());
            o.fields.carriers = std::move(*c);
        } else if (k == "link") {
            if (!v.is_table()) return std::unexpected(std::format("{} must be a table", key));
            if (auto r = link(v.as_table(), key, o.fields.link); !r) return std::unexpected(r.error());

        } else if (k == "runner") {
            auto r = runner(v, key, true);
            if (!r) return std::unexpected(r.error());
            o.fields.runner = std::move(*r);
        } else if (k == "runners") {
            if (!v.is_table()) continue;   // the table's own reader refuses the shape
            for (auto const& [rk, rv] : v.as_table()) {
                auto r = runner(rv, std::format("{}.{}", key, rk), true);
                if (!r) return std::unexpected(r.error());
                o.fields.runners[rk] = std::move(*r);
            }
        }
        // Every other key belongs to the table's other readers.
    }
    // `platform` decides what `cfg(platform = ...)` means, so it cannot be
    // stated under a selector that asks about it (§5.1).
    if (o.platformSet && selector.find("platform") != std::string_view::npos
        && selector.starts_with("cfg("))
        return std::unexpected(std::format(
            "{}.platform: a platform cannot be selected under a selector that asks which "
            "platform is selected; write it under a triple or a cfg() of os/arch/env", where));
    return o;
}

} // namespace mcpp::manifest::platform
