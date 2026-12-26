// mcpp.pack.subject — the package `mcpp pack --from <package>@<version>` writes.
//
// The package is resolved as a consumer resolves it: a project of one
// dependency, with the indices of the project the command runs in. What the
// pack then builds is that package's own directory with its own manifest --- the
// one it carries, or the one its descriptor states --- so the result is the one
// `mcpp pack` gives its author. Nothing is written into the package's directory.

export module mcpp.pack.subject;

import std;
export import mcpp.pack;
import mcpp.build.prepare;

export namespace mcpp::pack {

// `spec` is `[<namespace>.]<name>@<version>`. An index describes a package for each system, so it is
// resolved for a target: a triple, or empty for this machine's.
std::expected<PackSubject, std::string> resolve_pack_subject(std::string_view spec, std::string_view target = {});

// The overrides of a build of `subject` for the target `ov` states: its own
// directory and manifest, as the index describes it for that target, writing
// below the project's `target/`, with the project's indices and the payloads
// already installed for them.
std::expected<void, std::string> apply_subject(const PackSubject& subject, mcpp::build::BuildOverrides& ov);

} // namespace mcpp::pack

module :private;

import mcpp.config;
import mcpp.fetcher.progress;
import mcpp.manifest;
import mcpp.pm.dep_spec;
import mcpp.pm.dependency_selector;
import mcpp.pm.index_spec;
import mcpp.project;

namespace mcpp::pack {

std::expected<PackSubject, std::string> resolve_pack_subject(std::string_view spec, std::string_view target) {
    const auto at = spec.find('@');
    const auto name = spec.substr(0, at);
    const auto version = at == std::string_view::npos ? std::string_view{} : spec.substr(at + 1);
    auto selector = mcpp::pm::parse_package_selector(name);
    if (!selector) return std::unexpected(selector.error().message);
    const auto wanted = mcpp::pm::normalize_package_selector(*selector);
    const auto canonical = mcpp::pm::format_package_selector(wanted);
    if (version.empty() || version.find_first_of("@\"\\ \t\r\n") != std::string_view::npos)
        return std::unexpected(std::format("--from takes <package>@<version>, and '{}' states no version\n"
                                           "  use: --from {}@<version>", spec, canonical));

    // The plan below describes, and one that describes makes no home. What it is for is a build, which does,
    // and this is the first thing asked of a home that is new.
    if (auto home = mcpp::config::load_or_init(false, mcpp::fetcher::make_bootstrap_progress_callback()); !home)
        return std::unexpected(home.error().message);

    auto root = mcpp::project::find_manifest_root(std::filesystem::current_path());
    const auto base = root.value_or(std::filesystem::current_path());
    auto consumer = mcpp::manifest::parse_string(
        std::format("[package]\nname = \"mcpp-pack-from\"\nversion = \"0.0.0\"\n\n"
                    "[targets.mcpp-pack-from]\nkind = \"bin\"\nmain = \"resolve.c\"\n\n[build]\nsources = []\n\n"
                    "[dependencies]\n{} = \"={}\"\n",
                    canonical, version),
        base / "mcpp.toml");
    if (!consumer) return std::unexpected(consumer.error().format());
    std::map<std::string, mcpp::pm::IndexSpec> indices;
    if (root) {
        auto project = mcpp::project::load_effective_manifest(*root);
        if (!project) return std::unexpected(project.error());
        indices = project->manifest.indices;
        // A local index is named relative to the project, and the builds below
        // are rooted elsewhere.
        for (auto& [_, index] : indices)
            if (index.is_local() && index.path.is_relative()) index.path = (base / index.path).lexically_normal();
    }
    consumer->indices = indices;

    const auto directory = base / "target" / "pack-from" / std::format("{}-{}", canonical, version);
    // A directory of its own, so that no source of the project is read; a
    // project has one source at least, which a plan that describes never compiles.
    std::error_code ec;
    std::filesystem::create_directories(directory / "resolve", ec);
    if (ec || !(std::ofstream(directory / "resolve" / "resolve.c") << "typedef int mcpp_pack_from;\n"))
        return std::unexpected(std::format("cannot write below {}", (directory / "resolve").string()));
    mcpp::build::BuildOverrides ov;
    ov.project_root       = directory / "resolve";
    ov.project_index_root = base;
    ov.preloaded_manifest = std::make_shared<const mcpp::manifest::Manifest>(std::move(*consumer));
    ov.intent             = mcpp::build::PrepareIntent::Describe;
    ov.target_triple      = target;
    ov.subject_namespace  = wanted.namespace_;
    ov.subject_name       = wanted.shortName;
    auto ctx = mcpp::build::prepare_build(/*print_fingerprint=*/false, /*includeDevDeps=*/false, {}, ov);
    if (!ctx) return std::unexpected(ctx.error());
    if (!ctx->subject)
        return std::unexpected(std::format("--from {}: the resolved graph holds no such package of an index", spec));

    // The indices the package's own dependencies may name are the project's too.
    auto manifest = std::make_shared<mcpp::manifest::Manifest>(*ctx->subject->manifest);
    for (auto const& [ns, index] : indices) manifest->indices.try_emplace(ns, index);
    return PackSubject{
        .root      = ctx->subject->root,
        .base      = base,
        .workDir   = directory,
        .manifest  = std::move(manifest),
        .source    = std::format("{}@{}", canonical, ctx->subject->version),
        .sha256    = ctx->subject->sha256,
        .target    = std::string(target),
    };
}

std::expected<void, std::string> apply_subject(const PackSubject& subject, mcpp::build::BuildOverrides& ov) {
    auto manifest = subject.manifest;
    if (ov.target_triple != subject.target) {
        auto there = resolve_pack_subject(subject.source, ov.target_triple);
        if (!there) return std::unexpected(there.error());
        manifest = there->manifest;
    }
    ov.project_root       = subject.root;
    ov.work_dir           = subject.workDir;
    ov.preloaded_manifest = std::move(manifest);
    ov.project_index_root = subject.base;
    ov.index_package      = true;
    return {};
}

} // namespace mcpp::pack
