// mcpp.build.capacity — how much machine is actually available.
//
// Exists because `nproc` is the wrong number to build with, in two separate ways
// that both have measurements behind them:
//
//   MEMORY. A C++23 module compile is not cheap in RAM. Measured on this
//   repository with GCC 16.1 at -O2:
//       src/build/prepare.cppm   peak RSS 1,057 MB
//       src/build/plan.cppm      peak RSS   561 MB
//   ninja's default job count is `nproc + 2`. On a 64-core / 32 GB machine that
//   is 66 concurrent compiles against ~0.5-1 GB each — the machine swaps, and a
//   swapping build is far slower than a smaller job count would have been. The
//   default is not merely un-tuned there; it is actively harmful.
//
//   HETEROGENEITY. An i9-13900K reports 32 logical CPUs, but they are 8 P-cores
//   (SMT, 16 threads) plus 16 E-cores. E-cores deliver roughly 40% of a P-core's
//   compile throughput and SMT siblings roughly 25%. Treating 32 threads as 32
//   equal workers overestimates usable parallelism by more than 2x.
//
// The interface deliberately names no `std` type: under GCC 16.1 a newly added
// module whose EXPORTS mention std types can poison the BMIs of everything
// downstream of it, and the failures point at unrelated modules. Integers only.
export module mcpp.build.capacity;

export namespace mcpp::build::capacity {

struct HostCapacity {
    int           logicalCores   = 1;
    int           physicalCores  = 1;
    // True when the CPU mixes core classes (Intel P/E, Apple performance +
    // efficiency). Recorded rather than inferred: every parallelism figure has
    // to be read against it.
    bool          heterogeneous  = false;
    unsigned long long totalBytes     = 0;   // what this program is allowed (mcpplibs.os 0.4.19)
    unsigned long long availableBytes = 0;   // the total when only it is known; 0 is "none" when it is
};

HostCapacity host_capacity();

// The commands a build runs at once where nobody states a number: ninja's own count, of the
// processors this program may use (its affinity and its group's quota, the same natively and in
// the ok image; ninja decides when it is compiled which of them it asks about). What bounds the
// compilers among them is `budget`.
int usual_jobs();

// Whether the system told the memory at all: neither the available memory nor
// the total is zero where it did. Not known is not none. An ok image before
// mcpplibs.os 0.4.19 was told no memory, and a budget that read the zero as
// "less than the reserve" ran one compiler at a time (33 units: 48 s, against
// 6.7 s at the processors' count). Unknown memory bounds nothing.
inline bool memory_known(const HostCapacity& cap) { return cap.totalBytes > 0 || cap.availableBytes > 0; }

// Whether the plan says that the memory is not known (`build/memory`): the two bounds a
// machine short of memory relies on, the memory's share of the default job count and the
// wait before each compiler, are then gone, unless the job count is stated and the wait
// is turned off (a threshold of 0).
inline bool memory_unknown_matters(const HostCapacity& cap, int statedJobs,
                                   unsigned long long memoryThreshold) {
    return !memory_known(cap) && (statedJobs <= 0 || memoryThreshold > 0);
}

// What bounds the job count for `auto`, stated in `mcpp build --verbose`: the processors
// (`heterogeneous`: the physical cores), the memory available less the reserve, or the
// ceiling.
enum class Bound { processors, memory, ceiling };
struct Budget {
    int   jobs  = 1;
    Bound bound = Bound::processors;
};

// Job count for `auto`. See the module comment for why this is not `nproc`.
//
//   cpu_budget = heterogeneous ? physicalCores : logicalCores
//   mem_budget = (available - reserve) / per_job, where the memory is known
//   jobs       = clamp(min(cpu, mem), 1, ceiling)
//
// `perJobBytes` and `reserveBytes` are parameters rather than constants so a
// project whose translation units are heavier (or lighter) than mcpp's can say
// so without patching this file.
Budget budget(const HostCapacity& cap,
              unsigned long long perJobBytes  = 768ull * 1024 * 1024,
              unsigned long long reserveBytes = 2ull * 1024 * 1024 * 1024,
              int ceiling = 64);
inline int recommended_jobs(const HostCapacity& cap,
                            unsigned long long perJobBytes  = 768ull * 1024 * 1024,
                            unsigned long long reserveBytes = 2ull * 1024 * 1024 * 1024,
                            int ceiling = 64) {
    return budget(cap, perJobBytes, reserveBytes, ceiling).jobs;
}

} // namespace mcpp::build::capacity

module :private;

import std;
import mcpplibs.os.machine;

namespace mcpp::build::capacity {

Budget budget(const HostCapacity& cap, unsigned long long perJobBytes,
              unsigned long long reserveBytes, int ceiling) {
    // A heterogeneous machine's logical count is not a count of equal workers,
    // so fall back to physical cores there rather than pretending E-cores and
    // SMT siblings are whole CPUs.
    int cpuBudget = cap.heterogeneous ? cap.physicalCores : cap.logicalCores;
    if (cpuBudget < 1) cpuBudget = 1;

    int memBudget = cpuBudget;
    if (!memory_known(cap)) {
        // Nothing to divide: the processors alone bound the count.
    } else if (perJobBytes > 0 && cap.availableBytes > reserveBytes) {
        const unsigned long long usable = cap.availableBytes - reserveBytes;
        const unsigned long long fits   = usable / perJobBytes;
        memBudget = fits > 0 ? static_cast<int>(fits > 1000000 ? 1000000 : fits) : 1;
    } else if (perJobBytes > 0) {
        // Less memory available than the reserve: still make progress, but one
        // job at a time. Refusing to build would be worse than building slowly.
        memBudget = 1;
    }

    Budget b{.jobs = cpuBudget, .bound = Bound::processors};
    if (memBudget < cpuBudget) b = {.jobs = memBudget, .bound = Bound::memory};
    if (b.jobs < 1) b.jobs = 1;
    if (ceiling > 0 && b.jobs > ceiling) b = {.jobs = ceiling, .bound = Bound::ceiling};
    return b;
}

} // namespace mcpp::build::capacity

namespace mcpp::build::capacity {

// The measurements are mcpplibs.os's (machine::processors, memory and
// memory_available): what this program is allowed, the same natively and in the
// ok image (0.4.19); the budget above is this module's. An available memory the
// system states as 0 is none, not unknown: a group past its limit has no room.
HostCapacity host_capacity() {
    namespace machine = mcpplibs::os::machine;
    HostCapacity cap;
    const auto p = machine::processors();
    cap.logicalCores  = static_cast<int>(p.logical);
    cap.physicalCores = static_cast<int>(p.physical);
    cap.heterogeneous = p.heterogeneous;
    cap.totalBytes     = machine::memory().value_or(0);
    cap.availableBytes = machine::memory_available().value_or(cap.totalBytes);
    return cap;
}

int usual_jobs() {
    const int processors = static_cast<int>(mcpplibs::os::machine::processors().logical);
    return processors <= 1 ? 2 : processors == 2 ? 3 : processors + 2;
}

} // namespace mcpp::build::capacity
