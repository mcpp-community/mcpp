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
inline Holder parse_holder(std::string_view record) { return mcpp::home::parse_holder(record); }
inline std::string describe(const Holder& h, std::int64_t now) { return mcpp::home::describe(h, now); }
inline std::string owner_record() { return mcpp::home::owner_record(); }
inline const std::string& command() { return mcpp::home::command(); }
inline void set_command(std::string command) { mcpp::home::set_command(std::move(command)); }

// This process, as the owner record and the result record name it.
long process_id();

// Waits for the build directory's lock. Shared, because a BuildContext is
// copied, and the last copy to go releases it; `release` drops it early.
// Refused -- the wait limit passed, or the directory cannot be locked -- with
// the failure, whose sentence names the lock and the remedy.
std::expected<std::shared_ptr<mcpp::home::FileLock>, mcpp::home::LockFailure>
acquire(const std::filesystem::path& outputDir);

// A lock not taken, as a refusal: its code recorded (lock-wait-exceeded,
// lock-unavailable) and the sentence that names the lock, the cause and the
// remedy, with the token.
std::string refused(const mcpp::home::LockFailure& f);

// The time this process waited for locks other commands held: part of
// `Finished`'s account (2026-11-12 §17, W3).
inline std::chrono::milliseconds waited() { return mcpp::home::time_waited(); }

}  // namespace mcpp::build::dirlock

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
    const auto key = outputDir.lexically_normal().generic_string();
    std::lock_guard heldLock(g_heldMutex);
    if (auto existing = held()[key].lock()) return existing;
    auto lock = mcpp::home::FileLock::acquire(
        outputDir, kLockName,
        {.resource = std::format("the build directory {}", outputDir.filename().string()),
         .doing = "building"});
    if (!lock) return std::unexpected(lock.error());
    auto shared = std::make_shared<mcpp::home::FileLock>(std::move(*lock));
    held()[key] = shared;
    return shared;
}

}  // namespace mcpp::build::dirlock
