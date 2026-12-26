// mcpp.pack.carried_runtime — the run-time a package of images carries.
//
// A base package supplies the run-time built (SPEC-002 §2.5), and a program
// that uses the shared form carries one (SPEC-014 §1.2). Where nothing of the
// program can open another image, the names its images import or replace are all
// it will ever need, and the run-time is linked again from its static form with
// those names alone. The link is the build's own: one more shared library of the
// plan.

export module mcpp.pack.carried_runtime;

import std;
export import mcpp.build.prepare;
import mcpp.build.plan;

export namespace mcpp::pack {

// The plan that links the reduced run-time, the image it writes, and the names that image has to
// export, each with its version node.
struct ReducedRuntime {
    mcpp::build::BuildPlan              plan;
    std::filesystem::path               image;
    std::map<std::string, std::string>  wanted;
};

// The run-time to carry with a leg's `program`, the images it needs and those
// the plan carries; nothing where the built one is carried whole: because an
// image opens another (`oki_open`) and what that one needs is not known, or
// because the names of the static form cannot be given to be exported, which
// `said` then states.
std::expected<std::optional<ReducedRuntime>, std::string>
reduced_runtime(const mcpp::build::BuildContext& ctx, const std::filesystem::path& program,
                std::string& said);

// The reduced run-time, linked, judged: why the built one is carried instead, or nothing. It is not
// carried where it opens images, because what the program uses of the run-time does so (`dlopen`;
// the reason is then empty), or where it does not export a name the images need at its version.
std::expected<std::optional<std::string>, std::string> carried_whole(const ReducedRuntime& reduced);

// The run-time as the machine provides it to a package that carries none
// (`--mode system`): the package that has it, held to the latest release an
// image of the program names something of (`xim:libokrt@>=1.2`; SPEC-014
// §8.1). Empty where no image of the program needs it.
std::expected<std::string, std::string>
runtime_of_machine(const mcpp::build::BuildContext& ctx, const std::filesystem::path& program);

} // namespace mcpp::pack

module :private;

import mcpp.pack;
import mcpp.pack.distribution;
import mcpp.run;
import mcpp.runtime.elf;
import mcpp.toolchain.model;
import mcpp.toolchain.registry;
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

// The run-time's static form at `to`, each name the built form exports (`provided`) given the
// visibility it has there, by the objcopy of the toolchain that links. An archive hides its
// definitions so that no image that holds it exports them, and a version script cannot export a
// hidden one. Empty, or why it cannot be done.
std::string exportable_archive(const mcpp::toolchain::Toolchain& tc, const fs::path& archive, const fs::path& to,
                               const std::map<std::string, elf::DynamicExport>& provided) {
    const auto objcopy = mcpp::toolchain::binutils_tool(tc, "objcopy");
    if (objcopy.empty()) return "its toolchain has no objcopy to give the static form's names to be exported";
    const auto lists = to.parent_path();
    std::vector<std::string> argv{ objcopy.string() };
    for (auto const& [visibility, isProtected] : {std::pair{"default", false}, std::pair{"protected", true}}) {
        const auto list = lists / (std::string(visibility) + ".names");
        std::ofstream out(list, std::ios::binary);
        for (auto const& [name, exported] : provided)
            if (exported.isProtected == isProtected) out << name << '\n';
        if (!out) return std::format("cannot write '{}'", list.string());
        argv.push_back(std::format("--set-symbols-visibility={}={}", list.string(), visibility));
    }
    argv.push_back(archive.string());
    argv.push_back(to.string());
    const auto ran = mcpp::run::execute(argv);
    if (ran.exit_code == 0) return {};
    return std::format("'{}' did not give the static form's names to be exported: {}",
                       objcopy.filename().string(), ran.output.substr(0, ran.output.find('\n')));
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

bool opens(std::string_view name) {
    return name == "oki_open" || name == "oki_open_bytes";
}

} // namespace

std::expected<std::optional<std::string>, std::string> carried_whole(const ReducedRuntime& reduced) {
    auto imports = elf::versioned_dynamic_imports(reduced.image);
    if (!imports) return std::unexpected(imports.error());
    if (std::ranges::any_of(*imports, [](auto const& i) { return opens(i.name); })) return std::string{};
    auto exported = elf::versioned_dynamic_exports(reduced.image);
    if (!exported) return std::unexpected(exported.error());
    for (auto const& [name, version] : reduced.wanted)
        if (auto at = exported->find(name); at == exported->end() || at->second.version != version)
            return std::format("its static form does not give '{}' to be exported", name);
    return std::nullopt;
}

std::expected<std::optional<ReducedRuntime>, std::string>
reduced_runtime(const mcpp::build::BuildContext& ctx, const std::filesystem::path& program,
                std::string& said) {
    auto const& built = ctx.plan.builtRuntime;
    if (built.archive.empty() || built.sharedName.empty()) return std::nullopt;
    auto provided = elf::versioned_dynamic_exports(built.shared);
    if (!provided) return std::unexpected(provided.error());

    std::map<std::string, std::string> wanted;   // name -> version
    for (auto const& image : images_of(program, ctx.plan.carriedImages, built.sharedName)) {
        auto imports = elf::versioned_dynamic_imports(image);
        if (!imports) return std::unexpected(imports.error());
        for (auto const& i : *imports) {
            // An image that names the loader's opening itself opens images whatever the run-time keeps.
            if (opens(i.name)) return std::nullopt;
            if (provided->contains(i.name)) wanted.emplace(i.name, i.version);
        }
        // A name an image defines that the run-time provides is the program's in place of the
        // run-time's (`malloc`, `operator new`): it stays exported, under the run-time's own node,
        // so that the run-time's references reach the program's definition.
        auto defined = elf::inspect_dynamic_symbols(image);
        if (!defined) return std::unexpected(defined.error());
        for (auto const& d : defined->defined)
            if (auto at = provided->find(d.name); at != provided->end()) wanted.insert_or_assign(d.name, at->second.version);
    }
    if (wanted.empty()) return std::nullopt;
    std::map<std::string, std::set<std::string>> names;   // by version
    for (auto const& [name, version] : wanted) names[version].insert(name);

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
    if (said = exportable_archive(ctx.tc, built.archive, dir / "runtime.a", *provided); !said.empty())
        return std::nullopt;

    ReducedRuntime reduced{ .plan = ctx.plan, .image = dir / "bin" / built.sharedName, .wanted = std::move(wanted) };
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

std::expected<std::string, std::string>
runtime_of_machine(const mcpp::build::BuildContext& ctx, const std::filesystem::path& program) {
    auto const& runtime = ctx.plan.builtRuntime.sharedName;
    const auto name = fs::path(runtime).stem().string();
    std::string found;
    for (auto const& image : images_of(program, ctx.plan.carriedImages, runtime)) {
        const auto facts = elf::inspect_elf_runtime(image);
        if (!facts || !std::ranges::contains(facts->needed, runtime)) continue;
        auto ranges = version_ranges(image, ctx.suppliedLibraries);
        if (!ranges) return std::unexpected(ranges.error());
        // A run-time whose names have no version node serves with any release.
        if (found.empty()) found = "xim:" + name;
        for (auto const& range : *ranges)
            if (range.starts_with(name + " "))
                found = found.contains('@') ? distribution::stricter(found, distribution::package_for_range(range))
                                            : distribution::package_for_range(range);
    }
    return found;
}

} // namespace mcpp::pack
