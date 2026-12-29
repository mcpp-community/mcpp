// mcpp.cps.module_metadata -- the file CPS's `cpp_module_metadata` names: the module units a built
// library gives its consumers, in the format of P3286 (the one libc++ and libstdc++ ship beside their
// libraries, and CMake 4.3 reads and writes for an exported target).
//
// A library's objects are not enough to import its modules: a BMI fits one compiler and one set of
// flags, so the interface units travel as sources and each consumer compiles its own. The file names
// them, and what a unit needs beyond what every consumer of the library is compiled with.

export module mcpp.cps.module_metadata;

import std;

export namespace mcpp::cps {

// One word of `local-arguments.definitions`: `-D<name>`, `-D<name>=<value>` or `-U<name>`.
struct ModuleDefine {
    std::string                name;
    std::optional<std::string> value;
    bool                       undefine = false;
};

struct ModuleUnit {
    std::string                        name;                   // `foo`, `foo:part`
    std::filesystem::path              source;                 // absolute
    bool                               isInterface = true;     // false: an internal partition an interface needs
    bool                               isStandard  = false;    // a unit of the standard library's own modules
    std::vector<std::filesystem::path> includeDirs;            // absolute, of this unit alone, as the two below
    std::vector<std::filesystem::path> systemIncludeDirs;
    std::vector<ModuleDefine>          definitions;
};

// The units a file names. A relative path in it is relative to the file's directory, as it was given.
std::expected<std::vector<ModuleUnit>, std::string> read_module_metadata(const std::filesystem::path& file);
// The text of a file that lies in `directory`: every path relative to it, so the package can be moved.
std::string write_module_metadata(std::span<const ModuleUnit> units, const std::filesystem::path& directory);

} // namespace mcpp::cps

module :private;

import nlohmann.json;

namespace mcpp::cps {

namespace {

namespace fs = std::filesystem;
using json  = nlohmann::json;
using ojson = nlohmann::ordered_json;

// The major version of the format, and the revision written.
constexpr int kVersion = 1, kRevision = 1;

struct Reader {
    fs::path    dir;
    std::string error = {};   // the first that was met

    void fail(std::string what) { if (error.empty()) error = std::move(what); }

    fs::path path(const std::string& text) const {
        const fs::path p(text);
        return (p.is_absolute() ? p : dir / p).lexically_normal();
    }

    std::vector<fs::path> paths(const json& arguments, const char* key) {
        std::vector<fs::path> out;
        const auto at = arguments.find(key);
        if (at == arguments.end()) return out;
        if (!at->is_array() || !std::ranges::all_of(*at, [](const json& p) { return p.is_string(); })) {
            fail(std::format("`{}` is not a list of paths", key));
            return out;
        }
        for (auto const& p : *at) out.push_back(path(p.get<std::string>()));
        return out;
    }

    bool flag(const json& j, const char* key, bool otherwise) {
        const auto at = j.find(key);
        if (at == j.end()) return otherwise;
        if (!at->is_boolean()) fail(std::format("`{}` is neither true nor false", key));
        return at->is_boolean() ? at->get<bool>() : otherwise;
    }

    ModuleDefine define(const json& j) {
        ModuleDefine out;
        if (!j.is_object() || !j.contains("name") || !j["name"].is_string() || j["name"].get<std::string>().empty()) {
            fail("a definition has no `name`");
            return out;
        }
        out.name = j["name"].get<std::string>();
        out.undefine = flag(j, "undef", false);
        // The schema's value is a string, and the number in the paper's own example is read as its text.
        if (auto at = j.find("value"); at != j.end() && !at->is_null()) {
            if (at->is_string()) out.value = at->get<std::string>();
            else if (at->is_number()) out.value = at->dump();
            else fail(std::format("the value of the definition `{}` is not a string", out.name));
        }
        return out;
    }

    std::string text(const json& j, const char* key) {
        const auto at = j.find(key);
        if (at != j.end() && at->is_string() && !at->get<std::string>().empty()) return at->get<std::string>();
        fail(std::format("a module has no `{}`", key));
        return {};
    }

    ModuleUnit unit(const json& j) {
        ModuleUnit out;
        if (!j.is_object()) {
            fail("`modules` holds something that is not a module");
            return out;
        }
        out.name = text(j, "logical-name");
        out.source = path(text(j, "source-path"));
        out.isInterface = flag(j, "is-interface", true);
        out.isStandard = flag(j, "is-std-library", false);
        const auto at = j.find("local-arguments");
        if (at == j.end()) return out;
        if (!at->is_object()) {
            fail(std::format("the `local-arguments` of `{}` are not a map", out.name));
            return out;
        }
        out.includeDirs = paths(*at, "include-directories");
        out.systemIncludeDirs = paths(*at, "system-include-directories");
        if (auto defs = at->find("definitions"); defs != at->end()) {
            if (!defs->is_array()) fail("`definitions` is not a list");
            else for (auto const& d : *defs) out.definitions.push_back(define(d));
        }
        return out;
    }
};

}  // namespace

std::expected<std::vector<ModuleUnit>, std::string> read_module_metadata(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return std::unexpected("it cannot be read");
    const std::string text(std::istreambuf_iterator<char>(in), {});
    const auto j = json::parse(text, nullptr, false);
    if (!j.is_object()) return std::unexpected("it is not a JSON object");
    const auto version = j.find("version");
    if (version == j.end() || !version->is_number_integer()) return std::unexpected("it states no `version`");
    if (version->get<int>() != kVersion)
        return std::unexpected(std::format("it is of version {} of the format, and mcpp reads version {}", version->get<int>(), kVersion));
    std::vector<ModuleUnit> out;
    const auto modules = j.find("modules");
    if (modules == j.end()) return out;
    if (!modules->is_array()) return std::unexpected("`modules` is not a list");
    Reader reader{ .dir = file.parent_path() };
    for (auto const& m : *modules) out.push_back(reader.unit(m));
    if (!reader.error.empty()) return std::unexpected(reader.error);
    return out;
}

std::string write_module_metadata(std::span<const ModuleUnit> units, const fs::path& directory) {
    const auto relative = [&](const fs::path& p) { return p.lexically_relative(directory).generic_string(); };
    const auto listed = [&](std::span<const fs::path> dirs) {
        ojson out = ojson::array();
        for (auto const& d : dirs) out.push_back(relative(d));
        return out;
    };
    ojson modules = ojson::array();
    for (auto const& u : units) {
        ojson m;
        m["logical-name"] = u.name;
        m["source-path"] = relative(u.source);
        m["is-interface"] = u.isInterface;
        m["is-std-library"] = u.isStandard;
        ojson arguments = ojson::object();
        if (!u.includeDirs.empty()) arguments["include-directories"] = listed(u.includeDirs);
        if (!u.systemIncludeDirs.empty()) arguments["system-include-directories"] = listed(u.systemIncludeDirs);
        for (auto const& d : u.definitions) {
            ojson one;
            one["name"] = d.name;
            if (d.value) one["value"] = *d.value;
            if (d.undefine) one["undef"] = true;
            arguments["definitions"].push_back(std::move(one));
        }
        if (!arguments.empty()) m["local-arguments"] = std::move(arguments);
        modules.push_back(std::move(m));
    }
    ojson out;
    out["version"] = kVersion;
    out["revision"] = kRevision;
    out["modules"] = std::move(modules);
    return out.dump(2) + "\n";
}

} // namespace mcpp::cps
