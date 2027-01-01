// mcpp.buildopt.schedule — which scheduling shape this build uses, and why.
//
// ONE TABLE, ONE DECISION. The shape of a module build is a function of the
// compiler family and of the host, and both halves of that answer used to be
// implicit: the BMI-equivalence restat was a POSIX shell fragment inside the
// generated ninja command (so Windows silently had none), and the job count was
// whatever ninja defaulted to. Deriving the same decision in two places is how
// the two halves drifted apart. This module is the only place it is derived.
//
// `decide()` IS PURE. No filesystem, no processes, no environment — a caller
// hands it facts and gets a Decision plus the sentence explaining it, so the
// table is unit-testable without a toolchain and the reason can be printed,
// logged and written into build.ninja unchanged. `requested_switch()` is the
// one impure function here, and it is impure on purpose: the switch has to be
// read somewhere, and two callers each doing env-then-manifest in their own
// order is exactly the duplicate derivation this module exists to prevent.
//
// THE MEASUREMENTS BEHIND THE TABLE (2026-08-13, mcpp building itself: 138
// module interface units, 57k lines, i9-13900K, gcc@16.1.0 / llvm@22.1.8):
//
//   The build is 100% critical path. makespan 79.79 s, critical path 79.73 s,
//   average parallelism 3.94x of 32 hardware threads. `-j8` → `-j32` buys 1.4%;
//   cmake and xmake build the same sources in 94.5 s and 94.6 s. Nothing outside
//   the graph's shape moves it.
//
//   86% of a module interface compile is code generation that no importer reads
//   (`-ftime-report`: opt-and-generate 14.08 s of 16.2 s). So the lever is:
//   unblock importers when the BMI is ready, not when the compiler exits.
//
//   HOW that is done differs per compiler, and the two mechanisms are
//   COMPLEMENTARY — each family supports exactly one:
//
//     clang  TwoPhase       two ORDINARY edges over the same source: one emits
//                           only the BMI, one emits only the object. No process
//                           machinery, portable by construction.
//                           MEASURED (22.1.8, src/build/prepare.cppm):
//                           BMI edge 1.67 s vs 7.35 s for the single edge, and
//                           the object edge is byte-identical to the one the
//                           single edge produced.
//                           The object edge recompiles the SOURCE rather than
//                           reading the BMI back. `-c x.pcm` does work, but only
//                           against clang's *full* BMI, and publishing those to
//                           importers makes clang 22.1.8 miscompile a downstream
//                           TU (see BmiTraits::bmiOnlyFlags). Front-end work is
//                           therefore done twice — measured on the whole
//                           project it still wins at every job count tried:
//                           -j4 56.3 s → 37.6 s, -j8 34.0 s → 25.6 s,
//                           -j32 32.0 s → 18.0 s.
//                           clang CANNOT use DetachCodegen — strace shows it
//                           writes the BMI to the final path with O_TRUNC, so a
//                           reader can observe a half-written file.
//
//     gcc    DetachCodegen  no cheap BMI-only mode exists (`-fmodule-only` costs
//                           99% of a full compile: it skips writing the object,
//                           not the back end), but gcc publishes the BMI with
//                           rename(), so the final path appearing is a sound
//                           signal. BMI ready at ~22%; cold build 80.5 s → 39.2 s.
//
//     msvc   None           unmeasured. `/ifcOnly`'s cost and whether `.ifc` is
//                           published atomically are both unknown, and guessing
//                           either wrong fails silently — a half-read BMI is not
//                           a diagnostic, it is a miscompile.
export module mcpp.buildopt.schedule;

import std;
import mcpp.toolchain.model;
import mcpp.manifest;
import mcpp.buildopt.registry;

export namespace mcpp::buildopt::schedule {

enum class Strategy {
    None,           // one edge per module, importers wait for the compiler to exit
    TwoPhase,       // BMI edge + object edge, both ordinary compiler invocations
    DetachCodegen,  // BMI edge exits at publication; code generation continues
};

constexpr std::string_view to_string(Strategy s) {
    switch (s) {
        case Strategy::TwoPhase:      return "two-phase";
        case Strategy::DetachCodegen: return "detach-codegen";
        case Strategy::None:          break;
    }
    return "none";
}

// The places a job has in the machine's ninja under DetachCodegen (`Decision::placesPerJob`). 6x is empirical: the
// prototype starved at 1x and was saturated well before 6x (measured -j192 against a cap of 32).
inline constexpr int kPlacesPerJob = 6;

struct Decision {
    Strategy strategy = Strategy::None;
    // ALWAYS populated, including for `None`. A scheduler that silently declines
    // to optimise is one nobody can debug: the question "why is my build not
    // using the fast shape?" has to have an answer that ships with the build.
    std::string reason;
    // Real concurrency bound. Under DetachCodegen a compiler stops holding a
    // ninja slot the moment it publishes, so ninja's -j is no longer a bound on
    // how many compilers run — this is (hazard 2 in detach_codegen).
    int compilerCap = 0;
    // The programs the graph runs at once. An edge that only waits for a detached
    // compiler is asked in mcpp's own process and is none of them (mcpp#1184).
    int ninjaJobs = 0;
    // The machine's ninja starts every edge as a program. Under DetachCodegen its
    // slots fill with edges that are merely sleeping, the ready frontier starves,
    // and the schedule degenerates to the baseline — measured, and it is what made
    // the first prototype read as a no-op — so there a job has this many places.
    int placesPerJob = 1;
};

// The one place the switch is READ. `decide` above stays pure — a caller hands
// it facts — but the switch itself has to come from somewhere, and having two
// callers each read env-then-manifest in their own order is precisely the
// duplicate-derivation this module exists to prevent.
//
// Precedence matches every other mcpp switch: environment beats manifest.
//
// ALWAYS returns one of "auto" | "on" | "off". Anything else is a typo, and a
// typo must not quietly become "auto" — that is the rule `resolve_jobs` below
// already follows, and this switch was the one place breaking it. `bmi_schedule
// = "ON"` (or "true", or "yes") used to be accepted, mean OFF, and explain
// itself with "the split schedule is opt-in until verified", which reads as
// "you did not ask for it" to someone who just did.
//
// It was also not merely a no-op: prepare.cppm folds this value into the build
// fingerprint whenever it is not "auto", so a typo picked a DIFFERENT build
// directory — a full rebuild — while changing nothing about the schedule.
// Normalising here fixes both halves, because the fingerprint reads this too.
std::string requested_switch(const manifest::Manifest& m,
                             const std::function<void(std::string_view)>& onInvalid = {});

// The module-edge shape alone, before the generation's compiler cap is applied.
Decision decide_shape(const toolchain::Toolchain& tc, std::string_view requested, int hostJobs,
                      int autoJobs = 0);

} // namespace mcpp::buildopt::schedule

module :private;

import mcpp.invocation;

namespace mcpp::buildopt::schedule {

Decision decide_shape(const toolchain::Toolchain& tc, std::string_view requested, int hostJobs,
                      int autoJobs) {
    Decision d;
    const int cap = hostJobs > 0 ? hostJobs : 0;

    if (requested == "off") {
        d.reason = "disabled by request";
        d.ninjaJobs = cap;
        return d;
    }
    // `auto` is OFF until the split graph has been through CI on every
    // platform. A scheduling change that is wrong is wrong SILENTLY — a missed
    // header dependency does not fail, it just stops rebuilding — so this does
    // not become the default on the strength of one machine. `on` selects it.
    if (requested != "on") {
        d.reason = "auto: the split schedule is opt-in until it has been "
                   "verified on every platform (set bmi_schedule = \"on\")";
        d.ninjaJobs = cap;
        return d;
    }

    switch (tc.compiler) {
        case toolchain::CompilerId::Clang:
            d.strategy = Strategy::TwoPhase;
            d.reason = "clang: a BMI-only invocation costs ~23% of a full "
                       "compile, so importers wait on that instead";
            d.compilerCap = cap;
            // Two ordinary edges: a compiler always holds a ninja slot, so the
            // ordinary job count is still the real bound.
            d.ninjaJobs = cap;
            return d;

        case toolchain::CompilerId::GCC: {
            d.strategy = Strategy::DetachCodegen;
            d.reason = "gcc: publishes the BMI with rename() at ~22% of the "
                       "compile, so importers can start before code generation";
            // The semaphore IS the bound here, so it must exist. Falling back to
            // what this machine would pick keeps the default configuration
            // bounded; `--jobs` still wins when it is given. Only if the caller
            // supplied no fallback either does this end up unbounded, and then
            // the reason says so rather than leaving it to be discovered from a
            // `sched_cap = 0` in a generated file.
            const int effective = cap > 0 ? cap : autoJobs;
            if (effective <= 0)
                d.reason += " — WARNING: no compiler cap could be resolved, so "
                            "concurrency is bounded by nothing; pass --jobs";
            d.compilerCap = effective;
            d.placesPerJob = kPlacesPerJob;   // hazard 2
            // CLAMPED before anything multiplies it, because `--jobs` is only
            // checked for `> 0`: `auto` is bounded by recommended_jobs' ceiling
            // of 64, but an explicit `--jobs 2000000000` reaches here intact and
            // six times it is signed overflow — undefined behaviour, i.e. a
            // negative `-j` handed to ninja is one of the *better* outcomes.
            // 4096 is far above any real machine and far below the overflow.
            constexpr int kMaxCap = 4096;
            d.ninjaJobs = std::clamp(effective, 0, kMaxCap);
            return d;
        }

        case toolchain::CompilerId::MSVC:
            d.reason = "msvc: neither /ifcOnly's cost nor the atomicity of .ifc "
                       "publication has been measured; guessing either wrong is "
                       "silent, so the shape stays conservative";
            d.ninjaJobs = cap;
            return d;

        case toolchain::CompilerId::Unknown:
            break;
    }
    d.reason = "unknown compiler family";
    d.ninjaJobs = cap;
    return d;
}

std::string requested_switch(const manifest::Manifest& m,
                             const std::function<void(std::string_view)>& onInvalid) {
    // The build as the compiler and ninja give it (MCPP_BUILDOPT=off): no shape.
    if (registry::standard_only()) return "off";
    std::string v;
    if (auto e = mcpp::invocation::get("MCPP_BMI_SCHEDULE"))
        v = *e;
    else if (!m.buildConfig.bmiSchedule.empty())
        v = m.buildConfig.bmiSchedule;
    else
        return "auto";

    // Exact match only, no case folding and no synonyms. Accepting "ON" invites
    // the next question ("does it take `true`? `1`? `yes`?"), and every answer
    // is another spelling of a switch whose value is written into build.ninja
    // and compared across runs. One spelling, or a diagnostic.
    if (v == "auto" || v == "on" || v == "off") return v;
    if (onInvalid) onInvalid(v);
    return "auto";
}

}  // namespace mcpp::buildopt::schedule
