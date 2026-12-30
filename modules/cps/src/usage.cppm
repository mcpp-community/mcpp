// mcpp.cps.usage -- what a package in a set of prefixes gives the build that asks for it: found by
// the locations CMake searches, matched against the build's platform and the requested version,
// its components closed over their `requires`, and each one's attributes under the configuration
// chosen for the build, in the shape of the directives a build program states (design 2026-11-27
// §3.12.2 two).
//
// THE ANSWER IS DIRECTIVES' MATERIAL, NOT A PACKAGE OF MCPP'S GRAPH. Include directories, compile
// words, link words, run-time directories and the files read: the caller turns them into the
// directives it already has, so a declaration has exactly the effect of a program that wrote them.

export module mcpp.cps.usage;

import std;
import mcpp.cps;
import mcpp.cps.module_metadata;

export namespace mcpp::cps {

struct Request {
    std::string                         name;
    std::vector<std::filesystem::path>  prefixes;       // absolute, searched in order
    std::vector<std::string>            components;     // empty: the package's default components
    std::string                         version;        // empty: any
    std::string                         configuration;  // empty: by `preferred`, then the package's own
    std::vector<std::string>            preferred;      // the profile's preference
    Platform                            build;          // the build's platform, in CPS's words
};

// A module unit a consumer compiles for itself. `inLibrary`: a library of the package holds its
// object, the component's own or that of a component it requires; else the consumer's build does.
struct ConsumedUnit {
    ModuleUnit unit;
    bool       inLibrary = true;
};

struct Usage {
    std::vector<std::string>            includeDirs;    // every language
    std::vector<std::string>            cflags;         // -I, -D and compile flags for C
    std::vector<std::string>            cxxflags;       // ... for C++
    std::vector<std::string>            linkWords;      // libraries by path, then link libraries and flags
    std::vector<std::string>            runtimeDirs;    // the directories of shared libraries
    std::vector<std::filesystem::path>  filesRead;      // every description that went into the answer
    std::vector<ConsumedUnit>           moduleUnits;    // of the components' modules, each file once
    int                                 cxxLevel = 0;   // the least C++ standard a component asks for, 0 for none
    std::string                         cxxLevelOf;     // ... and the component, as "<package>:<component>"
    std::vector<std::string>            notLinked;           // "<package>:<component> (<type>)"
    // The package and configuration chosen for each package read, as "<file> (<configuration>)".
    std::vector<std::string>            chosen;
};

// A refusal: its reason token and the sentence that names the cause and the remedy.
struct Refusal {
    std::string code;     // cps-no-matching-package | cps-components-unstated |
                          // cps-component-not-found | cps-description-invalid
    std::string message;
};

// The directories a package of this name is looked for in under one prefix, in order.
std::vector<std::filesystem::path> search_directories(const std::filesystem::path& prefix, std::string_view name);
// The files that describe a package of this name under the prefixes, in search order.
std::vector<std::filesystem::path> candidates(const std::vector<std::filesystem::path>& prefixes,
                                              std::string_view name);

std::expected<Usage, Refusal> usage(const Request& r);

} // namespace mcpp::cps

module :private;

import mcpp.libs.path_identity;

namespace mcpp::cps {

namespace {

namespace fs = std::filesystem;

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

// The subdirectories of a directory, in name order.
std::vector<fs::path> subdirectories(const fs::path& dir) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (auto const& e : fs::directory_iterator(dir, ec))
        if (e.is_directory(ec)) out.push_back(e.path());
    std::ranges::sort(out);
    return out;
}

// The directories under the prefix whose name begins with `lib`, `lib` first.
std::vector<fs::path> lib_directories(const fs::path& prefix) {
    std::vector<fs::path> out;
    for (auto const& d : subdirectories(prefix))
        if (d.filename().string().starts_with("lib")) out.push_back(d);
    std::ranges::stable_partition(out, [](const fs::path& d) { return d.filename() == "lib"; });
    return out;
}

void add_unique(std::vector<std::string>& to, const std::string& w) {
    if (std::ranges::find(to, w) == to.end()) to.push_back(w);
}

std::string joined(const std::vector<std::string>& v, std::string_view sep = ", ") {
    std::string out;
    for (auto const& s : v) out += (out.empty() ? "" : std::string(sep)) + s;
    return out;
}

// One package read for a request, with its prefix and the configuration chosen for it.
struct Chosen {
    Package     package;
    fs::path    prefix;
    std::string configuration;
};

// What a component is needed for: compile, link, or both.
struct Need {
    bool compile = false;
    bool link = false;
};

class Resolver {
public:
    explicit Resolver(const Request& r) : r_(r) {}

    std::expected<Usage, Refusal> run() {
        auto root = load(r_.name, r_.version);
        if (!root) return std::unexpected(root.error());
        auto wanted = r_.components.empty() ? root->package.defaultComponents : r_.components;
        if (wanted.empty()) {
            std::vector<std::string> names;
            for (auto const& [n, _] : root->package.components) names.push_back(n);
            return std::unexpected(Refusal{"cps-components-unstated", std::format(
                "{} ({}) states no default components and the declaration names none; its components "
                "are {}. Name one: `.component(\"{}\")`", r_.name, root->package.file.generic_string(),
                joined(names), names.empty() ? std::string("<component>") : names.front())});
        }
        for (auto const& c : wanted)
            if (auto v = visit(r_.name, c, Need{true, true}, "the declaration"); !v) return std::unexpected(v.error());
        return finish();
    }

private:
    const Request& r_;
    std::map<std::string, Chosen> packages_;
    std::vector<std::pair<std::string, std::string>> order_;   // post-order: (package, component)
    std::map<std::pair<std::string, std::string>, Need> needs_;
    Usage u_;

    std::expected<Chosen, Refusal> load(const std::string& name, const std::string& version) {
        if (auto it = packages_.find(name); it != packages_.end()) return it->second;
        const auto files = candidates(r_.prefixes, name);
        std::vector<std::string> rejected;
        for (auto const& f : files) {
            auto p = read(f);
            if (!p) return std::unexpected(Refusal{"cps-description-invalid",
                std::format("{} is not a CPS description: {}", f.generic_string(), p.error())});
            const auto stem = f.stem().string();
            if (p->name != stem && lower(p->name) != stem) continue;   // another package's file
            auto why = mismatches(p->platform, r_.build);
            if (!version.empty() && !satisfies(*p, version))
                why.push_back(std::format("version {}{}, requested {}", p->version.empty() ? "unstated" : p->version,
                                          p->compatVersion.empty() ? "" : " (compatible from " + p->compatVersion + ")",
                                          version));
            if (!why.empty()) {
                rejected.push_back(std::format("{}: {}", f.generic_string(), joined(why, "; ")));
                continue;
            }
            auto prefix = prefix_of(*p);
            if (!prefix) return std::unexpected(Refusal{"cps-description-invalid",
                std::format("{} cannot be located: {}", f.generic_string(), prefix.error())});
            for (auto const& read : p->files) u_.filesRead.push_back(read);
            Chosen c{std::move(*p), *prefix, {}};
            c.configuration = choose_configuration(c.package);
            u_.chosen.push_back(std::format("{} ({})", c.package.file.generic_string(),
                                            c.configuration.empty() ? "no configuration" : c.configuration));
            return packages_.emplace(name, std::move(c)).first->second;
        }
        std::string prefixes;
        for (auto const& p : r_.prefixes) prefixes += (prefixes.empty() ? "" : ", ") + p.generic_string();
        if (!rejected.empty())
            return std::unexpected(Refusal{"cps-no-matching-package", std::format(
                "no description of {} in {} matches this build:\n  {}\nAdd the installation for this build's "
                "platform to a prefix{}", name, prefixes, joined(rejected, "\n  "),
                version.empty() ? std::string{} : ", or request another version")});
        std::string looked;
        for (auto const& p : r_.prefixes)
            for (auto const& d : search_directories(p, name)) looked += "\n  " + d.generic_string();
        return std::unexpected(Refusal{"cps-no-matching-package", std::format(
            "no {}.cps in {}; looked in:{}\nCheck that the installation wrote a CPS description "
            "(CMake 4.3 or later: install(PACKAGE_INFO), or CMAKE_INSTALL_EXPORTS_AS_PACKAGE_INFO), and "
            "that the prefix is the installation's", name, prefixes, looked)});
    }

    // The configuration a package's attributes are read under: the declaration's, the profile's
    // preference, the package's own, then the first by name; none for a package that has none.
    std::string choose_configuration(const Package& p) {
        if (p.available.empty()) return {};
        auto has = [&](const std::string& c) { return std::ranges::find(p.available, c) != p.available.end(); };
        if (!r_.configuration.empty() && has(r_.configuration)) return r_.configuration;
        for (auto const& c : r_.preferred) if (has(c)) return c;
        for (auto const& c : p.configurations) if (has(c)) return c;
        auto sorted = p.available;
        std::ranges::sort(sorted);
        return sorted.front();
    }

    // `pkg:comp` names a component of another package, `:comp` and `comp` one of `current`.
    std::pair<std::string, std::string> split(const std::string& current, const std::string& ref) {
        const auto colon = ref.find(':');
        if (colon == std::string::npos) return {current, ref};
        if (colon == 0) return {current, ref.substr(1)};
        return {ref.substr(0, colon), ref.substr(colon + 1)};
    }

    std::expected<void, Refusal> visit(const std::string& pkgName, const std::string& comp, Need need,
                                       const std::string& from) {
        auto& had = needs_[{pkgName, comp}];
        const bool fresh = !had.compile && !had.link;
        if ((had.compile || !need.compile) && (had.link || !need.link)) return {};
        had.compile = had.compile || need.compile;
        had.link = had.link || need.link;
        std::string version;
        if (pkgName != r_.name)
            if (auto root = packages_.find(r_.name); root != packages_.end())
                if (auto req = root->second.package.requires_.find(pkgName); req != root->second.package.requires_.end())
                    version = req->second.version;
        auto chosen = load(pkgName, pkgName == r_.name ? r_.version : version);
        if (!chosen) return std::unexpected(chosen.error());
        auto const& p = chosen->package;
        auto it = p.components.find(comp);
        if (it == p.components.end()) {
            std::vector<std::string> names;
            for (auto const& [n, _] : p.components) names.push_back(n);
            return std::unexpected(Refusal{"cps-component-not-found", std::format(
                "{} has no component {}, which {} names; its components are {}", pkgName, comp, from,
                joined(names))});
        }
        const auto a = merged(it->second, chosen->configuration);
        const auto who = std::format("{}:{}", pkgName, comp);
        // A required component's compile and link attributes both reach the build; a
        // `link_requires` component's link alone, a `compile_requires` one's compile alone.
        for (auto const& ref : a.requires_) {
            auto [pk, c] = split(pkgName, ref);
            if (auto v = visit(pk, c, need, who); !v) return v;
        }
        if (need.link)
            for (auto const& ref : a.linkRequires) {
                auto [pk, c] = split(pkgName, ref);
                if (auto v = visit(pk, c, Need{false, true}, who); !v) return v;
            }
        if (need.compile)
            for (auto const& ref : a.compileRequires) {
                auto [pk, c] = split(pkgName, ref);
                if (auto v = visit(pk, c, Need{true, false}, who); !v) return v;
            }
        if (fresh) order_.emplace_back(pkgName, comp);
        return {};
    }

    void compile_words(const Chosen& c, const std::string& comp, const Attributes& a) {
        const auto dir = c.package.file.parent_path();
        for (auto const& [lang, list] : a.includes)
            for (auto const& inc : list) {
                const auto path = resolve(inc, c.prefix, dir).generic_string();
                if (lang == "*") add_unique(u_.includeDirs, path);
                else if (lang == "c") add_unique(u_.cflags, "-I" + path);
                else if (lang == "cpp") add_unique(u_.cxxflags, "-I" + path);
            }
        auto define = [](const std::string& k, const std::optional<std::string>& v) {
            return v ? std::format("-D{}={}", k, *v) : std::format("-D{}", k);
        };
        auto in = [&](std::string_view lang, const std::string& k) {
            auto l = a.definitions.find(std::string(lang));
            return l != a.definitions.end() && l->second.contains(k);
        };
        for (auto const& [lang, defs] : a.definitions)
            for (auto const& [k, v] : defs) {
                if (lang == "*" || lang == "c")
                    if (lang == "c" || !in("c", k)) add_unique(u_.cflags, define(k, v));
                if (lang == "*" || lang == "cpp")
                    if (lang == "cpp" || !in("cpp", k)) add_unique(u_.cxxflags, define(k, v));
            }
        for (auto const& [lang, list] : a.compileFlags)
            for (auto const& f : list) {
                if (lang == "*" || lang == "c") u_.cflags.push_back(f);
                if (lang == "*" || lang == "cpp") u_.cxxflags.push_back(f);
            }
        for (auto const& f : a.compileFeatures)
            if (const auto level = cxx_level(f); level && *level > u_.cxxLevel) {
                u_.cxxLevel = *level;
                u_.cxxLevelOf = std::format("{}:{}", c.package.name, comp);
            }
    }

    // Whether a component, or one of its package that it requires, is a library.
    bool in_a_library(const Chosen& c, const std::string& comp) {
        std::vector<std::string> open{comp};
        std::set<std::string> seen;
        while (!open.empty()) {
            const auto name = std::move(open.back());
            open.pop_back();
            const auto at = c.package.components.find(name);
            if (at == c.package.components.end() || !seen.insert(name).second) continue;
            if (at->second.type == "archive" || at->second.type == "dylib") return true;
            for (auto const& ref : merged(at->second, c.configuration).requires_)
                if (auto [package, next] = split(c.package.name, ref); package == c.package.name) open.push_back(next);
        }
        return false;
    }

    // The units of a component's modules. The standard library's own are the toolchain's to give.
    std::expected<void, Refusal> module_units(const Chosen& c, const std::string& comp, const Attributes& a) {
        if (a.moduleMetadata.empty()) return {};
        const auto file = resolve(a.moduleMetadata, c.prefix, c.package.file.parent_path());
        const auto refused = [&](std::string why) {
            return std::unexpected(Refusal{"cps-description-invalid", std::format(
                "{} names {} as its module metadata, and {}", c.package.file.generic_string(),
                file.generic_string(), why)});
        };
        auto units = read_module_metadata(file);
        if (!units) return refused(units.error());
        u_.filesRead.push_back(file);
        const bool inLibrary = in_a_library(c, comp);
        for (auto& unit : *units) {
            if (unit.isStandard || std::ranges::contains(u_.moduleUnits, unit.source,
                                                         [](const ConsumedUnit& m) { return m.unit.source; })) continue;
            std::error_code ec;
            if (!fs::is_regular_file(unit.source, ec))
                return refused(std::format("the source of the module `{}` it names, {}, is not there", unit.name,
                                           unit.source.generic_string()));
            u_.moduleUnits.push_back({std::move(unit), inLibrary});
        }
        return {};
    }

    void link_words(const Chosen& c, const std::string& comp, const std::string& type, const Attributes& a) {
        const auto dir = c.package.file.parent_path();
        const auto who = std::format("{}:{}", c.package.name, comp);
        if (type == "archive" || type == "dylib") {
            const auto& at = type == "dylib" && !a.linkLocation.empty() ? a.linkLocation : a.location;
            if (!at.empty()) add_unique(u_.linkWords, resolve(at, c.prefix, dir).generic_string());
            if (type == "dylib" && !a.location.empty())
                add_unique(u_.runtimeDirs, resolve(a.location, c.prefix, dir).parent_path().generic_string());
        } else if (type != "interface") {
            add_unique(u_.notLinked, std::format("{} ({})", who, type.empty() ? "no type" : type));
        }
        for (auto const& l : a.linkLibraries) {
            if (l.starts_with("-") || std::filesystem::path(l).is_absolute()) u_.linkWords.push_back(l);
            else u_.linkWords.push_back("-l" + l);
        }
        for (auto const& f : a.linkFlags) u_.linkWords.push_back(f);
    }

    std::expected<Usage, Refusal> finish() {
        // `order_` is post-order (a component after what it requires); a link line names a
        // library before the ones it depends on, so the words are emitted in reverse.
        for (auto it = order_.rbegin(); it != order_.rend(); ++it) {
            auto const& [pkgName, comp] = *it;
            auto const& c = packages_.at(pkgName);
            auto const& component = c.package.components.at(comp);
            const auto a = merged(component, c.configuration);
            const auto need = needs_.at(*it);
            if (need.compile) {
                compile_words(c, comp, a);
                if (auto r = module_units(c, comp, a); !r) return std::unexpected(r.error());
            }
            if (need.link) link_words(c, comp, component.type, a);
        }
        return u_;
    }
};

} // namespace

std::vector<std::filesystem::path> search_directories(const std::filesystem::path& prefix, std::string_view name) {
    std::vector<fs::path> out;
    std::vector<std::string> names{std::string(name)};
    if (lower(name) != name) names.push_back(lower(name));
    auto named = [&](const fs::path& base, bool wildcard) {
        for (auto const& n : names) {
            out.push_back(base / n);
            if (wildcard)
                for (auto const& sub : subdirectories(base / n)) out.push_back(sub);
        }
    };
    named(prefix / "cps", true);
    out.push_back(prefix / "cps");
    for (auto const& n : names) {
        out.push_back(prefix / n / "cps");
        for (auto const& sub : subdirectories(prefix / n))
            if (sub.filename() != "cps") out.push_back(sub / "cps");
    }
    for (auto const& lib : lib_directories(prefix)) {
        named(lib / "cps", true);
        // `lib/<triple>/cps/<name>/`: a package mcpp packed, one leg per directory (and CMake's
        // `lib/<ARCH>/cps/<name>/` on a multiarch host).
        for (auto const& arch : subdirectories(lib))
            if (arch.filename() != "cps") named(arch / "cps", false);
        out.push_back(lib / "cps");
    }
    named(prefix / "share" / "cps", true);
    out.push_back(prefix / "share" / "cps");
    return out;
}

std::vector<std::filesystem::path> candidates(const std::vector<std::filesystem::path>& prefixes,
                                              std::string_view name) {
    std::vector<fs::path> dirs;
    for (auto const& prefix : prefixes) {
        auto here = search_directories(prefix, name);
        dirs.insert(dirs.end(), here.begin(), here.end());
    }
    std::vector<fs::path> out;
    std::set<fs::path> seen;
    std::error_code ec;
    const std::array<std::string, 2> files{std::string(name) + ".cps", lower(name) + ".cps"};
    for (auto const& dir : dirs)
        for (auto const& file : files) {
            const auto f = dir / file;
            if (!fs::is_regular_file(f, ec)) continue;
            namespace id = mcpp::libs::path_identity;
            if (seen.insert(id::resolved(f)).second) out.push_back(f);
        }
    return out;
}

std::expected<Usage, Refusal> usage(const Request& r) {
    return Resolver(r).run();
}

} // namespace mcpp::cps
