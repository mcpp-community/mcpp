// mcpp.build.dirlock — the lock a configuration's build directory is written
// under (2026-10-26 design §4, mcpp#839).
//
// ONE LOCK PER BUILD DIRECTORY, HELD ONLY WHILE IT IS WRITTEN.
//
// Two builds of one configuration used to write one directory at once: each
// planned, each wrote build.ninja, and each ran ninja over the other's half
// written module files. Measured on a 24-module project: three rounds of five
// failed on both sides (`failed to write/read compiled module`). Every other
// shared, mutable thing a build touches was already protected (the index
// refresh, each BMI cache entry, each toolchain version directory); the build
// directory was the one that was not.
//
// The lock is taken where the directory starts being written -- the finish
// phase of `prepare_build`, once the fingerprint names the directory -- and is
// held through ninja. Planning before that (the manifest, resolution, the
// network, the toolchain, the scan) holds nothing, a different configuration
// has a different directory, and a query never waits. `mcpp run` releases it
// before the program starts (the descriptor is close-on-exec); `mcpp test`
// releases it before the first test runs. A crashed holder holds nothing: the
// operating system releases the lock with the process.
//
// A waiter is told who last held it as every wait of mcpp is told
// (mcpp::home::FileLock::acquire): the record the holder left, whether that
// process is visible here, and the wait so far, repeated as the wait goes on.
export module mcpp.build.dirlock;

import std;
import mcpp.invocation;
import mcpp.home.files;
import mcpp.build.refusal;

export namespace mcpp::build::dirlock {

inline constexpr std::string_view kLockName = ".mcpp-build.lock";

// The holder record and its reading are the home's (mcpp.home.files), shared
// by every lock of mcpp; these names stay for the build's callers.
using Holder = mcpp::home::Holder;
Holder parse_holder(std::string_view record);
std::string describe(const Holder& h, std::int64_t now);
std::string owner_record();
const std::string& command();
void set_command(std::string command);

// This process, as the owner record and the result record name it.
long process_id();

// Waits for the build directory's lock. Shared, because a BuildContext is
// copied, and the last copy to go releases it; `release` drops it early.
// Refused -- the wait limit passed, or the directory cannot be locked -- with
// the failure, whose sentence names the lock and the remedy.
// The configuration directory's lock: exclusive, or shared (`shared`) by the
// commands whose plans each hold a lock of their own (design 2026-11-27
// §3.7.1). An exclusive holder -- the directory created, taken over, renewed,
// cleaned, or a build whose units cannot protect themselves -- excludes every
// other; an earlier mcpp, which holds it exclusively, does too.
std::expected<std::shared_ptr<mcpp::home::FileLock>, mcpp::home::LockFailure>
acquire(const std::filesystem::path& outputDir, bool shared);

// A selection's plan, beside the configuration's directory's other plans:
// `plans/<16 hex digits of its group>`. The group -- the members the plan
// builds, joined by U+001E -- is taken as a set, so two selections that name
// the same members in another order share one plan, its graph and its ninja
// state, as they shared the configuration's before.
std::filesystem::path plan_state_dir(std::string_view group);

// The plan a wait names: "the plan of members 'a', 'b'" for a workspace's
// group, "the plan of this package" else.
std::string plan_named(std::string_view group);

// The lock of the plan in `outputDir / stateDir`, exclusive: two commands of
// one selection queue there, as they queued on the directory before. `what`
// names the plan in a wait's report ("the plan of member 'a'").
std::expected<std::shared_ptr<mcpp::home::FileLock>, mcpp::home::LockFailure>
acquire_plan(const std::filesystem::path& outputDir, const std::filesystem::path& stateDir, std::string_view what);

std::expected<std::shared_ptr<mcpp::home::FileLock>, mcpp::home::LockFailure>
acquire(const std::filesystem::path& outputDir);

// Whether a file or directory of this name, directly in a configuration's directory, belongs to
// its holds: a renewal of the directory keeps it.
bool of_holds(std::string_view name);

// A lock not taken, as a refusal: its code recorded (lock-wait-exceeded,
// lock-unavailable) and the sentence that names the lock, the cause and the
// remedy, with the token.
std::string refused(const mcpp::home::LockFailure& f);

// The time this process waited for locks other commands held: part of
// `Finished`'s account (2026-11-12 §17, W3).
std::chrono::milliseconds waited();

} // namespace mcpp::build::dirlock

module :private;

import mcpp.build.stopped;

namespace mcpp::build::dirlock {

Holder parse_holder(std::string_view record) { return mcpp::home::parse_holder(record); }

std::string describe(const Holder& h, std::int64_t now) { return mcpp::home::describe(h, now); }

std::string owner_record() { return mcpp::home::owner_record(); }

const std::string& command() { return mcpp::home::command(); }

void set_command(std::string command) { mcpp::home::set_command(std::move(command)); }

std::chrono::milliseconds waited() { return mcpp::home::time_waited(); }

} // namespace mcpp::build::dirlock

namespace mcpp::build::dirlock {

long process_id() { return mcpp::invocation::process_id(); }

std::string refused(const mcpp::home::LockFailure& f) {
    namespace refusal = mcpp::build::refusal;
    refusal::record(f.kind == mcpp::home::LockFailure::Kind::Exceeded ? refusal::Code::LockWaitExceeded
                                                                      : refusal::Code::LockUnavailable);
    return std::format("{} [{}]", f.message(), f.token());
}

// HELD ONCE PER PROCESS. One run may enter a configuration's directory more
// than once -- `mcpp run --format <f>` builds the program and then packs it,
// and the pack plans the same configuration -- and a second lock on the same
// file from the same process waits for itself (flock and LockFileEx lock per
// open file, not per process). The lock is shared while any holder keeps it.
std::mutex g_heldMutex;
std::map<std::string, std::weak_ptr<mcpp::home::FileLock>>& held() {
    static std::map<std::string, std::weak_ptr<mcpp::home::FileLock>> m;
    return m;
}

std::expected<std::shared_ptr<mcpp::home::FileLock>, mcpp::home::LockFailure>
acquire(const std::filesystem::path& outputDir) {
    return acquire(outputDir, false);
}

bool of_holds(std::string_view name) {
    return name == kLockName || name == std::format("{}.owner", kLockName) || name == stopped::kDirName;
}

namespace {
// A hold of a configuration's directory: its lock, and the statement that it is written in this
// boot of the machine (mcpp.build.stopped), taken back before the lock is.
struct Hold {
    mcpp::home::FileLock lock;
    stopped::Statement   statement;
    Hold(mcpp::home::FileLock l, const std::filesystem::path& outputDir) : lock(std::move(l)), statement(outputDir) {}
};
}  // namespace

std::expected<std::shared_ptr<mcpp::home::FileLock>, mcpp::home::LockFailure>
acquire(const std::filesystem::path& outputDir, bool shared) {
    // A process that holds the directory exclusively holds it for a shared
    // use too; a shared hold is not an exclusive one.
    const auto key = outputDir.lexically_normal().generic_string();
    const auto sharedKey = key + "\x1f" "shared";
    std::lock_guard heldLock(g_heldMutex);
    if (auto existing = held()[key].lock()) return existing;
    if (shared)
        if (auto existing = held()[sharedKey].lock()) return existing;
    // ALONE AFTER SHARED, IN ONE PROCESS. `mcpp pack` holds the directory
    // shared for the selection it built, then plans its dispatch pass, whose
    // graph runs actions, alone; a second open of the lock file waited for the
    // first without end (measured: `mcpp pack -p <member> --pkg-format <f>`).
    // The shared hold is let go and the directory taken alone in its place, so
    // every holder in this process holds it alone from then on.
    auto sharedHold = shared ? nullptr : held()[sharedKey].lock();
    if (sharedHold) { auto released = std::move(*sharedHold); }
    auto lock = mcpp::home::FileLock::acquire(
        outputDir, kLockName,
        {.resource = std::format("the build directory {}", outputDir.filename().string()),
         .doing = shared ? "building a selection" : "building",
         .shared = shared});
    if (!lock) return std::unexpected(lock.error());
    if (sharedHold) {
        *sharedHold = std::move(*lock);
        held()[key] = sharedHold;
        return sharedHold;
    }
    // Alone here: what an earlier hold left is of a process that was ended, or says that the
    // machine stopped, which the directory's renewal answers.
    if (!shared && !stopped::under(outputDir)) stopped::settle(outputDir);
    auto hold = std::make_shared<Hold>(std::move(*lock), outputDir);
    std::shared_ptr<mcpp::home::FileLock> held_(hold, &hold->lock);
    held()[shared ? sharedKey : key] = held_;
    return held_;
}

std::filesystem::path plan_state_dir(std::string_view group) {
    std::vector<std::string_view> members;
    for (auto part : std::views::split(group, '\x1e')) members.emplace_back(part.begin(), part.end());
    std::ranges::sort(members);
    // FNV-1a, 64 bits: a name, not a secret.
    std::uint64_t h = 1469598103934665603ull;
    for (auto m : members) {
        for (unsigned char c : m) { h ^= c; h *= 1099511628211ull; }
        h ^= 0x1e; h *= 1099511628211ull;
    }
    return std::filesystem::path("plans") / std::format("{:016x}", h);
}

std::string plan_named(std::string_view group) {
    if (group.empty()) return "the plan of this package";
    std::string names;
    std::size_t count = 0;
    for (auto part : std::views::split(group, '\x1e')) {
        names += std::format("{}'{}'", names.empty() ? "" : ", ", std::string_view(part.begin(), part.end()));
        ++count;
    }
    return std::format("the plan of {} {}", count == 1 ? "member" : "members", names);
}

std::expected<std::shared_ptr<mcpp::home::FileLock>, mcpp::home::LockFailure>
acquire_plan(const std::filesystem::path& outputDir, const std::filesystem::path& stateDir, std::string_view what) {
    const auto dir = outputDir / stateDir;
    const auto key = dir.lexically_normal().generic_string();
    std::lock_guard heldLock(g_heldMutex);
    if (auto existing = held()[key].lock()) return existing;
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    auto lock = mcpp::home::FileLock::acquire(dir, ".mcpp-plan.lock",
                                              {.resource = std::string(what), .doing = "building"});
    if (!lock) return std::unexpected(lock.error());
    auto held_ = std::make_shared<mcpp::home::FileLock>(std::move(*lock));
    held()[key] = held_;
    return held_;
}

}  // namespace mcpp::build::dirlock
