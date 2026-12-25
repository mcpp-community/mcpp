// mcpp.pack.carried_runtime — the run-time a package of images carries.
//
// A base package supplies the run-time built (SPEC-002 §2.5), and a program
// that uses the shared form carries one (SPEC-014 §1.2). Where no image of the
// program opens another, the names the images import are all it will ever need,
// and the run-time is linked again from its static form with those names alone.
// The link is the build's own: one more shared library of the plan.

export module mcpp.pack.carried_runtime;

import std;
export import mcpp.build.prepare;
import mcpp.build.plan;

export namespace mcpp::pack {

// The plan that links the reduced run-time, and the image it writes.
struct ReducedRuntime {
    mcpp::build::BuildPlan plan;
    std::filesystem::path  image;
};

// The run-time to carry with a leg's `program`, the images it needs and those
// the plan carries; nothing where the built one is carried whole, because an
// image opens another (`oki_open`) and what that one needs is not known.
std::expected<std::optional<ReducedRuntime>, std::string>
reduced_runtime(const mcpp::build::BuildContext& ctx, const std::filesystem::path& program);

} // namespace mcpp::pack

module :private;

import mcpp.libs.copy;
import mcpp.runtime.elf;
import mcpp.toolchain.triple;

namespace mcpp::pack {

namespace {

namespace fs = std::filesystem;
namespace elf = mcpp::runtime::elf;

// The version script that exports `names` under the versions they were
// imported at; a name imported without one is exported with the first.
std::string exports_script(const std::map<std::string, std::set<std::string>>& names) {
    std::set<std::string> plain;
    if (auto it = names.find(""); it != names.end()) plain = it->second;
    std::string out;
    for (auto const& [version, of] : names) {
        if (version.empty()) continue;
        const bool first = out.empty();
        out += version + " {\n  global:\n";
        if (first)
            for (auto const& n : plain) out += "    " + n + ";\n";
        for (auto const& n : of) out += "    " + n + ";\n";
        out += first ? "  local: *;\n};\n" : "};\n";
    }
    if (!out.empty()) return out;
    out = "{\n  global:\n";
    for (auto const& n : plain) out += "    " + n + ";\n";
    return out + "  local: *;\n};\n";
}

// `program`, the images it needs where the build placed them, and theirs.
std::vector<fs::path> images_of(const fs::path& program, const std::vector<fs::path>& carried,
                                const std::string& runtime) {
    std::vector<fs::path> out{ program };
    out.insert(out.end(), carried.begin(), carried.end());
    const auto dir = program.parent_path();
    std::error_code ec;
    for (std::size_t i = 0; i < out.size(); ++i) {
        const auto facts = elf::inspect_elf_runtime(out[i]);
        if (!facts) continue;
        for (auto const& name : facts->needed) {
            if (name == runtime) continue;
            for (auto const& from : { dir, dir.parent_path() / "lib" })
                if (const auto hit = from / name; fs::is_regular_file(hit, ec) && !std::ranges::contains(out, hit)) {
                    out.push_back(hit);
                    break;
                }
        }
    }
    return out;
}

} // namespace

std::expected<std::optional<ReducedRuntime>, std::string>
reduced_runtime(const mcpp::build::BuildContext& ctx, const std::filesystem::path& program) {
    auto const& built = ctx.plan.builtRuntime;
    if (built.archive.empty() || built.sharedName.empty()) return std::nullopt;
    auto exported = elf::inspect_dynamic_symbols(built.shared);
    if (!exported) return std::unexpected(exported.error());
    std::set<std::string> provided;
    for (auto const& s : exported->defined) provided.insert(s.name);

    std::map<std::string, std::set<std::string>> names;   // by version
    for (auto const& image : images_of(program, ctx.plan.carriedImages, built.sharedName)) {
        auto imports = elf::versioned_dynamic_imports(image);
        if (!imports) return std::unexpected(imports.error());
        for (auto const& i : *imports) {
            if (i.name == "oki_open" || i.name == "oki_open_bytes") return std::nullopt;
            if (provided.contains(i.name)) names[i.version].insert(i.name);
        }
    }
    if (names.empty()) return std::nullopt;

    // A build directory of its own that holds one link: the units of the
    // program, and how they are linked and sealed, stay as they were built.
    const auto triple = mcpp::toolchain::triple::parse(ctx.tc.targetTriple);
    const auto dir = ctx.outputDir / "pack-runtime" / (triple ? triple->arch : std::string("host"));
    std::error_code ec;
    fs::create_directories(dir / "bin", ec);
    {
        std::ofstream out(dir / "exports.map", std::ios::binary);
        out << exports_script(names);
        if (!out) return std::unexpected(std::format("cannot write '{}'", (dir / "exports.map").string()));
    }
    // The archive beside the script: the link's words are then relative to the
    // build directory, whatever the path of the package holds.
    if (auto failed = mcpp::libs::copy::file(built.archive, dir / "runtime.a"); failed)
        return std::unexpected(std::format("cannot copy '{}': {}", built.archive.string(), failed.message()));

    ReducedRuntime reduced{ .plan = ctx.plan, .image = dir / "bin" / built.sharedName };
    auto& plan = reduced.plan;
    plan.outputDir = dir;
    plan.publishRootCompileDb = false;   // the project's database is its build's
    plan.builtRuntime = {};
    plan.stdBmiPath.clear();
    plan.stdObjectPath.clear();
    plan.stdModuleUnits.clear();
    plan.compileUnits.clear();
    plan.linkUnits.clear();
    plan.linkGroups.clear();
    plan.resourceUnits.clear();
    plan.actions.clear();
    plan.runtimeDeployFiles.clear();
    plan.carriedImages.clear();
    plan.testFrameworks.clear();
    const bool direct = plan.platform.fields.link.driver.value == "lld";
    const auto flag = [&](std::string word) { return direct ? word : "-Wl," + word; };
    mcpp::build::LinkUnit unit;
    unit.targetName = "mcpp-carried-runtime";
    unit.package = mcpp::build::qualified_package_name(ctx.manifest);
    unit.kind = mcpp::build::LinkUnit::SharedLibrary;
    unit.output = fs::path("bin") / built.sharedName;
    unit.soname = built.sharedName;
    unit.implicitInputs = { "runtime.a", "exports.map" };
    unit.linkFlags = { flag("--whole-archive"), "runtime.a", flag("--no-whole-archive"),
                       flag("--gc-sections"), flag("--version-script=exports.map") };
    plan.linkUnits.push_back(std::move(unit));
    return reduced;
}

} // namespace mcpp::pack
