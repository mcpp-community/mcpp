// Compiler-run paths keep operational access separate from output identity.
export module mcpp.build.schedule.run_paths;

import std;

export namespace mcpp::build::schedule::run_paths {
struct RunsLocation {
    std::filesystem::path canonical, work, root;
};
std::expected<RunsLocation, std::string> locate_runs(const std::filesystem::path& outputDir);
std::filesystem::path plan_runs_root(const RunsLocation& at, const std::filesystem::path& relative);
}

module :private;

import mcpp.home;
import mcpp.toolchain.fingerprint;

namespace mcpp::build::schedule::run_paths {
// Where a configuration's compiler-run state lies:
// `<work>/.mcpp/compiler-runs/<hash of the canonical output directory>/`.
// The runs of an output directory, beside the project's target/, named after
// the directory's canonical spelling.
std::filesystem::path runs_root(const std::filesystem::path& work, const std::filesystem::path& canonical) {
    return work / ".mcpp" / "compiler-runs" / mcpp::toolchain::hash_string(mcpp::home::spelling(canonical));
}

std::expected<RunsLocation, std::string> locate_runs(const std::filesystem::path& outputDir) {
    std::error_code ec;
    const auto spelled = std::filesystem::absolute(outputDir, ec).lexically_normal();
    if (ec) return std::unexpected("cannot identify the compiler-run output directory");
    RunsLocation at;
    at.canonical = std::filesystem::weakly_canonical(spelled, ec);
    if (ec) return std::unexpected("cannot identify the compiler-run output directory");
    // Locate work BEFORE resolving output symlinks: target/<triple> may point
    // at a disposable cache. Locks remain beside target/, independently of
    // clean and MCPP_HOME; the canonical output still identifies the slots.
    const auto target = spelled.parent_path().parent_path();
    // A granted alias can be the only operational route to the workspace.
    // Resolving output identity must not replace that route for state I/O.
    at.work = (target.filename() == "target" ? target.parent_path() : spelled.parent_path()).lexically_normal();
    at.root = runs_root(at.work, at.canonical);
    return at;
}

// The runs of a plan with a directory of its own (design 2026-11-27 §3.7.1),
// apart from the configuration's: named after the plan's directory as the
// configuration's are after its own.
std::filesystem::path plan_runs_root(const RunsLocation& at, const std::filesystem::path& relative) {
    return runs_root(at.work, (at.canonical / relative).lexically_normal());
}

}
