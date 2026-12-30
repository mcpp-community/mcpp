// mcpp.cps -- one CPS description, as the specification states it (v0.15.0): the model, a file
// read with the supplemental files beside it, the text written for one, versions, where `@prefix@`
// is, and the words CPS uses for what mcpp calls a target (design 2026-11-27 §3.12).
//
// THE MODEL IS CPS'S, NOT MCPP'S. Nothing here is a package of mcpp's graph: the two users are
// `mcpp pack`, which fills a `Package` from the facts it already computed, and the expansion of a
// build program's `mcpp::cps_package`, which reads one into directives. A field this file does
// not model is not lost on the reading side (it has no effect mcpp could give it) and is never
// written.

export module mcpp.cps;

import std;

export namespace mcpp::cps {

// The version of the specification this file reads and writes.
inline constexpr std::string_view kSpecVersion = "0.15.0";

// A value stated for every language (`"*"`) or for one (`"c"`, `"cpp"`, ...): the list form of
// `includes` and `compile_flags` reads as `"*"`.
using ByLanguage = std::map<std::string, std::vector<std::string>>;
// `definitions`: language, then name, then value; no value is `-D<name>`.
using Definitions = std::map<std::string, std::map<std::string, std::optional<std::string>>>;

// What a component and each of its configurations state. A list a configuration states is
// appended to the component's; a location replaces it (`merged`).
struct Attributes {
    ByLanguage                 includes;
    Definitions                definitions;
    ByLanguage                 compileFlags;
    std::vector<std::string>   compileFeatures;  // `c++23`: the least standard a consumer is compiled at
    std::string                location;
    std::string                linkLocation;
    std::vector<std::string>   requires_;
    std::vector<std::string>   linkRequires;
    std::vector<std::string>   compileRequires;
    std::vector<std::string>   linkLibraries;
    std::vector<std::string>   linkFlags;
    std::vector<std::string>   linkLanguages;
    std::string                moduleMetadata;   // cpp_module_metadata (mcpp.cps.module_metadata)
};

struct Component {
    std::string                        type;   // archive, dylib, module, jar, interface, symbolic, executable
    Attributes                         attributes;
    std::map<std::string, Attributes>  configurations;
};

// A package-level requirement: the version it asks for (empty: any) and the components it needs.
struct Requirement {
    std::string              version;
    std::vector<std::string> components;
};

// The platform a package runs on; an empty field is not stated and constrains nothing.
struct Platform {
    std::string isa;
    std::string kernel;
    std::string cRuntimeVendor;
    std::string cRuntimeVersion;
    std::string cppRuntimeVendor;
    std::string cppRuntimeVersion;
    bool empty() const {
        return isa.empty() && kernel.empty() && cRuntimeVendor.empty() && cRuntimeVersion.empty()
            && cppRuntimeVendor.empty() && cppRuntimeVersion.empty();
    }
};

struct Package {
    std::string                         cpsVersion = std::string(kSpecVersion);
    std::string                         name;
    std::string                         version;
    std::string                         compatVersion;
    std::string                         cpsPath;
    std::string                         prefix;
    Platform                            platform;
    std::vector<std::string>            configurations;      // the package's own preference
    std::vector<std::string>            defaultComponents;
    std::map<std::string, Requirement>  requires_;
    std::map<std::string, Component>    components;
    // `x_`-prefixed attributes, kept as written: `x_mcpp_abi` on the writing side.
    std::map<std::string, std::string>  extensions;
    // Where it was read from (empty for one being written), and every file that went into it:
    // the main file first, then its supplements.
    std::filesystem::path               file;
    std::vector<std::filesystem::path>  files;
    // The configurations its components state, from the configuration files and the
    // `configurations` of each component.
    std::vector<std::string>            available;
};

// One file's text. The configuration a configuration-specific file names is in `configuration`.
struct Parsed {
    Package     package;
    std::string configuration;
};
std::expected<Parsed, std::string> parse(std::string_view text);

// A package's main file, with the supplemental files beside it merged in: `<stem>-*.cps` adds
// components, `<stem>@<configuration>.cps` (and `<appendix>@<configuration>.cps`) adds the
// attributes of a configuration.
std::expected<Package, std::string> read(const std::filesystem::path& file);

// The text of a package: what `mcpp pack` writes.
std::string write(const Package& p);

// The prefix `@prefix@` stands for: an existing absolute `prefix`, else the directory of the file
// less the tail `cps_path` states.
std::expected<std::filesystem::path, std::string> prefix_of(const Package& p);
// A path attribute: `@prefix@/...` under the prefix, an absolute path as written, any other
// relative to the file's directory.
std::filesystem::path resolve(std::string_view path, const std::filesystem::path& prefix,
                              const std::filesystem::path& fileDir);

// A component's attributes under a configuration: the component's, with the configuration's
// lists appended and its locations replacing; an empty or absent configuration is the component's.
Attributes merged(const Component& c, std::string_view configuration);

// ── versions (`version_schema = "simple"`) ─────────────────────────────────
// The numeric tuples compared, the shorter padded with zeros; nullopt when either is not simple.
std::optional<int> compare_versions(std::string_view a, std::string_view b);
// A request a package satisfies: `compat_version` (else `version`) <= request <= `version`.
bool satisfies(const Package& p, std::string_view requested);
// The oldest version a semantic version is compatible with: `<major>.0.0`, or `0.<minor>.0`
// below 1, or itself below 0.1.
std::string compat_version_of(std::string_view version);

// ── mcpp's words and CPS's ─────────────────────────────────────────────────
// What mcpp knows of a target, in its own words: the triple's architecture, system and
// environment, the system's `uname -s` word (empty where it has none), and the C++ standard
// library (`libstdc++`, `libc++`, `msvc-stl`).
struct TargetWords {
    std::string arch;
    std::string os;
    std::string env;
    std::string uname;
    std::string cxxStdlib;
};
// The platform of a build for the target, in CPS's words; what is not known stays empty.
Platform platform_of(const TargetWords& t);
// The fields a stated platform names that the build's differs in, as "isa aarch64, this build
// x86_64"; empty when it matches. Words are compared without case, through the aliases `uname -m`
// spells one architecture with.
std::vector<std::string> mismatches(const Platform& stated, const Platform& build);
// The configurations a profile prefers, most preferred first: `dev` is `Debug`; `release` is
// `Release`, `RelWithDebInfo`, `MinSizeRel`; another profile prefers none.
std::vector<std::string> preferred_configurations(std::string_view profile);
// The configuration a library built under a profile is: `Debug` for `dev`, else `Release`.
std::string_view configuration_of(std::string_view profile);
// The compile feature of a C++ standard (`c++23` for 23), and the standard one states: nullopt for a
// feature that is none.
std::string cxx_feature(int level);
std::optional<int> cxx_level(std::string_view feature);

} // namespace mcpp::cps

module :private;

import nlohmann.json;
import mcpp.libs.path_identity;

namespace mcpp::cps {

namespace {

using json = nlohmann::json;

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::expected<std::vector<std::string>, std::string> strings(const json& j, std::string_view what) {
    if (!j.is_array()) return std::unexpected(std::format("`{}` is not a list", what));
    std::vector<std::string> out;
    for (auto const& e : j) {
        if (!e.is_string()) return std::unexpected(std::format("`{}` holds a value that is not a string", what));
        out.push_back(e.get<std::string>());
    }
    return out;
}

std::expected<ByLanguage, std::string> by_language(const json& j, std::string_view what) {
    ByLanguage out;
    if (j.is_array()) {
        auto list = strings(j, what);
        if (!list) return std::unexpected(list.error());
        out["*"] = std::move(*list);
        return out;
    }
    if (!j.is_object()) return std::unexpected(std::format("`{}` is neither a list nor a map", what));
    for (auto it = j.begin(); it != j.end(); ++it) {
        auto list = strings(it.value(), std::format("{}.{}", what, it.key()));
        if (!list) return std::unexpected(list.error());
        out[it.key()] = std::move(*list);
    }
    return out;
}

std::expected<Attributes, std::string> attributes(const json& j, std::string_view where) {
    Attributes a;
    if (!j.is_object()) return std::unexpected(std::format("`{}` is not a map", where));
    auto list = [&](const char* key, std::vector<std::string>& into) -> std::expected<void, std::string> {
        if (auto it = j.find(key); it != j.end()) {
            auto v = strings(*it, std::format("{}.{}", where, key));
            if (!v) return std::unexpected(v.error());
            into = std::move(*v);
        }
        return {};
    };
    auto text = [&](const char* key, std::string& into) -> std::expected<void, std::string> {
        if (auto it = j.find(key); it != j.end()) {
            if (!it->is_string())
                return std::unexpected(std::format("`{}.{}` is not a string", where, key));
            into = it->get<std::string>();
        }
        return {};
    };
    for (auto r : {list("requires", a.requires_), list("link_requires", a.linkRequires),
                   list("compile_requires", a.compileRequires), list("link_libraries", a.linkLibraries),
                   list("link_flags", a.linkFlags), list("link_languages", a.linkLanguages),
                   list("compile_features", a.compileFeatures),
                   text("location", a.location), text("link_location", a.linkLocation),
                   text("cpp_module_metadata", a.moduleMetadata)})
        if (!r) return std::unexpected(r.error());
    if (auto it = j.find("includes"); it != j.end()) {
        auto v = by_language(*it, std::format("{}.includes", where));
        if (!v) return std::unexpected(v.error());
        a.includes = std::move(*v);
    }
    if (auto it = j.find("compile_flags"); it != j.end()) {
        auto v = by_language(*it, std::format("{}.compile_flags", where));
        if (!v) return std::unexpected(v.error());
        a.compileFlags = std::move(*v);
    }
    if (auto it = j.find("definitions"); it != j.end()) {
        if (!it->is_object()) return std::unexpected(std::format("`{}.definitions` is not a map", where));
        for (auto lang = it->begin(); lang != it->end(); ++lang) {
            if (!lang.value().is_object())
                return std::unexpected(std::format("`{}.definitions.{}` is not a map", where, lang.key()));
            auto& into = a.definitions[lang.key()];
            for (auto d = lang.value().begin(); d != lang.value().end(); ++d) {
                if (d.value().is_null()) into[d.key()] = std::nullopt;
                else if (d.value().is_string()) into[d.key()] = d.value().get<std::string>();
                else return std::unexpected(std::format("`{}.definitions.{}.{}` is neither a string nor null",
                                                        where, lang.key(), d.key()));
            }
        }
    }
    return a;
}

void append(std::vector<std::string>& to, const std::vector<std::string>& from) {
    to.insert(to.end(), from.begin(), from.end());
}

void append(ByLanguage& to, const ByLanguage& from) {
    for (auto const& [lang, list] : from) append(to[lang], list);
}

// The numeric parts of a simple version: `1.2.3-rc1` is {1, 2, 3}.
std::optional<std::vector<long long>> numbers(std::string_view v) {
    std::vector<long long> out;
    std::size_t i = 0;
    while (true) {
        std::size_t j = i;
        while (j < v.size() && std::isdigit(static_cast<unsigned char>(v[j]))) ++j;
        if (j == i) return std::nullopt;
        long long n = 0;
        if (std::from_chars(v.data() + i, v.data() + j, n).ec != std::errc{}) return std::nullopt;
        out.push_back(n);
        if (j == v.size() || v[j] == '-' || v[j] == '+') return out;
        if (v[j] != '.') return std::nullopt;
        i = j + 1;
    }
}

void add_available(Package& p, const std::string& configuration) {
    if (configuration.empty()) return;
    if (std::ranges::find(p.available, configuration) == p.available.end())
        p.available.push_back(configuration);
}

void add_available(Package& p, const Component& c) {
    for (auto const& [cfg, _] : c.configurations) add_available(p, cfg);
}

// A configuration's attributes over what is already there: lists appended, a definition and a
// location replaced.
void merge_into(Attributes& a, const Attributes& x) {
    append(a.includes, x.includes);
    append(a.compileFlags, x.compileFlags);
    append(a.compileFeatures, x.compileFeatures);
    for (auto const& [lang, defs] : x.definitions)
        for (auto const& [k, v] : defs) a.definitions[lang][k] = v;
    if (!x.location.empty()) a.location = x.location;
    if (!x.linkLocation.empty()) a.linkLocation = x.linkLocation;
    if (!x.moduleMetadata.empty()) a.moduleMetadata = x.moduleMetadata;
    append(a.requires_, x.requires_);
    append(a.linkRequires, x.linkRequires);
    append(a.compileRequires, x.compileRequires);
    append(a.linkLibraries, x.linkLibraries);
    append(a.linkFlags, x.linkFlags);
    append(a.linkLanguages, x.linkLanguages);
}

// Spellings of one architecture in `uname -m` and in triples.
constexpr std::array<std::array<std::string_view, 3>, 4> kIsaAliases{{
    {"x86_64", "amd64", "x64"},
    {"aarch64", "arm64", ""},
    {"i686", "i386", "x86"},
    {"armv7", "armv7l", "arm"},
}};

std::string_view isa_family(std::string_view isa) {
    const auto l = lower(isa);
    for (auto const& group : kIsaAliases)
        for (auto const& w : group)
            if (!w.empty() && w == l) return group.front();
    return {};
}

bool same_word(std::string_view a, std::string_view b) { return lower(a) == lower(b); }

// The C library vendors that are one vendor under two words: MinGW's runtime is GNU's
// environment to a triple and `mingw` to CPS.
int vendor_family(std::string_view vendor) {
    const auto l = lower(vendor);
    return l == "gnu" || l == "mingw" ? 1 : 0;
}

} // namespace

std::expected<Parsed, std::string> parse(std::string_view text) {
    auto j = json::parse(text, nullptr, false);
    if (j.is_discarded()) return std::unexpected(std::string("it is not JSON"));
    if (!j.is_object()) return std::unexpected(std::string("it is not a JSON object"));
    Parsed out;
    auto& p = out.package;
    auto text_of = [&](const char* key, std::string& into) -> std::expected<void, std::string> {
        if (auto it = j.find(key); it != j.end()) {
            if (!it->is_string()) return std::unexpected(std::format("`{}` is not a string", key));
            into = it->get<std::string>();
        }
        return {};
    };
    p.cpsVersion.clear();
    for (auto r : {text_of("cps_version", p.cpsVersion), text_of("name", p.name), text_of("version", p.version),
                   text_of("compat_version", p.compatVersion), text_of("cps_path", p.cpsPath),
                   text_of("prefix", p.prefix), text_of("configuration", out.configuration)})
        if (!r) return std::unexpected(r.error());
    if (p.name.empty()) return std::unexpected(std::string("it states no `name`"));
    if (auto it = j.find("version_schema"); it != j.end() && it->is_string()
        && it->get<std::string>() != "simple" && it->get<std::string>() != "semver")
        p.extensions["version_schema"] = it->get<std::string>();
    if (auto it = j.find("platform"); it != j.end()) {
        if (!it->is_object()) return std::unexpected(std::string("`platform` is not a map"));
        auto word = [&](const char* key) { return it->contains(key) && (*it)[key].is_string()
                                                      ? (*it)[key].get<std::string>() : std::string{}; };
        p.platform = Platform{word("isa"), word("kernel"), word("c_runtime_vendor"), word("c_runtime_version"),
                              word("cpp_runtime_vendor"), word("cpp_runtime_version")};
    }
    if (auto it = j.find("configurations"); it != j.end()) {
        auto v = strings(*it, "configurations");
        if (!v) return std::unexpected(v.error());
        p.configurations = std::move(*v);
    }
    if (auto it = j.find("default_components"); it != j.end()) {
        auto v = strings(*it, "default_components");
        if (!v) return std::unexpected(v.error());
        p.defaultComponents = std::move(*v);
    }
    if (auto it = j.find("requires"); it != j.end()) {
        if (!it->is_object()) return std::unexpected(std::string("`requires` is not a map"));
        for (auto r = it->begin(); r != it->end(); ++r) {
            Requirement req;
            if (r.value().is_object()) {
                if (auto v = r.value().find("version"); v != r.value().end() && v->is_string())
                    req.version = v->get<std::string>();
                if (auto c = r.value().find("components"); c != r.value().end()) {
                    auto v = strings(*c, std::format("requires.{}.components", r.key()));
                    if (!v) return std::unexpected(v.error());
                    req.components = std::move(*v);
                }
            } else if (!r.value().is_null()) {
                return std::unexpected(std::format("`requires.{}` is neither a map nor null", r.key()));
            }
            p.requires_[r.key()] = std::move(req);
        }
    }
    if (auto it = j.find("components"); it != j.end()) {
        if (!it->is_object()) return std::unexpected(std::string("`components` is not a map"));
        for (auto c = it->begin(); c != it->end(); ++c) {
            const auto where = std::format("components.{}", c.key());
            auto attrs = attributes(c.value(), where);
            if (!attrs) return std::unexpected(attrs.error());
            Component comp;
            comp.type = c.value().value("type", std::string{});
            comp.attributes = std::move(*attrs);
            if (auto cf = c.value().find("configurations"); cf != c.value().end()) {
                if (!cf->is_object()) return std::unexpected(std::format("`{}.configurations` is not a map", where));
                for (auto k = cf->begin(); k != cf->end(); ++k) {
                    auto ca = attributes(k.value(), std::format("{}.configurations.{}", where, k.key()));
                    if (!ca) return std::unexpected(ca.error());
                    comp.configurations[k.key()] = std::move(*ca);
                }
            }
            p.components[c.key()] = std::move(comp);
        }
    } else if (out.configuration.empty()) {
        return std::unexpected(std::string("it states no `components`"));
    }
    for (auto it = j.begin(); it != j.end(); ++it)
        if (it.key().starts_with("x_") && it.value().is_string())
            p.extensions[it.key()] = it.value().get<std::string>();
    return out;
}

std::expected<Package, std::string> read(const std::filesystem::path& file) {
    namespace fs = std::filesystem;
    auto load = [](const fs::path& f) -> std::expected<Parsed, std::string> {
        std::ifstream in(f, std::ios::binary);
        if (!in) return std::unexpected(std::format("{} cannot be read", f.generic_string()));
        const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        auto r = parse(text);
        if (!r) return std::unexpected(std::format("{}: {}", f.generic_string(), r.error()));
        return r;
    };
    auto main = load(file);
    if (!main) return std::unexpected(main.error());
    if (!main->configuration.empty())
        return std::unexpected(std::format("{} describes the configuration {} of a package, not a package",
                                           file.generic_string(), main->configuration));
    Package p = std::move(main->package);
    p.file = file;
    p.files.push_back(file);
    for (auto const& [_, c] : p.components) add_available(p, c);

    // The supplements, in name order so a merge is the same on every file system.
    const auto stem = file.stem().string();
    std::vector<fs::path> appendices, configurationFiles;
    std::error_code ec;
    for (auto const& e : fs::directory_iterator(file.parent_path(), ec)) {
        const auto name = e.path().filename().string();
        if (!name.ends_with(".cps") || e.path() == file || !name.starts_with(stem)) continue;
        const char next = name.size() > stem.size() ? name[stem.size()] : '\0';
        if (next != '@' && next != '-' && next != ':') continue;
        if (e.path().stem().string().find('@', stem.size()) != std::string::npos) configurationFiles.push_back(e.path());
        else appendices.push_back(e.path());
    }
    std::ranges::sort(appendices);
    std::ranges::sort(configurationFiles);
    for (auto const& a : appendices) {
        auto r = load(a);
        if (!r) return std::unexpected(r.error());
        if (r->package.name != p.name)
            return std::unexpected(std::format("{} names the package {}, and {} names {}", a.generic_string(),
                                               r->package.name, file.generic_string(), p.name));
        p.files.push_back(a);
        for (auto& [name, c] : r->package.components) {
            add_available(p, c);
            p.components.try_emplace(name, std::move(c));
        }
        for (auto& [name, req] : r->package.requires_) p.requires_.try_emplace(name, std::move(req));
    }
    for (auto const& f : configurationFiles) {
        auto r = load(f);
        if (!r) return std::unexpected(r.error());
        if (r->configuration.empty())
            return std::unexpected(std::format("{} names no `configuration`", f.generic_string()));
        p.files.push_back(f);
        add_available(p, r->configuration);
        for (auto const& [name, c] : r->package.components)
            merge_into(p.components[name].configurations[r->configuration], c.attributes);
    }
    return p;
}

std::string write(const Package& p) {
    using ojson = nlohmann::ordered_json;
    auto by_language_json = [](const ByLanguage& v) {
        if (v.size() == 1 && v.contains("*")) return ojson(v.at("*"));
        ojson o = ojson::object();
        for (auto const& [lang, list] : v) o[lang] = list;
        return o;
    };
    auto attributes_json = [&](ojson& o, const Attributes& a) {
        if (!a.location.empty()) o["location"] = a.location;
        if (!a.linkLocation.empty()) o["link_location"] = a.linkLocation;
        if (!a.includes.empty()) o["includes"] = by_language_json(a.includes);
        if (!a.definitions.empty()) {
            ojson d = ojson::object();
            for (auto const& [lang, defs] : a.definitions)
                for (auto const& [k, v] : defs) d[lang][k] = v ? ojson(*v) : ojson(nullptr);
            o["definitions"] = std::move(d);
        }
        if (!a.compileFeatures.empty()) o["compile_features"] = a.compileFeatures;
        if (!a.compileFlags.empty()) o["compile_flags"] = by_language_json(a.compileFlags);
        if (!a.requires_.empty()) o["requires"] = a.requires_;
        if (!a.linkRequires.empty()) o["link_requires"] = a.linkRequires;
        if (!a.compileRequires.empty()) o["compile_requires"] = a.compileRequires;
        if (!a.linkLibraries.empty()) o["link_libraries"] = a.linkLibraries;
        if (!a.linkFlags.empty()) o["link_flags"] = a.linkFlags;
        if (!a.linkLanguages.empty()) o["link_languages"] = a.linkLanguages;
        if (!a.moduleMetadata.empty()) o["cpp_module_metadata"] = a.moduleMetadata;
    };
    ojson j;
    j["cps_version"] = p.cpsVersion.empty() ? std::string(kSpecVersion) : p.cpsVersion;
    j["name"] = p.name;
    if (!p.version.empty()) {
        j["version"] = p.version;
        j["version_schema"] = "simple";
    }
    if (!p.compatVersion.empty()) j["compat_version"] = p.compatVersion;
    if (!p.cpsPath.empty()) j["cps_path"] = p.cpsPath;
    if (!p.prefix.empty()) j["prefix"] = p.prefix;
    if (!p.platform.empty()) {
        ojson pl = ojson::object();
        auto put = [&](const char* key, const std::string& v) { if (!v.empty()) pl[key] = v; };
        put("isa", p.platform.isa);
        put("kernel", p.platform.kernel);
        put("c_runtime_vendor", p.platform.cRuntimeVendor);
        put("c_runtime_version", p.platform.cRuntimeVersion);
        put("cpp_runtime_vendor", p.platform.cppRuntimeVendor);
        put("cpp_runtime_version", p.platform.cppRuntimeVersion);
        j["platform"] = std::move(pl);
    }
    for (auto const& [k, v] : p.extensions)
        if (k.starts_with("x_")) j[k] = v;
    if (!p.requires_.empty()) {
        ojson r = ojson::object();
        for (auto const& [name, req] : p.requires_) {
            ojson o = ojson::object();
            if (!req.version.empty()) o["version"] = req.version;
            if (!req.components.empty()) o["components"] = req.components;
            r[name] = std::move(o);
        }
        j["requires"] = std::move(r);
    }
    if (!p.configurations.empty()) j["configurations"] = p.configurations;
    if (!p.defaultComponents.empty()) j["default_components"] = p.defaultComponents;
    ojson comps = ojson::object();
    for (auto const& [name, c] : p.components) {
        ojson o;
        o["type"] = c.type;
        attributes_json(o, c.attributes);
        if (!c.configurations.empty()) {
            ojson cf = ojson::object();
            for (auto const& [cfg, a] : c.configurations) {
                ojson x = ojson::object();
                attributes_json(x, a);
                cf[cfg] = std::move(x);
            }
            o["configurations"] = std::move(cf);
        }
        comps[name] = std::move(o);
    }
    j["components"] = std::move(comps);
    return j.dump(2) + "\n";
}

std::expected<std::filesystem::path, std::string> prefix_of(const Package& p) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!p.prefix.empty()) {
        const fs::path fixed(p.prefix);
        if (fixed.is_absolute() && fs::is_directory(fixed, ec)) return fixed;
        if (p.cpsPath.empty())
            return std::unexpected(std::format("its `prefix` {} is not an existing absolute directory", p.prefix));
    }
    if (!p.cpsPath.starts_with("@prefix@"))
        return std::unexpected(p.cpsPath.empty()
            ? std::string("it states neither `cps_path` nor `prefix`")
            : std::format("its `cps_path` {} does not begin with @prefix@", p.cpsPath));
    auto tail = std::string_view(p.cpsPath).substr(8);
    while (!tail.empty() && (tail.front() == '/' || tail.front() == '\\')) tail.remove_prefix(1);
    const fs::path rel = fs::path(std::string(tail)).lexically_normal();
    auto strip = [&](fs::path dir) -> std::optional<fs::path> {
        dir = dir.lexically_normal();
        if (!dir.empty() && dir.filename().empty()) dir = dir.parent_path();
        if (rel.empty() || rel == ".") return dir;
        std::vector<fs::path> parts(rel.begin(), rel.end());
        while (!parts.empty() && parts.back().empty()) parts.pop_back();
        for (auto it = parts.rbegin(); it != parts.rend(); ++it) {
            if (dir.filename() != *it) return std::nullopt;
            dir = dir.parent_path();
        }
        return dir;
    };
    const auto dir = fs::absolute(p.file, ec).parent_path();
    if (auto d = strip(dir)) return *d;
    // A file reached through a link: its own directory, as CMake retries with the real path.
    if (auto d = strip(mcpp::libs::path_identity::resolved(p.file).parent_path())) return *d;
    return std::unexpected(std::format("its `cps_path` {} is not the tail of the directory {}", p.cpsPath,
                                       dir.generic_string()));
}

std::filesystem::path resolve(std::string_view path, const std::filesystem::path& prefix,
                              const std::filesystem::path& fileDir) {
    if (path.starts_with("@prefix@")) {
        auto rest = path.substr(8);
        while (!rest.empty() && (rest.front() == '/' || rest.front() == '\\')) rest.remove_prefix(1);
        return (prefix / std::string(rest)).lexically_normal();
    }
    const std::filesystem::path p{std::string(path)};
    return p.is_absolute() ? p.lexically_normal() : (fileDir / p).lexically_normal();
}

Attributes merged(const Component& c, std::string_view configuration) {
    Attributes a = c.attributes;
    if (configuration.empty()) return a;
    if (auto it = c.configurations.find(std::string(configuration)); it != c.configurations.end())
        merge_into(a, it->second);
    return a;
}

std::optional<int> compare_versions(std::string_view a, std::string_view b) {
    auto x = numbers(a), y = numbers(b);
    if (!x || !y) return std::nullopt;
    const auto n = std::max(x->size(), y->size());
    x->resize(n, 0);
    y->resize(n, 0);
    if (*x < *y) return -1;
    if (*x > *y) return 1;
    return 0;
}

bool satisfies(const Package& p, std::string_view requested) {
    if (requested.empty()) return true;
    if (p.version.empty()) return false;
    const auto upper = compare_versions(requested, p.version);
    const auto lower = compare_versions(p.compatVersion.empty() ? p.version : p.compatVersion, requested);
    return upper && lower && *upper <= 0 && *lower <= 0;
}

std::string compat_version_of(std::string_view version) {
    auto n = numbers(version);
    if (!n || n->empty()) return std::string(version);
    n->resize(3, 0);
    if ((*n)[0] > 0) return std::format("{}.0.0", (*n)[0]);
    if ((*n)[1] > 0) return std::format("0.{}.0", (*n)[1]);
    return std::format("0.0.{}", (*n)[2]);
}

Platform platform_of(const TargetWords& t) {
    Platform p;
    p.isa = t.arch;
    p.kernel = !t.uname.empty() ? lower(t.uname) : lower(t.os);
    // The C library's vendor is the triple's environment, in CPS's word for the one that
    // differs (`msvc` is `microsoft`); a triple that states no environment states no vendor.
    // MinGW's `gnu` and CPS's `mingw` are one vendor (`mismatches`); the kernel keeps them
    // apart from glibc's.
    p.cRuntimeVendor = t.env == "msvc" ? std::string("microsoft") : t.env;
    if (t.cxxStdlib == "libstdc++") p.cppRuntimeVendor = "gnu";
    else if (t.cxxStdlib == "libc++") p.cppRuntimeVendor = "llvm";
    else if (t.cxxStdlib == "msvc-stl") p.cppRuntimeVendor = "microsoft";
    return p;
}

std::vector<std::string> mismatches(const Platform& stated, const Platform& build) {
    std::vector<std::string> out;
    auto field = [&](std::string_view key, const std::string& s, const std::string& b, bool isa) {
        if (s.empty() || b.empty()) return;
        const bool same = isa && !isa_family(s).empty() ? isa_family(s) == isa_family(b)
                        : same_word(s, b) || (vendor_family(s) && vendor_family(s) == vendor_family(b));
        if (!same) out.push_back(std::format("{} {}, this build {}", key, s, b));
    };
    field("isa", stated.isa, build.isa, true);
    field("kernel", stated.kernel, build.kernel, false);
    field("c_runtime_vendor", stated.cRuntimeVendor, build.cRuntimeVendor, false);
    field("cpp_runtime_vendor", stated.cppRuntimeVendor, build.cppRuntimeVendor, false);
    return out;
}

std::vector<std::string> preferred_configurations(std::string_view profile) {
    if (profile == "dev") return {"Debug"};
    if (profile == "release") return {"Release", "RelWithDebInfo", "MinSizeRel"};
    return {};
}

std::string_view configuration_of(std::string_view profile) { return profile == "dev" ? "Debug" : "Release"; }

std::string cxx_feature(int level) { return std::format("c++{}", level); }

std::optional<int> cxx_level(std::string_view feature) {
    const auto word = lower(feature);
    int level = 0;
    if (!word.starts_with("c++") || word.size() != 5
        || std::from_chars(word.data() + 3, word.data() + 5, level).ptr != word.data() + 5) return std::nullopt;
    return level == 98 ? 3 : level;   // the one of the last century is older than the others
}

} // namespace mcpp::cps
