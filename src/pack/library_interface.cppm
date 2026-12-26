// mcpp.pack.library_interface — the interface of a library's images, made while the library is
// packed (SPEC-014 §6.1).
//
// The platform of an image's target names the program that writes it (`[platform] interface`). It is
// asked once for the package, with every leg whose images it can serve, over the package as it lies in
// the stage. What it answers for the library's side is built like any project that uses the package.

export module mcpp.pack.library_interface;

import std;
import mcpp.build.prepare;
import mcpp.pack.library;

export namespace mcpp::pack {

// What the link of library target `name` wrote, as a leg of a package takes it from the plan: the
// artifact with its companions and its seal, and the tools of the leg's toolchain. Never searched for:
// a build directory keeps what earlier configurations wrote. nullopt: the plan links no such library.
std::optional<LibraryLeg> linked_leg(mcpp::build::BuildContext& ctx, std::string_view name, std::string_view triple);

// Whether programs of a system can be given an interface to a library of this target: the platform
// names a program for it, and the target's run-time has a form that a process holds once.
bool serves_systems(const mcpp::build::BuildContext& ctx);

// A shared leg of the package, and how its build was asked for.
struct ImageLeg {
    mcpp::build::BuildContext*  ctx = nullptr;   // the package is its project
    mcpp::build::BuildOverrides overrides;
    std::string                 toolchain;       // stated for the command (`--toolchain`), empty otherwise
};

struct LibraryInterfaceInputs {
    std::map<std::size_t, ImageLeg>                  images;       // by the leg's index in the plan
    std::vector<std::pair<std::string, std::string>> modules;      // a module of the interface and its unit
    std::filesystem::path                            projectRoot;  // of the project the command packs
    std::filesystem::path                            scratch;
    std::function<int(mcpp::build::BuildContext&)>   build;
};

// The interface, or why it cannot be made. A package that states nothing of one
// (`[package.metadata.interface]`) has not asked for it: that is said, and it has none.
// One that has no header and no module has nothing to make an interface of, a plugin
// for one, which a program opens; nothing is said of it.
std::expected<std::optional<LibraryPackPlan::Interface>, std::string>
make_library_interface(const LibraryPackPlan& plan, const LibraryInterfaceInputs& in);

} // namespace mcpp::pack

module :private;

import mcpp.build.compile_commands;
import mcpp.build.flags;
import mcpp.build.plan;
import mcpp.build.seal;
import mcpp.diag;
import mcpp.invocation;
import mcpp.libs.toml;
import mcpp.manifest;
import mcpp.modgraph.glob;
import mcpp.pack.image_interface;
import mcpp.pack.manifest_emit;
import mcpp.pack.strip;
import mcpp.toolchain.dialect;
import mcpp.toolchain.registry;
import mcpp.toolchain.triple;
import mcpp.ui;

namespace mcpp::pack {

namespace {

namespace fs = std::filesystem;
using mcpp::libs::toml::escape_string;

// The headers a consumer can name, below the stage's public directories.
std::vector<std::string> public_headers(const fs::path& root, const std::vector<std::string>& dirs) {
    static const std::array<fs::path, 5> kHeaders{ ".h", ".hh", ".hpp", ".hxx", ".h++" };
    std::set<std::string> out;
    std::error_code ec;
    for (auto const& dir : dirs)
        for (auto const& entry : fs::recursive_directory_iterator(root / dir, ec))
            if (entry.is_regular_file() && std::ranges::contains(kHeaders, entry.path().extension()))
                if (auto name = mcpp::modgraph::try_narrow(entry.path().lexically_relative(root / dir)))
                    out.insert(*name);
    return {out.begin(), out.end()};
}

// The stage's directories of public headers, in the order a consumer searches them.
std::vector<std::string> header_directories(const fs::path& root) {
    std::vector<std::string> out;
    std::error_code ec;
    for (std::string_view name : {"include", "include-after"})
        for (int i = 1; fs::is_directory(root / (i == 1 ? std::string(name) : std::format("{}-{}", name, i)), ec); ++i)
            out.push_back(i == 1 ? std::string(name) : std::format("{}-{}", name, i));
    return out;
}

std::vector<std::string> macros_of(const LibraryPackPlan& plan, std::size_t leg) {
    std::vector<std::string> out;
    for (auto const& [name, def] : plan.defines[leg]) {
        auto const& value = def.defaultValue;
        if (value.undefined) continue;
        out.push_back(value.integer ? std::format("{}={}{}", name, value.integerValue, def.suffix)
                                    : std::format("{}={}", name, value.text));
    }
    return out;
}

// What the package states of its interface for the platform whose program makes it: the table
// `interface` of its metadata, as it stands; text that is no JSON is refused with the request.
std::string settings_of(const mcpp::manifest::Manifest& m) {
    const auto at = m.packageMetadata.find("interface");
    return at != m.packageMetadata.end() ? at->second : std::string{};
}

std::string package_relative(const LibraryLeg& leg) {
    return std::format("{}/{}", leg.files(), leg.artifact.filename().string());
}

// The library's side of the interface, as a library of a graph that names the package: built for each
// of its targets under what the package's own project states of toolchains and platforms.
std::expected<mcpp::build::legs::Spec, std::string>
side_project(const LibraryPackPlan& plan, const LibraryInterfaceInputs& in, const ImageInterface& made,
             const ImageLeg& leg) {
    std::string sources, words;
    for (auto const& s : made.librarySources)
        sources += (sources.empty() ? "" : ", ") + escape_string(s.lexically_relative(in.scratch).generic_string());
    for (auto const& w : made.libraryCxxflags) words += (words.empty() ? "" : ", ") + escape_string(w);
    const auto text = std::format(
        "[package]\nname = {0}\nversion = {1}\n\n[targets.{0}]\nkind = \"lib\"\n\n"
        "[build]\nsources = [{2}]\ncxxflags = [{3}]\n\n[dependencies]\n{4} = {{ path = {5}, version = {1} }}\n",
        escape_string(made.libraryName), escape_string(plan.packageVersion), sources, words,
        dependency_key(package_identity(plan.namespace_, plan.packageName)),
        escape_string(plan.stagingRoot.generic_string()));
    auto m = mcpp::manifest::parse_string(text, in.scratch / "mcpp.toml");
    if (!m) return std::unexpected(m.error().format());
    auto const& project = leg.ctx->manifest;
    m->cppStandard       = project.cppStandard;
    m->toolchain         = project.toolchain;
    m->targetOverrides   = project.targetOverrides;
    m->platformOverrides = project.platformOverrides;
    m->hostPlatform      = project.hostPlatform;
    m->profiles          = project.profiles;
    m->indices           = project.indices;
    // A local index is named relative to the project.
    for (auto& [_, index] : m->indices)
        if (index.is_local() && index.path.is_relative())
            index.path = (in.projectRoot / index.path).lexically_normal();

    mcpp::build::legs::Spec spec;
    spec.overrides = leg.overrides;
    auto& ov = spec.overrides;
    ov.project_root       = in.scratch;
    ov.work_dir.clear();
    ov.preloaded_manifest = std::make_shared<const mcpp::manifest::Manifest>(std::move(*m));
    ov.project_index_root = in.projectRoot;
    ov.package_filter.clear();
    ov.workspace_members.clear();
    ov.features.clear();
    ov.shared_target = made.libraryName;
    ov.index_package = false;
    return spec;
}

std::expected<LibraryPackPlan::Interface, std::string>
made_interface(const LibraryPackPlan& plan, const LibraryInterfaceInputs& in, const std::string& settings);

} // namespace

std::optional<LibraryLeg> linked_leg(mcpp::build::BuildContext& ctx, std::string_view name, std::string_view triple) {
    auto const& units = ctx.plan.linkUnits;
    const auto lu = std::ranges::find_if(units, [&](auto const& u) {
        return u.targetName == name && (u.kind == mcpp::build::LinkUnit::StaticLibrary
                                        || u.kind == mcpp::build::LinkUnit::SharedLibrary);
    });
    if (lu == units.end()) return std::nullopt;
    const bool shared = lu->kind == mcpp::build::LinkUnit::SharedLibrary;
    auto const& dialect = mcpp::toolchain::dialect_for(ctx.tc);
    LibraryLeg leg{
        .triple      = std::string(triple),
        .artifact    = ctx.outputDir / lu->output,
        .archiveTool = shared ? fs::path{} : mcpp::toolchain::archive_tool(ctx.tc),
        .buildKey    = ctx.fp.hex,
        .linkName    = lu->libraryWord,
        .removeArg   = std::string(dialect.archiveRemoveArg),
        .removeArchiveFirst = dialect.archiveRemoveTakesArchiveFirst,
        .soname      = lu->soname,
        .shared      = shared,
        // Whether stripping applies is a question about the leg's target, and
        // its tools are its own toolchain's (mcpp.pack.strip).
        .stripTools  = StripTools{
            .strip   = mcpp::toolchain::binutils_tool(ctx.tc, "strip"),
            .objcopy = mcpp::toolchain::binutils_tool(ctx.tc, "objcopy"),
            .inBandDebugInfo = debug_info_is_in_band(triple),
        },
        .cxxStdlib   = ctx.tc.stdlibId,
        .cxx         = mcpp::build::link_unit_holds_cxx(ctx.plan, *lu),
    };
    if (!lu->importLibrary.empty()) leg.importLibrary = ctx.outputDir / lu->importLibrary;
    if (auto seal = mcpp::build::seal_of(ctx.plan, *lu); !seal.empty()) {
        std::vector<std::string> needed;
        for (auto const& p : seal.needed) needed.push_back((ctx.outputDir / p).lexically_normal().string());
        leg.unsealed = ctx.outputDir / mcpp::build::link_edge_output(ctx.plan, *lu);
        leg.seal = [steps = std::move(seal.steps), needed = std::move(needed)](const fs::path& artifact) {
            return mcpp::build::apply_seal(steps, artifact, artifact, needed);
        };
    }
    return leg;
}

bool serves_systems(const mcpp::build::BuildContext& ctx) {
    return ctx.plan.platform.fields.interfaceProgram.set && !ctx.plan.builtRuntime.shared.empty();
}

std::expected<std::optional<LibraryPackPlan::Interface>, std::string>
make_library_interface(const LibraryPackPlan& plan, const LibraryInterfaceInputs& in) {
    const auto settings = settings_of(in.images.begin()->second.ctx->manifest);
    if (settings.empty() && in.modules.empty()
        && public_headers(plan.stagingRoot, header_directories(plan.stagingRoot)).empty())
        return std::nullopt;
    auto made = made_interface(plan, in, settings);
    if (made) return std::move(*made);
    if (!settings.empty()) return std::unexpected(made.error());
    std::error_code ec;
    fs::remove_all(plan.stagingRoot / kInterfaceDirectory, ec);
    mcpp::diag::degraded("pack/interface", made.error(),
        "the package has no interface to its images: programs of the images' target use it, those of Linux, macOS "
        "and Windows do not",
        "[package.metadata.interface] headers = [...] states the headers a program includes, where they are not all of "
        "the package's; an index entry writes `metadata` in the block of the images' platform");
    return std::nullopt;
}

namespace {

std::expected<LibraryPackPlan::Interface, std::string>
made_interface(const LibraryPackPlan& plan, const LibraryInterfaceInputs& in, const std::string& settings) {
    auto const& first = *in.images.begin()->second.ctx;
    InterfaceRequest request{
        .package     = package_identity(plan.namespace_, plan.packageName),
        .version     = plan.packageVersion,
        .sourceRoot  = plan.projectRoot,
        .root        = plan.stagingRoot,
        .includeDirs = header_directories(plan.stagingRoot),
        .modules     = in.modules,
        .defines     = macros_of(plan, in.images.begin()->first),
        .standard    = first.manifest.cppStandard.canonical,
        .settings    = settings,
    };
    request.headers = public_headers(plan.stagingRoot, request.includeDirs);
    for (auto const& [index, image] : in.images) {
        auto const& leg = plan.legs[index];
        auto const t = mcpp::toolchain::triple::parse(leg.triple);
        auto compile = mcpp::build::user_compile(image.ctx->plan, mcpp::build::compute_flags(image.ctx->plan),
                                                 mcpp::build::qualified_package_name(image.ctx->manifest),
                                                 image.ctx->projectRoot);
        request.legs.push_back({
            .dir = leg.dir, .triple = leg.triple, .arch = t ? t->arch : std::string{},
            .image = fs::path(package_relative(leg)).lexically_relative("lib/" + leg.dir).generic_string(),
            .compiler = std::move(compile.compiler), .words = std::move(compile.words),
        });
    }
    // The libraries of the systems' own legs: a function none of them has either is no absence.
    for (auto const& leg : plan.legs)
        if (auto t = mcpp::toolchain::triple::parse(leg.triple); t && !t->loader_supplies_os())
            request.native.push_back(package_relative(leg));

    auto argv = first.plan.platform.fields.interfaceProgram.value;
    if (auto tool = first.plan.platform.tools.find(argv.front()); tool != first.plan.platform.tools.end())
        argv.front() = tool->second;
    mcpp::ui::status("Generating", std::format("the interface of {}'s images for native programs", request.package));
    auto made = make_image_interface(request, argv, in.scratch);
    if (!made) return std::unexpected(std::format("the interface of {}'s images: {}", request.package, made.error()));

    LibraryPackPlan::Interface out{ .made = std::move(*made) };
    std::string systems;
    for (auto const& s : out.made.stated.completeOn) systems += (systems.empty() ? "" : ", ") + s;
    if (!systems.empty()) mcpp::ui::status("Native", std::format("complete on {}", systems));
    for (auto const& line : interface_report(out.made)) mcpp::ui::status("Native", line);
    if (out.made.libraryName.empty()) return out;

    // ── the library's side ────────────────────────────────────────────
    for (auto const& [index, image] : in.images) {
        auto spec = side_project(plan, in, out.made, image);
        if (!spec) return std::unexpected(spec.error());
        std::optional<mcpp::invocation::ScopedEnv> stated;
        if (!image.toolchain.empty()) stated.emplace("MCPP_TOOLCHAIN", image.toolchain);
        auto group = mcpp::build::legs::plan({std::move(*spec)});
        if (!group) return std::unexpected(group.error());
        auto& ctx = group->legs.front().ctx;
        if (in.build(ctx) != 0) return std::unexpected(std::format("{} does not build", out.made.libraryName));
        auto const& library = plan.legs[index];
        auto side = linked_leg(ctx, out.made.libraryName, library.triple);
        if (!side) return std::unexpected(std::format("{} gave no library", out.made.libraryName));
        side->dir = library.dir;
        side->beside = library.beside;
        out.library.push_back(std::move(*side));
    }
    return out;
}

} // namespace

} // namespace mcpp::pack
