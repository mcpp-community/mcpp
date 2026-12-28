// mcpp.build.seal — the seal a platform puts on a linked image (SPEC-013 §4.6).
//
// The build's seal edge runs it, and so does `mcpp pack`: a sealed image
// cannot be stripped afterwards (design 2026-12-25, M17), so a package strips
// the link's own output and seals what is left, by the same steps with the
// same needed images.

export module mcpp.build.seal;

import std;
import mcpp.build.plan;
import mcpp.libs.copy;
import mcpp.platform;
import mcpp.ui;
import mcpplibs.os.process;

export namespace mcpp::build {

struct Seal {
    // The platform's `[platform.link] seal` steps, each program resolved.
    std::vector<std::vector<std::string>> steps;
    // What a step's `{needed}` names for this image, as the plan spells them:
    // a path of this build is relative to the plan's output directory.
    std::vector<std::filesystem::path> needed;

    bool empty() const { return steps.empty(); }
};

// What a unit's LINK edge writes. Under a platform with seal steps the link
// writes beneath `obj/platform/` and a `platform_seal` edge publishes the
// artifact's own name; that edge reads no `$ldflags` and is not a link. One
// function, because the emitter and `check_action_ordering` must name the same
// edge: the guard once took the seal edge for the link and refused every ok
// image whose graph declares a `prepare` action.
std::filesystem::path link_edge_output(const BuildPlan& plan, const LinkUnit& lu);

// The platform's seal steps, each program resolved; none where it states none.
std::vector<std::vector<std::string>> seal_steps(const BuildPlan& plan);

// The seal of `lu`; empty where the platform states none, and for an archive.
Seal seal_of(const BuildPlan& plan, const LinkUnit& lu);

// Every step run on a copy of `linked`, which is published as `artifact` only
// if each step accepted it; `artifact` may be `linked` itself. What a step
// prints is passed on to the standard error.
std::expected<void, std::string> apply_seal(const std::vector<std::vector<std::string>>& steps,
                                            const std::filesystem::path& linked,
                                            const std::filesystem::path& artifact,
                                            std::span<const std::string> needed);

// `linked` at `out`, for a package that strips it and seals what is left, under the name of `published`, the image this
// build sealed from it. AN IMAGE HAS ONE BUILD-ID. A seal may give the image its own (okld names one by the bytes that
// are loaded) and leaves a stripped one the id it has, by which its debug file is found. A package kept the linker's,
// which is over the symbol table as well: clang writes that in another order on another host, and one program had a
// package for each architecture it was built on (the AUR's source package of 2026.12.27.1, 20 bytes of 24 million).
std::expected<void, std::string> copy_unsealed(const std::filesystem::path& linked,
                                               const std::filesystem::path& published,
                                               const std::filesystem::path& out);

} // namespace mcpp::build

module :private;

import mcpp.runtime.elf;

namespace mcpp::build {

namespace {

// Standard output is kept apart from standard error: a step that refuses names
// its reason (`okld check` names the import it refused) on either stream.
bool run_step(const std::vector<std::string>& argv) {
    namespace proc = mcpplibs::os::process;
    proc::spawn_options o;
    o.program = argv.front();
    o.args.assign(argv.begin() + 1, argv.end());
    std::string shown;
    for (auto const& a : argv) shown += (shown.empty() ? "" : " ") + a;
    auto r = proc::run(std::move(o));
    if (!r) {
        mcpp::ui::error(std::format("cannot start {}", shown));
        return false;
    }
    mcpp::ui::block(r->err);
    if (!r->status.success()) {
        mcpp::ui::block(r->out);
        mcpp::ui::error(std::format("`{}` exited {}", shown, r->status.shell_code()));
        return false;
    }
    return true;
}

} // namespace

std::filesystem::path link_edge_output(const BuildPlan& plan, const LinkUnit& lu) {
    if (plan.platform.fields.link.seal.empty() || lu.kind == LinkUnit::StaticLibrary)
        return lu.output;
    auto unsealed = std::filesystem::path("obj/platform") / lu.output.relative_path();
    unsealed += ".unsealed";
    return unsealed;
}

std::vector<std::vector<std::string>> seal_steps(const BuildPlan& plan) {
    auto steps = plan.platform.fields.link.seal;
    for (auto& step : steps)
        if (!step.empty())
            if (auto it = plan.platform.tools.find(step.front()); it != plan.platform.tools.end())
                step.front() = it->second;
    return steps;
}

Seal seal_of(const BuildPlan& plan, const LinkUnit& lu) {
    Seal seal;
    if (lu.kind == LinkUnit::StaticLibrary) return seal;
    seal.steps = seal_steps(plan);
    if (seal.empty()) return seal;
    // The shared libraries of this plan that the unit's link names, then the
    // shared images its packages carry.
    std::set<std::filesystem::path> shared;
    for (auto const& unit : plan.linkUnits)
        if (unit.kind == LinkUnit::SharedLibrary) shared.insert(unit.output);
    auto own = [&](const std::filesystem::path& p) {
        if (shared.contains(p)) seal.needed.push_back(p);
    };
    for (auto const& o : lu.objects) own(o);
    for (auto const& o : lu.implicitInputs) own(o);
    for (auto const& image : lu.linkGroup >= 0
             ? plan.linkGroups[static_cast<std::size_t>(lu.linkGroup)].carriedImages
             : plan.carriedImages)
        seal.needed.push_back(image);
    // The run-time an image uses rather than holds.
    if (auto const& built = plan.builtRuntime; std::ranges::contains(built.sharedBy, lu.kind))
        seal.needed.push_back(built.shared);
    return seal;
}

std::expected<void, std::string> apply_seal(const std::vector<std::vector<std::string>>& steps,
                                            const std::filesystem::path& linked,
                                            const std::filesystem::path& artifact,
                                            std::span<const std::string> needed) {
    auto tmp = artifact;
    tmp += ".tmp";
    if (auto ec = mcpp::libs::copy::file(linked, tmp); ec)
        return std::unexpected(std::format("cannot copy {} to {}: {}", linked.string(),
                                           tmp.string(), ec.message()));
    std::error_code ec;
    for (auto const& step : steps) {
        if (!run_step(mcpp::platform::expand_step(step, tmp.string(), needed))) {
            std::filesystem::remove(tmp, ec);
            return std::unexpected(std::format(
                "{} was not sealed: a step of its platform's [platform.link] seal refused it",
                artifact.filename().string()));
        }
    }
    std::filesystem::rename(tmp, artifact, ec);
    if (ec)
        return std::unexpected(std::format("cannot publish {}: {}", artifact.string(), ec.message()));
    return {};
}

std::expected<void, std::string> copy_unsealed(const std::filesystem::path& linked,
                                               const std::filesystem::path& published,
                                               const std::filesystem::path& out) {
    std::error_code ec;
    std::filesystem::create_directories(out.parent_path(), ec);
    if (ec = mcpp::libs::copy::file(linked, out); ec)
        return std::unexpected(std::format("cannot copy {} to {}: {}", linked.string(), out.string(), ec.message()));
    const auto had = mcpp::runtime::elf::build_id(out), given = mcpp::runtime::elf::build_id(published);
    if (!had || !given || had->bytes.size() != given->bytes.size()) return {};
    std::fstream file(out, std::ios::binary | std::ios::in | std::ios::out);
    file.seekp(static_cast<std::streamoff>(had->at));
    file.write(given->bytes.data(), static_cast<std::streamsize>(given->bytes.size()));
    file.close();
    if (!file) return std::unexpected(std::format("cannot write the build-id of {}", out.string()));
    return {};
}

} // namespace mcpp::build
