// The descriptions a library package carries for build systems other than mcpp (design
// 2026-11-27 §3.3.3, §3.12.2 one): per leg a pkg-config `.pc` and a CPS `.cps`, both from the
// facts the stage already holds, side by side under the leg's own directory. mcpp's own
// description is `mcpp-package.json` and the manifest; these two are renderings of the same facts,
// and nothing reads them back into the package.
module mcpp.pack.library;

import std;
import mcpp.cps;
import mcpp.diag;
import mcpp.toolchain.triple;
import mcpp.toolchain.target_rows;

namespace mcpp::pack {

namespace {

// One leg's pkg-config description: everything from the package's own link intent, the prefix
// relative to the file itself.
std::string pc_text(const LibraryPackPlan& plan, const LibraryLeg& leg) {
    std::string requires_;
    for (auto const& [dep, _] : plan.dependencies) requires_ += (requires_.empty() ? "" : ", ") + dep;
    std::string libsPrivate;
    for (auto const& l : plan.systemLibs) libsPrivate += (libsPrivate.empty() ? "" : " ") + l;
    return std::format(
        "# Written by mcpp pack. It describes the header interface of this leg;\n"
        "# `mcpp_abi` is the compatibility tag mcpp checks, which pkg-config does not.\n"
        "prefix=${{pcfiledir}}/../../..\n"
        "includedir=${{prefix}}/include\n"
        "libdir=${{prefix}}/lib/{}\n"
        "mcpp_abi={}\n\n"
        "Name: {}\n"
        "Description: {} {}, a library package written by mcpp pack\n"
        "Version: {}\n"
        "{}"
        "Cflags: -I${{includedir}}\n"
        "Libs: -L${{libdir}} -l{}\n"
        "{}",
        leg.triple, leg.abiTag, package_identity(plan.namespace_, plan.packageName), plan.packageName,
        plan.packageVersion, plan.packageVersion,
        requires_.empty() ? std::string{} : std::format("Requires.private: {}\n", requires_),
        leg.linkName, libsPrivate.empty() ? std::string{} : std::format("Libs.private: {}\n", libsPrivate));
}

// The lowest version a dependency's requirement admits, when CPS can state it: `1.2`, `^1.2`,
// `~1.2`, `>=1.2` and `=1.2` are `1.2`; a range or a wildcard states none.
std::string lower_bound_of(std::string_view req) {
    for (std::string_view op : {">=", "^", "~", "="})
        if (req.starts_with(op)) { req.remove_prefix(op.size()); break; }
    while (!req.empty() && req.front() == ' ') req.remove_prefix(1);
    if (req.empty() || !mcpp::cps::compare_versions(req, req)) return {};
    return std::string(req);
}

// One leg's CPS description: one component named after the package, its library under the leg's
// directory, the header interface, the dependencies as requirements on the components their own
// `.cps` names, and the platform of the leg in CPS's words. A package has no public macros, so it
// states no `definitions`.
mcpp::cps::Package cps_package(const LibraryPackPlan& plan, const LibraryLeg& leg) {
    namespace cps = mcpp::cps;
    const auto identity = package_identity(plan.namespace_, plan.packageName);
    cps::Package p;
    p.name = identity;
    p.version = plan.packageVersion;
    p.compatVersion = cps::compat_version_of(plan.packageVersion);
    p.cpsPath = std::format("@prefix@/lib/{}/cps/{}", leg.triple, identity);
    if (auto t = mcpp::toolchain::triple::parse(leg.triple)) {
        const auto* system = mcpp::toolchain::target::find_system(t->os);
        p.platform = cps::platform_of({t->arch, t->os, t->env,
                                       system ? std::string(system->uname) : std::string{}, leg.cxxStdlib});
    }
    if (!leg.abiTag.empty()) p.extensions["x_mcpp_abi"] = leg.abiTag;
    p.defaultComponents = {plan.packageName};

    cps::Component c;
    c.type = leg.shared ? "dylib" : "archive";
    auto& a = c.attributes;
    a.location = std::format("@prefix@/lib/{}/{}", leg.triple, leg.artifact.filename().string());
    if (!leg.importLibrary.empty())
        a.linkLocation = std::format("@prefix@/lib/{}/{}", leg.triple, leg.importLibrary.filename().string());
    a.includes["*"] = {"@prefix@/include"};
    if (!leg.shared && leg.cxx) a.linkLanguages = {"cpp"};
    for (auto const& l : plan.systemLibs)
        if (l.starts_with("-l")) a.linkLibraries.push_back(l.substr(2));
        else a.linkFlags.push_back(l);
    for (auto const& [dep, req] : plan.dependencies) {
        auto name = plan.dependencyNames.contains(dep) ? plan.dependencyNames.at(dep) : dep;
        p.requires_[dep] = cps::Requirement{lower_bound_of(req), {name}};
        const auto ref = std::format("{}:{}", dep, name);
        // A private dependency is the archive's to link and nobody's to compile against; a
        // shared library already holds what it links.
        if (!plan.privateDependencies.contains(dep)) a.requires_.push_back(ref);
        else if (!leg.shared) a.linkRequires.push_back(ref);
    }
    p.components[plan.packageName] = std::move(c);
    return p;
}

std::expected<void, LibraryPackError> write_text(const std::filesystem::path& file, std::string_view text) {
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    std::ofstream os(file, std::ios::binary);
    os << text;
    if (!os) return std::unexpected(LibraryPackError{ std::format("cannot write '{}'", file.string()) });
    return {};
}

} // namespace

std::expected<void, LibraryPackError> write_descriptions(const LibraryPackPlan& plan) {
    const auto identity = package_identity(plan.namespace_, plan.packageName);
    const bool pc = std::ranges::contains(plan.descriptions, std::string("pkg-config"));
    const bool cps = std::ranges::contains(plan.descriptions, std::string("cps"));
    if (!pc && !cps) return {};
    std::error_code ec;
    if (!std::filesystem::is_directory(plan.stagingRoot / "include", ec)) {
        mcpp::diag::note("pack/no-header-interface", std::format(
            "{} publishes a module interface and no header interface: no .pc or .cps is written, so a "
            "build system other than mcpp has no description to read", identity));
    } else {
        for (auto const& leg : plan.legs) {
            const auto dir = plan.stagingRoot / "lib" / leg.triple;
            auto r = pc ? write_text(dir / "pkgconfig" / (identity + ".pc"), pc_text(plan, leg))
                        : std::expected<void, LibraryPackError>{};
            if (r && cps)
                r = write_text(dir / "cps" / identity / (identity + ".cps"), mcpp::cps::write(cps_package(plan, leg)));
            if (!r) return r;
        }
    }
    if (!plan.targetShared && !plan.dependencies.empty()) {
        std::string deps;
        for (auto const& [dep, _] : plan.dependencies) deps += (deps.empty() ? "" : ", ") + dep;
        mcpp::diag::note("pack/closure-not-in-package", std::format(
            "{} is a static library with dependencies ({}), which the package does not carry: a "
            "consumer outside mcpp needs their binaries and descriptions in its environment. A shared "
            "library, or these dependencies published as library packages, carry the closure",
            identity, deps));
    }
    return {};
}

} // namespace mcpp::pack
