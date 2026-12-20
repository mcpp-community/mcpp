import mcpplibs.mtest;
// mcpp.build.capacity::recommended_jobs — the `--jobs auto` formula.
//
// Asserted against SYNTHETIC capacities, not the machine running the test: a
// test that asked the host how many cores it has would assert nothing (it would
// just restate the answer) and would produce a different verdict on every CI
// runner.

import mcpp.build.capacity;

using namespace mcpplibs::mtest;

using mcpp::build::capacity::HostCapacity;
using mcpp::build::capacity::recommended_jobs;

namespace {
constexpr unsigned long long GiB = 1024ull * 1024 * 1024;
}

// A homogeneous machine with ample RAM should use its logical CPUs: SMT siblings
// still contribute, just less than a full core.
UTest homogeneous_and_ample_memory_uses_logical_cores{"RecommendedJobs/HomogeneousAndAmpleMemoryUsesLogicalCores", [] {
    HostCapacity cap{.logicalCores = 16, .physicalCores = 8, .heterogeneous = false,
                     .totalBytes = 64 * GiB, .availableBytes = 60 * GiB};
    expect(eq(recommended_jobs(cap), 16));
}};

// The case that motivated the whole function: 32 "cores" on a 13900K are 8
// P-cores + 16 E-cores, and treating them as 32 equal workers overestimates
// usable parallelism by more than 2x.
UTest heterogeneous_falls_back_to_physical_cores{"RecommendedJobs/HeterogeneousFallsBackToPhysicalCores", [] {
    HostCapacity cap{.logicalCores = 32, .physicalCores = 24, .heterogeneous = true,
                     .totalBytes = 64 * GiB, .availableBytes = 60 * GiB};
    expect(eq(recommended_jobs(cap), 24));
}};

// The dangerous shape: many cores, little RAM. ninja's default here would be 66
// concurrent compiles against ~0.75 GB each and the machine would swap.
UTest memory_bound_machine_is_capped_by_ram{"RecommendedJobs/MemoryBoundMachineIsCappedByRam", [] {
    HostCapacity cap{.logicalCores = 64, .physicalCores = 64, .heterogeneous = false,
                     .totalBytes = 32 * GiB, .availableBytes = 32 * GiB};
    // (32 - 2) / 0.75 = 40 → below the 64 CPUs, so memory decides.
    expect(eq(recommended_jobs(cap), 40));
    expect(lt(recommended_jobs(cap), cap.logicalCores));
}};

// Must still make progress rather than refusing to build.
UTest tiny_memory_still_yields_one_job{"RecommendedJobs/TinyMemoryStillYieldsOneJob", [] {
    HostCapacity cap{.logicalCores = 8, .physicalCores = 8, .heterogeneous = false,
                     .totalBytes = 2 * GiB, .availableBytes = 1 * GiB};
    expect(eq(recommended_jobs(cap), 1));
}};

UTest never_exceeds_the_ceiling{"RecommendedJobs/NeverExceedsTheCeiling", [] {
    HostCapacity cap{.logicalCores = 256, .physicalCores = 256, .heterogeneous = false,
                     .totalBytes = 1024 * GiB, .availableBytes = 1000 * GiB};
    expect(eq(recommended_jobs(cap), 64));
    expect(eq(recommended_jobs(cap, 768ull * 1024 * 1024, 2 * GiB, /*ceiling=*/8), 8));
}};

// Memory the system did not tell is not memory it lacks: the processors alone
// bound the count. An ok image before mcpplibs.os 0.4.19 was told no memory,
// and the zero read as "less than the reserve" ran one compiler at a time.
UTest unknown_memory_bounds_nothing{"RecommendedJobs/UnknownMemoryBoundsNothing", [] {
    HostCapacity cap{.logicalCores = 16, .physicalCores = 16, .heterogeneous = false,
                     .totalBytes = 0, .availableBytes = 0};
    expect(!mcpp::build::capacity::memory_known(cap));
    expect(eq(recommended_jobs(cap), 16));
    cap.availableBytes = 1 * GiB;   // told, and short of the reserve: one at a time
    expect(mcpp::build::capacity::memory_known(cap));
    expect(eq(recommended_jobs(cap), 1));
}};

// A system that states no memory available, with the total known, has none: a
// group past its limit. One job, not the processors' count.
UTest stated_zero_is_none{"RecommendedJobs/StatedZeroIsNone", [] {
    HostCapacity cap{.logicalCores = 16, .physicalCores = 16, .heterogeneous = false,
                     .totalBytes = 8 * GiB, .availableBytes = 0};
    expect(mcpp::build::capacity::memory_known(cap));
    expect(eq(recommended_jobs(cap), 1));
}};

// What bounds the count is stated with it.
UTest budget_names_its_bound{"RecommendedJobs/BudgetNamesItsBound", [] {
    using mcpp::build::capacity::Bound;
    using mcpp::build::capacity::budget;
    HostCapacity cap{.logicalCores = 16, .physicalCores = 16, .heterogeneous = false,
                     .totalBytes = 64 * GiB, .availableBytes = 60 * GiB};
    expect(budget(cap).bound == Bound::processors && eq(budget(cap).jobs, 16));
    cap.availableBytes = 5 * GiB;   // (5 - 2) / 0.75 = 4
    expect(budget(cap).bound == Bound::memory && eq(budget(cap).jobs, 4));
    cap = {.logicalCores = 256, .physicalCores = 256, .totalBytes = 1024 * GiB, .availableBytes = 1000 * GiB};
    expect(budget(cap).bound == Bound::ceiling && eq(budget(cap).jobs, 64));
    cap = {.logicalCores = 16, .physicalCores = 16};   // the memory not known
    expect(budget(cap).bound == Bound::processors && eq(budget(cap).jobs, 16));
}};

// `build/memory` is said when the memory is not known, unless the job count is
// stated and the wait is turned off.
UTest unknown_memory_report{"RecommendedJobs/UnknownMemoryReport", [] {
    using mcpp::build::capacity::memory_unknown_matters;
    const HostCapacity unknown{.logicalCores = 4, .physicalCores = 4};
    const HostCapacity known{.logicalCores = 4, .physicalCores = 4, .totalBytes = 8 * GiB, .availableBytes = 4 * GiB};
    expect(memory_unknown_matters(unknown, 0, GiB)) << "no count stated";
    expect(memory_unknown_matters(unknown, 8, GiB)) << "a count stated, the wait on";
    expect(memory_unknown_matters(unknown, 0, 0)) << "the wait off, no count stated";
    expect(!memory_unknown_matters(unknown, 8, 0)) << "a count stated and the wait off";
    expect(!memory_unknown_matters(known, 0, GiB)) << "the memory known";
}};

UTest never_returns_zero{"RecommendedJobs/NeverReturnsZero", [] {
    HostCapacity cap{.logicalCores = 0, .physicalCores = 0, .heterogeneous = false,
                     .totalBytes = 0, .availableBytes = 0};
    expect(ge(recommended_jobs(cap), 1));
}};

// A project with heavier translation units can say so without patching mcpp.
UTest per_job_estimate_is_a_parameter{"RecommendedJobs/PerJobEstimateIsAParameter", [] {
    HostCapacity cap{.logicalCores = 32, .physicalCores = 32, .heterogeneous = false,
                     .totalBytes = 32 * GiB, .availableBytes = 32 * GiB};
    const int light = recommended_jobs(cap, 256ull * 1024 * 1024);
    const int heavy = recommended_jobs(cap, 4ull * 1024 * 1024 * 1024);
    expect(gt(light, heavy));
    expect(le(heavy, 8));
}};

// The real machine must at least produce something sane — a weak assertion on
// purpose, since the value is host-dependent.
UTest host_query_is_plausible{"RecommendedJobs/HostQueryIsPlausible", [] {
    const auto cap = mcpp::build::capacity::host_capacity();
    expect(ge(cap.logicalCores, 1));
    expect(ge(cap.physicalCores, 1));
    expect(le(cap.physicalCores, cap.logicalCores));
    expect(ge(recommended_jobs(cap), 1));
}};
