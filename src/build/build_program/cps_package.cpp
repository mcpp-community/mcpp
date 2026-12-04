// A build program's `mcpp::cps_package` declaration, read into the directives it amounts to
// (design 2026-11-27 §3.12.2 two).
//
// THE DECLARATION ADDS NO MECHANISM. A package another build system installed reaches the build
// the way any package a build program maps does: through `include-dir`, `cflag`, `cxxflag`,
// `link-flag`, `runtime-search-dir` and `rerun-if-changed`. This file turns a declaration into
// those lines and hands them to the directive table, which spells and checks them as it does a
// program's own; the record of the run then holds those lines and no declaration, so a replay
// applies them as it applies any other. What CPS means -- where a description is, which platform
// it is for, which components and configuration it gives -- is mcpp.cps's.
//
// AN IMPLEMENTATION UNIT OF mcpp.build.build_program, NOT A MODULE OF ITS OWN: importing the
// format's modules (and the system table) into the build program's interface made GCC 16.1
// crash at `import mcpp.cli` in src/main.cpp, the shape mcpp#1027 records; imported here, they
// are no part of any BMI an importer reads.
module mcpp.build.build_program;

import std;
import nlohmann.json;
import mcpp.cps;
import mcpp.cps.usage;
import mcpp.build.directives;
import mcpp.build.refusal;
import mcpp.diag;
import mcpp.manifest.flag_words;
import mcpp.toolchain.dialect;
import mcpp.toolchain.target_rows;

namespace mcpp::build::cps_package {

namespace {

namespace dirs = mcpp::build::directives;
namespace refusal = mcpp::build::refusal;

// What the declaring program's build is: the package's root (where a relative prefix is), its
// name for messages, its target in mcpp's words, and its profile.
struct Context {
    std::filesystem::path   root;
    std::string             packageName;
    mcpp::cps::TargetWords  target;
    std::string             profile;
};

refusal::Code code_of(std::string_view token) {
    if (token == "cps-no-matching-package") return refusal::Code::CpsNoMatchingPackage;
    if (token == "cps-components-unstated") return refusal::Code::CpsComponentsUnstated;
    if (token == "cps-component-not-found") return refusal::Code::CpsComponentNotFound;
    if (token == "cps-description-invalid") return refusal::Code::CpsDescriptionInvalid;
    return refusal::Code::Other;
}

std::vector<std::string> strings(const nlohmann::json& j, const char* key) {
    std::vector<std::string> out;
    if (auto it = j.find(key); it != j.end() && it->is_array())
        for (auto const& v : *it)
            if (v.is_string()) out.push_back(v.get<std::string>());
    return out;
}

// The directive lines a package's usage amounts to, in the order a program would state them.
std::vector<std::string> lines_of(const mcpp::cps::Usage& u) {
    using mcpp::manifest::flag_element;
    std::vector<std::string> out;
    for (auto const& f : u.filesRead) out.push_back("mcpp:rerun-if-changed=" + f.generic_string());
    for (auto const& i : u.includeDirs) out.push_back("mcpp:include-dir=" + i);
    for (auto const& w : u.cflags) out.push_back("mcpp:cflag=" + flag_element(w));
    for (auto const& w : u.cxxflags) out.push_back("mcpp:cxxflag=" + flag_element(w));
    for (auto const& w : u.linkWords) out.push_back("mcpp:link-flag=" + flag_element(w));
    for (auto const& r : u.runtimeDirs) out.push_back("mcpp:runtime-search-dir=" + r);
    return out;
}

} // namespace

std::expected<void, std::string> expand(mcpp::build::directives::Directives& d,
                                        const mcpp::toolchain::CommandDialect& dial,
                                        const std::filesystem::path& root, std::string_view who,
                                        const std::vector<std::pair<std::string, std::string>>& contract) {
    namespace dirs = mcpp::build::directives;
    auto value = [&](std::string_view key) {
        auto it = std::ranges::find_if(contract, [&](auto const& kv) { return kv.first == key; });
        return it == contract.end() ? std::string{} : it->second;
    };
    Context ctx;
    ctx.root = root;
    ctx.packageName = std::string(who);
    ctx.target.arch = value("MCPP_TARGET_ARCH");
    ctx.target.os = value("MCPP_TARGET_OS");
    ctx.target.env = value("MCPP_TARGET_ENV");
    ctx.target.cxxStdlib = value("MCPP_CXX_STDLIB");
    if (const auto* system = mcpp::toolchain::target::find_system(ctx.target.os))
        ctx.target.uname = std::string(system->uname);
    ctx.profile = value("MCPP_PROFILE");
    auto declarations = std::move(d.at(dirs::Slot::CpsPackages));
    d.at(dirs::Slot::CpsPackages).clear();
    const auto build = mcpp::cps::platform_of(ctx.target);
    for (auto const& payload : declarations) {
        auto j = nlohmann::json::parse(payload, nullptr, false);
        const auto name = j.is_object() ? j.value("name", std::string{}) : std::string{};
        if (name.empty() || j.value("overflow", false)) {
            refusal::record(refusal::Code::CpsDescriptionInvalid);
            return std::unexpected(std::format(
                "build.mcpp of '{}' emitted `mcpp:cps-package={}`, which is not a cps_package declaration "
                "(it names no package{})", ctx.packageName, payload,
                j.is_object() && j.value("overflow", false) ? ", or the program ran out of memory writing it" : ""));
        }
        mcpp::cps::Request r;
        r.name = name;
        for (auto const& p : strings(j, "prefixes")) {
            const std::filesystem::path prefix(p);
            r.prefixes.push_back((prefix.is_absolute() ? prefix : ctx.root / prefix).lexically_normal());
        }
        r.components = strings(j, "components");
        r.version = j.value("version", std::string{});
        r.configuration = j.value("configuration", std::string{});
        r.preferred = mcpp::cps::preferred_configurations(ctx.profile);
        r.build = build;
        if (r.prefixes.empty()) {
            refusal::record(refusal::Code::CpsNoMatchingPackage);
            return std::unexpected(std::format(
                "build.mcpp of '{}' declares the CPS package '{}' in no prefix: name the installation with "
                "`.prefix(\"<dir>\")`", ctx.packageName, name));
        }
        auto u = mcpp::cps::usage(r);
        if (!u) {
            refusal::record(code_of(u.error().code));
            return std::unexpected(std::format("build.mcpp of '{}' declares the CPS package '{}': {} [{}]",
                                               ctx.packageName, name, u.error().message, u.error().code));
        }
        for (auto const& line : lines_of(*u)) dirs::accept_line(d, dial, ctx.root, line);
        for (auto const& c : u->modulesNotImported)
            mcpp::diag::note("cps/modules-not-imported", std::format(
                "{}: the CPS component {} describes C++ modules; mcpp uses its library and headers and does "
                "not import modules through CPS", ctx.packageName, c));
        for (auto const& c : u->notLinked)
            mcpp::diag::note("cps/component-not-linked", std::format(
                "{}: the CPS component {} is not a library, so it reaches neither the compile nor the link",
                ctx.packageName, c));
    }
    return {};
}

} // namespace mcpp::build::cps_package
