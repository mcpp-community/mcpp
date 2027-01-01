// driver.cpp -- prepare_build itself: construct the PrepareState, run the
// phases in order, and return what the last one builds. An early error of any
// phase ends the call with that phase's message.

module mcpp.build.prepare;
import :state;

import mcpp.build.prepare_inputs;

import std;
import mcpp.build.version_floor;
import mcpp.manifest;
import mcpp.source_kind;
// For `resolve_version_match` / `list_installed_versions`: a bare compiler
// family named by the dependency graph resolves to a concrete version through
// exactly the path `mcpp toolchain default <family>` uses.
import mcpp.build.plan;
import mcpp.build.flags;          // compute_flags — the per-role contracts (#418)
import mcpp.build.graph_shape;  // #407: the graph says which mode wrote it
import mcpp.build.build_program;
import mcpp.build.backend;      // BuildOptions for the tool sub-build
import mcpp.build.ninja;        // make_ninja_backend — driving that sub-build
import mcpp.effects;
import mcpp.log;
import mcpp.project;
import mcpp.ui;

namespace mcpp::build {

namespace {
// `thread_local` for the same reason `mcpp::build::refusal`'s sink is
// (refusal.cppm): `prepare_build` recurses for nested host sub-builds on the
// calling thread, and a failure of the INNER call must not leave notes behind
// for an outer call that goes on to succeed. Cleared at the top of every
// `prepare_build` call and on its success path, so only a call that is
// itself failing can leave something here for its caller to take.
thread_local std::vector<PlanNote> g_notesOnFailure;
} // namespace

std::vector<PlanNote> take_notes_on_failure() {
    auto notes = std::move(g_notesOnFailure);
    g_notesOnFailure.clear();
    return notes;
}

namespace {
// `--strict` refuses a deprecated reading the build can edit (docs/51
// §Deprecations): each was warned about where it was read, and is refused
// here, after the phase that reads it, naming every use.
std::expected<void, std::string> refuse_deprecated_readings_under_strict(const PrepareState& state) {
    if (!state.overrides.strict) return {};
    std::string uses;
    for (auto const& u : mcpp::pm::compat::recorded_uses()) {
        if (!u.warned) continue;
        auto const* d = mcpp::pm::compat::find_deprecation(u.id);
        uses += std::format("\n       {}: {} ({}; write {})", u.where, u.detail, u.id,
                            !u.instead.empty() ? u.instead
                            : d ? std::string(d->canonical) : std::string("the canonical spelling"));
    }
    if (uses.empty()) return {};
    return std::unexpected("--strict refuses the deprecated readings this build uses:" + uses);
}

std::expected<BuildContext, std::string>
prepare_build_pass(bool print_fingerprint,
                   bool includeDevDeps,
                   std::vector<mcpp::manifest::Target> extraTargets,
                   BuildOverrides overrides);

// A series is a handful of releases; a bound keeps a pass that refuses every
// release it is given from restarting without end.
constexpr std::size_t kMaxSeriesSkips = 32;
} // namespace

// TWO PASSES WHEN THE BUILD PROGRAM STATES THE TOOLCHAIN (mcpp#755).
//
// `[toolchain] <key> = { configure = "build.mcpp" }` hands the choice of the
// build toolchain to the root build program. The program needs its host
// modules, and they come from the dependency graph; the graph's resolution
// needs the toolchain (`cfg(compiler = ...)`, `requires`). So the first pass
// prepares with the bootstrap toolchain as far as the host modules, runs the
// program's toolchain phase, and stops; the second prepares with the stated
// toolchain from the start, the bootstrap compiling and running the build
// programs. The first pass narrates nothing: everything it would say, the
// second says about the build that happens.
std::expected<BuildContext, std::string>
prepare_build(bool print_fingerprint,
              bool includeDevDeps,
              std::vector<mcpp::manifest::Target> extraTargets,
              BuildOverrides overrides) {
    // A run that plans writes the global cache (its declared effects say so),
    // including the answers a compiler probe and the provider's handshake keep.
    mcpp::effects::note_writes_global_cache();
    // A restart a pass asks is answered by this call or by none: one left for
    // a later call (a refused pass that stated the toolchain, a sub-build's)
    // read as that call's own skipped a release its build never took.
    struct Unanswered {
        ~Unanswered() {
            (void)take_toolchain_restart();
            (void)take_platform_restart();
            (void)take_platform_series_restart();
            (void)take_target_restart();
        }
    } unanswered;
    // The pass that states the toolchain takes a platform series below a
    // release its version group refused, as the first pass does; the other
    // restarts are the first pass's to ask.
    if (!overrides.toolchain_statement.empty()) {
        auto pass = prepare_build_pass(print_fingerprint, includeDevDeps, extraTargets, overrides);
        auto skip = take_platform_series_restart();
        if (pass || !skip || overrides.platform_series_skipped.size() >= kMaxSeriesSkips) return pass;
        overrides.platform_series_skipped.push_back(std::move(*skip));
        overrides.platform_root.clear();
        return prepare_build(print_fingerprint, includeDevDeps, std::move(extraTargets),
                             std::move(overrides));
    }
    auto first = prepare_build_pass(print_fingerprint, includeDevDeps, extraTargets, overrides);
    if (first) {
        (void)take_toolchain_restart();
        (void)take_platform_restart();
        (void)take_platform_series_restart();
        (void)take_target_restart();
        return first;
    }
    // A RELEASE OF A PLATFORM SERIES WHOSE VERSION GROUP THE BUILD DOES NOT
    // ADMIT (design 2026-11-19 §21 A5): the series is taken below it. The
    // package a pass fetched for it is not the platform the next one reads.
    if (auto skip = take_platform_series_restart();
        skip && overrides.platform_series_skipped.size() < kMaxSeriesSkips) {
        overrides.platform_series_skipped.push_back(std::move(*skip));
        overrides.platform_root.clear();
        return prepare_build(print_fingerprint, includeDevDeps, std::move(extraTargets),
                             std::move(overrides));
    }
    if (auto identity = take_target_restart(); identity && !overrides.target_request) {
        overrides.target_request = overrides.target_triple;
        overrides.target_triple = std::move(*identity);
        return prepare_build(print_fingerprint, includeDevDeps, std::move(extraTargets),
                             std::move(overrides));
    }
    // A platform that states a target base, fetched by this pass: the next
    // reads its `[platform]` before the base is decided (SPEC-013 §7).
    if (auto root = take_platform_restart(); root && overrides.platform_root.empty()) {
        overrides.platform_root = std::move(*root);
        return prepare_build(print_fingerprint, includeDevDeps, std::move(extraTargets),
                             std::move(overrides));
    }
    auto restart = take_toolchain_restart();
    if (!restart) return first;
    overrides.toolchain_statement = std::move(restart->first);
    overrides.bootstrap_spec      = std::move(restart->second);
    return prepare_build(print_fingerprint, includeDevDeps, std::move(extraTargets), std::move(overrides));
}

namespace {
// A BUILD PROGRAMS' GRAPH IS SELF-DESCRIBING (mcpp#797). The engine writes
// `.mcpp-build-programs` beside the graph's workspace manifest: the toolchain,
// the profile and the version pins its sub-build was given. A command run in
// that directory reads them, so `mcpp build` there reproduces the compile of
// the build programs exactly, as the build's own error message says it does.
void read_build_programs_marker(BuildOverrides& ov) {
    namespace fs = std::filesystem;
    std::error_code ec;
    auto root = ov.project_root;
    if (root.empty())
        if (auto r = mcpp::project::find_manifest_root(fs::current_path(ec))) root = *r;
    if (root.empty()) return;
    std::ifstream in(root / ".mcpp-build-programs");
    if (!in) return;
    ov.build_program_graph = true;
    ov.host_target = true;
    std::string line;
    while (std::getline(in, line)) {
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        const auto key = line.substr(0, eq), value = line.substr(eq + 1);
        if (key == "toolchain" && ov.toolchain.empty()) ov.toolchain = value;
        // A host graph with a platform (SPEC-013 §6): the programs are built
        // for its target, by its choice.
        else if (key == "platform" && ov.platform_choice.empty()) ov.platform_choice = value;
        else if (key == "target" && ov.target_triple.empty()) {
            ov.target_triple = value;
            ov.host_target = false;
        }
        else if (key == "programs" && value == "platform") ov.programs_under_platform = true;
        else if (key == "profile" && ov.profile.empty()) ov.profile = value;
        else if (key == "index-store" && ov.project_index_root.empty()) ov.project_index_root = value;
        else if (key == "pin")
            if (auto p = value.find('='); p != std::string::npos)
                ov.resolution_pins.try_emplace(value.substr(0, p), value.substr(p + 1));
    }
}

std::expected<BuildContext, std::string>
prepare_build_pass(bool print_fingerprint,
                   bool includeDevDeps,
                   std::vector<mcpp::manifest::Target> extraTargets,
                   BuildOverrides overrides) {
    read_build_programs_marker(overrides);
    // ON THE HEAP. The state is over 100 KiB, and a prepare nests: a host
    // tool's sub-build, then its build programs' graph, each its own prepare.
    // Three of them on a Windows main thread's 1 MiB stack overflowed it
    // (measured: openkal-platform's tests on windows-2022 ended with exit 127
    // and no word, in the host graph of `okld`'s build).
    auto statePtr = std::make_unique<PrepareState>(print_fingerprint, includeDevDeps,
                                                   std::move(extraTargets), std::move(overrides));
    PrepareState& state = *statePtr;
    pending_flag_words_notes().clear();
    g_notesOnFailure.clear();

    // Every early return below carries `state.planNotes` as they stood at the
    // failing phase, so a caller whose only handle on the failure is
    // `.error()` (a plain string) can still read what an earlier phase
    // recorded — see `take_notes_on_failure`'s declaration in prepare.cppm.
    auto fail = [&](std::string message) -> std::unexpected<std::string> {
        g_notesOnFailure = state.planNotes;
        return std::unexpected(std::move(message));
    };

    // WHERE PLANNING'S TIME GOES: each phase states its duration under
    // `build/stage` in the log file, which --verbose or MCPP_LOG_LEVEL=info
    // enables. Planning had no such record, and a planned edit of one source
    // spent 3.05 s before ninja that could only be attributed from gaps
    // between unrelated log lines (.agents/docs/
    // 2026-09-30-build-wall-time-progress-count-and-hang-plan.md, W9). The
    // file and not the terminal: thirty lines a build are a record to read
    // afterwards, not output, and their words would reach every check that
    // reads what a verbose build says.
    auto timed = [&](std::string_view phase, auto&& run) {
        if (!mcpp::log::is_enabled(mcpp::log::Level::info)) return run();
        const auto t0 = std::chrono::steady_clock::now();
        auto r = run();
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t0).count();
        mcpp::log::info("build/stage", std::format("plan {}: {}ms", phase, ms));
        return r;
    };

    if (auto r = timed("manifest", [&] { return phase0_manifest_and_workspace(state); }); !r)
        return fail(r.error());
    if (auto r = check_engine_floors(state, /*rootOnly=*/true); !r) return fail(r.error());
    if (auto r = timed("toolchain request", [&] { return phase1_toolchain_spec_and_axes(state); }); !r)
        return fail(r.error());
    // The first pass of a toolchain phase says nothing (see prepare_build).
    struct QuietPass {
        bool active = false, prev = false;
        ~QuietPass() { if (active) mcpp::ui::set_quiet(prev); }
    } quietPass;
    if (state.toolchainConfigure && state.overrides.toolchain_statement.empty()) {
        quietPass.active = true;
        quietPass.prev   = mcpp::ui::is_quiet();
        mcpp::ui::set_quiet(true);
    }
    if (auto r = timed("toolchain resolver", [&] { return phase2_define_toolchain_resolver(state); }); !r)
        return fail(r.error());
    if (auto r = timed("xlings", [&] { return phase3_xlings_before_graph(state); }); !r)
        return fail(r.error());
    if (auto r = timed("graph load", [&] { return phase4a_graph_load(state); }); !r)
        return fail(r.error());
    if (auto r = timed("graph", [&] { return phase4b_graph_worklist(state); }); !r)
        return fail(r.error());
    if (auto r = check_engine_floors(state, /*rootOnly=*/false); !r) return fail(r.error());
    if (auto r = refuse_deprecated_readings_under_strict(state); !r) return fail(r.error());
    if (auto r = timed("toolchain", [&] { return phase5_toolchain_after_graph(state); }); !r)
        return fail(r.error());
    if (auto r = timed("prebuilt", [&] { return phase5b_prebuilt(state); }); !r)
        return fail(r.error());
    if (auto r = timed("features and host tools", [&] { return phase6_features_and_host_tools(state); }); !r)
        return fail(r.error());
    if (auto r = timed("target side", [&] { return phase9_target_side(state); }); !r)
        return fail(r.error());
    if (auto r = timed("scan", [&] { return phase11_scan(state); }); !r)
        return fail(r.error());
    if (auto r = refuse_deprecated_readings_under_strict(state); !r) return fail(r.error());

    g_notesOnFailure.clear();
    return timed("finish", [&] { return phase13_finish(state); });
}
} // namespace


std::expected<std::vector<mcpp::modgraph::PackageRoot>, std::string>
resolve_graph(bool includeDevDeps, BuildOverrides overrides) {
    read_build_programs_marker(overrides);
    // The overrides as asked: the phases below fill some in (the target row,
    // a workspace's `--features`), and a pass taken again starts from these.
    const auto requested = overrides;
    auto statePtr = std::make_unique<PrepareState>(/*print_fingerprint=*/false, includeDevDeps,
                                                   std::vector<mcpp::manifest::Target>{}, std::move(overrides));
    PrepareState& state = *statePtr;
    // A restart a phase asks of `prepare_build` (a toolchain, platform or
    // target statement) belongs to a build; the graph is read as it stands.
    struct NoRestart {
        ~NoRestart() {
            (void)take_toolchain_restart();
            (void)take_platform_restart();
            (void)take_platform_series_restart();
            (void)take_target_restart();
        }
    } noRestart;
    if (auto r = phase0_manifest_and_workspace(state); !r) return std::unexpected(r.error());
    if (auto r = check_engine_floors(state, /*rootOnly=*/true); !r) return std::unexpected(r.error());
    if (auto r = phase1_toolchain_spec_and_axes(state); !r) return std::unexpected(r.error());
    if (auto r = phase2_define_toolchain_resolver(state); !r) return std::unexpected(r.error());
    if (auto r = phase3_xlings_before_graph(state); !r) return std::unexpected(r.error());
    if (auto r = phase4a_graph_load(state); !r) return std::unexpected(r.error());
    if (auto r = phase4b_graph_worklist(state); !r) {
        // The graph a build would plan: a platform series below the releases
        // the build cannot use (§21 A5), as `prepare_build` takes it.
        if (auto skip = take_platform_series_restart();
            skip && requested.platform_series_skipped.size() < kMaxSeriesSkips) {
            auto again = requested;
            again.platform_series_skipped.push_back(std::move(*skip));
            again.platform_root.clear();
            return resolve_graph(includeDevDeps, std::move(again));
        }
        return std::unexpected(r.error());
    }
    if (auto r = check_engine_floors(state, /*rootOnly=*/false); !r) return std::unexpected(r.error());
    return std::move(state.packages);
}

} // namespace mcpp::build
