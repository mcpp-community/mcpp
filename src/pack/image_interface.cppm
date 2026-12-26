// mcpp.pack.image_interface — the interface by which a program of a system uses
// a library's image (SPEC-014 §6.1).
//
// A leg that a platform's loader runs is linked by programs of that platform
// alone. For a program of Linux, macOS or Windows the platform names a program
// that writes, from the library's own headers or modules, what such a program
// compiles instead. This module is the exchange with it: the request, the run and
// the answer. What the answer means is the generator's; mcpp knows its keys.

export module mcpp.pack.image_interface;

import std;
import mcpp.manifest.distribution;

export namespace mcpp::pack {

// Where the generated files lie in the package.
inline constexpr std::string_view kInterfaceDirectory = "interface-c";

// One image of the library in the staged tree, and what its units are compiled with.
struct InterfaceLeg {
    std::string              dir;        // its directory below lib/
    std::string              triple;
    std::string              arch;
    std::string              image;      // relative to that directory
    std::filesystem::path    compiler;
    std::vector<std::string> words;
};

struct InterfaceRequest {
    std::string              package;    // `<namespace>.<name>`
    std::string              version;
    std::filesystem::path    sourceRoot; // the source package's own directory
    std::filesystem::path    root;       // the staged tree; relative paths below are its
    std::vector<std::string> includeDirs;
    std::vector<std::string> headers;    // the names a consumer writes in `#include`
    std::vector<std::pair<std::string, std::string>> modules;   // a module and its unit
    std::vector<std::string> defines;
    std::string              standard;
    std::string              settings;   // `[package.metadata.interface]` as JSON; empty: none
    std::vector<InterfaceLeg> legs;
    std::vector<std::string> native;     // library files of the systems' own legs
};

// A declaration a program cannot have, and where; no systems: on every one.
struct InterfaceAbsence {
    std::string              name, at, why;
    std::vector<std::string> systems;
    bool operator==(const InterfaceAbsence&) const = default;
};

struct ImageInterface {
    // What the package's manifest states of it (SPEC-014 §4.9).
    mcpp::manifest::Distribution::Interface stated;
    std::vector<InterfaceAbsence>           missing;
    // Headers of the package that are not in it, each with what the compiler said.
    std::vector<std::pair<std::string, std::string>> leftOut;
    // The library's side: units compiled over the library into an image of their
    // own, which the package does not carry as sources. Empty: there is none.
    std::string                        libraryName;
    std::vector<std::filesystem::path> librarySources;
    std::vector<std::string>           libraryCxxflags;
};

// Runs `argv`, `{request}` replaced by the request's file, and reads its answer. The
// request, the answer and the library's side, with the directory its units lie in, are
// below `scratch`, which is made anew; what the package carries lies in `<root>/interface-c`.
std::expected<ImageInterface, std::string>
make_image_interface(const InterfaceRequest& request, const std::vector<std::string>& argv,
                     const std::filesystem::path& scratch);

// The answer to `request` in `text`: the part of the above that starts no program.
std::expected<ImageInterface, std::string>
read_image_interface(std::string_view text, const InterfaceRequest& request);

// What the report says of an interface that lacks something: for each system the
// number of declarations missing there and the first of them, and the headers left out.
std::vector<std::string> interface_report(const ImageInterface& made);

} // namespace mcpp::pack

module :private;

import nlohmann.json;
import mcpp.run;

namespace mcpp::pack {

namespace {

using json = nlohmann::ordered_json;
namespace fs = std::filesystem;

std::string request_text(const InterfaceRequest& r, const fs::path& result) {
    json legs = json::array(), modules = json::array();
    for (auto const& l : r.legs)
        legs.push_back({{"name", l.dir}, {"arch", l.arch}, {"image", std::format("lib/{}/{}", l.dir, l.image)},
                        {"compiler", l.compiler.generic_string()}, {"words", l.words}});
    for (auto const& [name, source] : r.modules) modules.push_back({{"name", name}, {"source", source}});
    const json request = {
        {"kind", "mcpp.interface-request"}, {"version", 1},
        {"package", {{"name", r.package}, {"version", r.version}}},
        {"source_root", r.sourceRoot.generic_string()}, {"root", r.root.generic_string()},
        {"include_dirs", r.includeDirs}, {"headers", r.headers}, {"modules", modules}, {"defines", r.defines},
        {"standard", r.standard},
        {"settings", r.settings.empty() ? json::object() : json::parse(r.settings)},
        {"legs", legs}, {"native", r.native},
        {"out", (r.root / kInterfaceDirectory).generic_string()}, {"result", result.generic_string()},
    };
    return request.dump(2) + "\n";
}

std::vector<std::string> strings(const json& of, const char* key) {
    const auto at = of.find(key);
    return at == of.end() ? std::vector<std::string>{} : at->get<std::vector<std::string>>();
}

// A path the answer states relative to its directory, relative to the package.
// One that leaves the directory is refused: the package would carry it, or name
// a file of this machine.
std::string placed(const std::string& stated) {
    const auto path = fs::path(stated).lexically_normal();
    // A root of any kind: `/x' has no root name on Windows, and is absolute on the others only.
    if (path.has_root_path() || (!path.empty() && *path.begin() == ".."))
        throw std::runtime_error(std::format("'{}' lies outside its directory", stated));
    const auto in = (fs::path(kInterfaceDirectory) / path).lexically_normal();
    return (in.has_filename() ? in : in.parent_path()).generic_string();
}

std::vector<std::string> placed(const std::vector<std::string>& stated) {
    std::vector<std::string> out;
    for (auto const& path : stated) out.push_back(placed(path));
    return out;
}

ImageInterface answer(const json& a, const InterfaceRequest& request) {
    if (a.value("kind", "") != "mcpp.interface-result" || a.value("version", 0) != 1)
        throw std::runtime_error("it is no `mcpp.interface-result` of version 1");
    ImageInterface out;
    auto const& leg = request.legs.front();
    auto const& carrier = a.at("carrier");
    out.stated = {
        .leg             = leg.triple.substr(leg.arch.size() + 1),
        .includeDirs     = placed(strings(a, "include_dirs")),
        .sources         = placed(strings(a, "sources")),
        .modules         = placed(strings(a, "modules")),
        .images          = { leg.image },
        .carrierName     = carrier.at("name"),
        .carrierVersion  = carrier.at("version"),
        .carrierFeatures = strings(carrier, "features"),
        .compilers       = strings(a, "compilers"),
    };
    if (auto library = a.find("library"); library != a.end() && !library->is_null()) {
        out.libraryName     = library->at("name");
        out.libraryCxxflags = strings(*library, "cxxflags");
        for (auto const& source : placed(strings(*library, "sources"))) out.librarySources.push_back(source);
    }
    for (auto const& m : a.value("missing", json::array()))
        out.missing.push_back({m.value("name", ""), m.value("at", ""), m.value("why", ""), strings(m, "systems")});
    for (auto const& l : a.value("left_out", json::array()))
        out.leftOut.emplace_back(l.value("header", ""), l.value("why", ""));
    for (auto const& system : strings(a, "systems"))
        if (std::ranges::none_of(out.missing, [&](auto const& m) {
                return m.systems.empty() || std::ranges::contains(m.systems, system); }))
            out.stated.completeOn.push_back(system);
    return out;
}

} // namespace

std::expected<ImageInterface, std::string>
read_image_interface(std::string_view text, const InterfaceRequest& request) {
    try {
        return answer(json::parse(text), request);
    } catch (const std::exception& e) {
        return std::unexpected(std::format("its answer is not read: {}", e.what()));
    }
}

std::expected<ImageInterface, std::string>
make_image_interface(const InterfaceRequest& request, const std::vector<std::string>& argv, const fs::path& scratch) {
    std::error_code ec;
    fs::remove_all(scratch, ec);
    fs::create_directories(scratch, ec);
    if (ec) return std::unexpected(std::format("{} cannot be made: {}", scratch.string(), ec.message()));
    const auto asked = scratch / "request.json", result = scratch / "result.json";
    std::string text;
    try {
        text = request_text(request, result);
    } catch (const std::exception& e) {
        return std::unexpected(std::format("[package.metadata.interface]: {}", e.what()));
    }
    if (!(std::ofstream(asked, std::ios::binary) << text))
        return std::unexpected(std::format("{} cannot be written", asked.string()));

    auto command = argv;
    for (auto& word : command)
        if (word == "{request}") word = asked.generic_string();
    int unstarted = 0;
    auto run = mcpp::run::capture_exec(command, {}, {}, &unstarted);
    if (unstarted != 0)
        return std::unexpected(std::format("{} cannot be started ({})", command.front(), run.spawn_detail));
    if (run.exit_code != 0)
        return std::unexpected(std::format("{} ended with {}:\n{}", fs::path(command.front()).stem().string(),
                                           run.exit_code, run.output));
    std::ifstream in(result, std::ios::binary);
    if (!in) return std::unexpected(std::format("{} wrote no answer", command.front()));
    const std::string said{std::istreambuf_iterator<char>(in), {}};
    auto made = read_image_interface(said, request);
    if (!made) return made;

    // The library's side is no part of the package: what lies beside its units goes with them.
    for (auto& source : made->librarySources) {
        const auto below = source.lexically_relative(kInterfaceDirectory);
        const auto from = request.root / kInterfaceDirectory / *below.begin(), to = scratch / "side" / *below.begin();
        fs::create_directories(to.parent_path(), ec);
        if (fs::exists(from, ec)) fs::rename(from, to, ec);
        if (ec) return std::unexpected(std::format("{} cannot be moved: {}", from.string(), ec.message()));
        source = scratch / "side" / below;
    }
    return made;
}

std::vector<std::string> interface_report(const ImageInterface& made) {
    // One is said with its reason; of more, the first names, and mcpp-package.json has the reasons.
    using Reasons = std::vector<std::pair<std::string, std::string>>;
    std::map<std::string, Reasons> of;
    for (auto const& m : made.missing) {
        if (m.systems.empty()) of["any system"].emplace_back(m.name, m.why);
        for (auto const& system : m.systems) of[system].emplace_back(m.name, m.why);
    }
    const auto listed = [](const Reasons& all) {
        if (all.size() == 1) return std::format("{}: {}", all.front().first, all.front().second);
        constexpr std::size_t shown = 3;
        std::string names;
        for (auto const& [name, _] : all | std::views::take(shown)) names += (names.empty() ? "" : ", ") + name;
        return std::format("{}: {}{}", all.size(), names, all.size() > shown ? ", ..." : "");
    };
    std::vector<std::string> out;
    for (auto const& [system, missing] : of) out.push_back(std::format("not used on {}: it lacks {}", system, listed(missing)));
    if (!made.leftOut.empty())
        out.push_back("without headers that no program can include alone: " + listed(made.leftOut));
    return out;
}

} // namespace mcpp::pack
