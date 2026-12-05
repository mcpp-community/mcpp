// mcpp.home.files — the files mcpp keeps under a home and a project that other
// processes share: a lock compatible with every release of mcpp, a file
// replaced without losing the last good copy, and whether a directory another
// person controls may be trusted.
export module mcpp.home.files;

import std;

export namespace mcpp::home {

// A POINT WHERE AN ORDER BETWEEN PROCESSES IS NOT FIXED (SPEC-017 O12): under a test runner's
// jitter (MTEST_JITTER milliseconds, MTEST_JITTER_SEED) the process waits here a random time up
// to the stated bound, the same for the same seed; elsewhere nothing happens. mcpp waits at the
// acquisition of a lock and at the publication of a compiler's outputs, the two places its
// concurrent runs meet (design 2026-11-20 §5.19).
void contention_point();

// ── Holder records ────────────────────────────────────────────────────────
//
// WHO LAST HELD A LOCK, as that process wrote it beside the lock
// (<file>.owner, replaced atomically): a hint, never a fact. The system's lock
// is the fact; the record is written once the lock is held and never removed,
// so a record naming a process that no longer exists is every entry's normal
// state, not a sign of a lock left behind (design 2026-11-27 §3.7).
struct Holder {
    std::string pid;
    std::string command;
    std::string client;          // MCPP_CLIENT of the holder
    std::string doing;           // what the holder said it does ("installing compat.fmt v11")
    std::int64_t startedAt = 0;  // seconds since the epoch, 0 when unknown
};
Holder parse_holder(std::string_view record);
// "pid 1234 (mcpp build -p a, from mcpp-ide, started 8s ago)"; "another mcpp" for no record.
std::string describe(const Holder& h, std::int64_t now);
// Whether the process the record names is one this process can see. Not
// seeing it does not mean it is gone: it may be in another process
// namespace, a container, or on another machine sharing the home.
bool holder_visible(const Holder& h);
// The command that lists the processes holding `file` on this system.
std::string holder_listing(const std::filesystem::path& file);
// This process's record; `doing` says what it holds the lock for.
std::string owner_record(std::string_view doing = {});
// The command this process runs, as records name it: set once from argv.
void set_command(std::string command);
const std::string& command();

// ── Waiting ───────────────────────────────────────────────────────────────

// What a wait is for, and what a holder publishes.
struct LockRequest {
    std::string resource;   // what a waiter waits for: "the std module of gcc 15.1.0"
    std::string doing;      // published in the record once held
    bool shared = false;    // a shared hold; exclusive otherwise
    bool bounded = true;    // the wait limit applies (a gate on compile slots is not a state)
};

// One report of a wait in progress: at 300 ms, 10 s, 30 s, 60 s, then each
// minute (`first` on the first only). One shape for every wait in mcpp.
struct WaitReport {
    std::string resource;
    std::filesystem::path file;          // the lock file, as given
    std::string record;                  // the last holder's record
    std::chrono::milliseconds waited{};
    bool first = false;
};

// Why a lock was not taken.
struct LockFailure {
    enum class Kind {
        Unavailable,   // the system cannot lock the file: permissions, a read-only or
                       // lockless file system, no descriptor left; waiting would not end
        Exceeded,      // held by another past the wait limit (--lock-wait)
    };
    Kind kind = Kind::Unavailable;
    std::filesystem::path file;
    std::string resource;
    std::string reason;                  // the system's words (Unavailable)
    std::string remedy;                  // by the reason (Unavailable)
    std::string record;                  // the last holder's record (Exceeded)
    std::string limitSource;             // where the limit was stated (Exceeded)
    std::chrono::milliseconds waited{};
    // The refusal's sentence, with its cause and its remedy.
    std::string message() const;
    // The reason token (docs/50): `lock-unavailable`, `lock-wait-exceeded`.
    std::string_view token() const;
};

// Renders the reports of every wait; set once by the CLI for every command,
// so that no wait of mcpp is silent.
void set_wait_reporter(std::function<void(const WaitReport&)> reporter);
// The longest a bounded wait lasts, by the four tiers of a default (SPEC-004
// §2): the override (`--lock-wait`, MCPP_LOCK_WAIT), the project's `[build]
// lock_wait`, the machine's (config.toml `[build] lock_wait`); none of them:
// as long as the holder holds (SPEC-011 §2). Each tier is stated when it is
// read; the first stated is the limit.
// `stated` names where the value was written, for the refusal that ends a
// wait: `--lock-wait`, `MCPP_LOCK_WAIT`, `[build] lock_wait in mcpp.toml`.
enum class WaitSource { Override, Project, Machine };
void state_wait_limit(WaitSource source, std::optional<std::chrono::milliseconds> limit,
                      std::string stated);
std::optional<std::chrono::milliseconds> wait_limit();
// Where the limit in force was stated; empty when there is none.
std::string wait_limit_source();
// `30s`, `2m`, `1h`, `500ms`, or a number of seconds; `0` does not wait.
std::optional<std::chrono::milliseconds> parse_wait(std::string_view text);
// The time this process spent waiting for locks others held: part of
// `Finished`'s account.
std::chrono::milliseconds time_waited();

// ── FileLock ──────────────────────────────────────────────────────────────
//
// RAII file lock, exclusive or shared.
//   Windows: LockFileEx on a HANDLE
//   POSIX:   flock(2) on a file descriptor
// NOT mcpplibs::os::fs::lock, whose POSIX lock is an open file description's
// (F_OFD_SETLK): an flock and such a lock do not exclude each other, and every
// release of mcpp holds these files with flock -- two releases at work in one
// MCPP_HOME would each hold the lock at once. The lock is therefore mcpp's
// contract with its own earlier releases, and its one primitive per system is
// here (src/native/<system>/lock.cpp) and nowhere else in mcpp.
class FileLock {
public:
    // An exclusive lock on <dir>/.lock (or <dir>/<name>), without waiting:
    // nothing when another process holds it or the system cannot lock it --
    // for a caller that does something else then (skip a cache write).
    static std::optional<FileLock> try_acquire(const std::filesystem::path& dir,
                                               std::string_view name = ".lock");

    // THE ONE WAIT FOR A LOCK. Taken at once when free. Held by another
    // process: waited for, reported through the wait reporter, until it is
    // free or the wait limit passes (Exceeded). Not lockable at all
    // (Unavailable): refused at once, naming the file, the system's reason
    // and the remedy -- before, such a failure was taken for a holder and
    // waited for without end. Once held, this process's record is published
    // beside the lock. The wait polls with a backoff from 20 ms to 200 ms
    // rather than blocking in the kernel, which could not report.
    // `waited`, when given, is set when another process held the lock at the
    // first try, however short the wait.
    static std::expected<FileLock, LockFailure> acquire(
        const std::filesystem::path& dir, std::string_view name, const LockRequest& request,
        bool* waited = nullptr);

    // The record the last holder of <dir>/<name> published.
    static std::string holder(const std::filesystem::path& dir, std::string_view name);

    ~FileLock();
    FileLock(FileLock&& o) noexcept;
    FileLock& operator=(FileLock&& o) noexcept;

    FileLock(const FileLock&) = delete;
    FileLock& operator=(const FileLock&) = delete;

private:
    // A descriptor, or a HANDLE; -1 is neither (INVALID_HANDLE_VALUE).
    std::intptr_t native_ = -1;
    explicit FileLock(std::intptr_t native) : native_(native) {}
};

// ── Turn ──────────────────────────────────────────────────────────────────
//
// ONE WRITER OF A SHARED STATE AT A TIME, ACROSS PROCESSES AND THREADS: the
// exclusive lock <dir>/<name> (FileLock::acquire), held by one thread, and
// taken again by that thread without waiting -- a holder that calls a writer
// which takes the same turn nests in it. `dir` names the state's real
// directory, so every path that reaches the state through a link takes one
// turn. `waited` is set when another holder was waited out: what that holder
// wrote is then looked for again. `dir` is made when the directory above it
// exists; a relative `dir` names no state and gives no turn. A turn that is
// not held -- the wait limit passed, or the file cannot be locked -- says why
// in `failure`, and the writer refuses with it.
// A turn the wait limit ended is not held: `failure` says why, and the
// writer refuses with it.
class Turn {
public:
    Turn(const std::filesystem::path& dir, std::string_view name, const LockRequest& request,
         bool* waited = nullptr);
    ~Turn();
    Turn(const Turn&) = delete;
    Turn& operator=(const Turn&) = delete;
    const std::optional<LockFailure>& failure() const { return failure_; }

private:
    std::string key_;
    std::optional<LockFailure> failure_;
};

// `source` renamed over `destination`, which is not removed first: a failed
// replacement leaves the last good copy (a compilation database an editor
// reads). A destination another program holds open is retried for up to two
// seconds.
bool replace_file(const std::filesystem::path& source, const std::filesystem::path& destination,
                  std::error_code& ec);
// The same, retried for up to `patience`: a compile's output, which a virus
// scanner opens the moment it is written (design 2026-11-19 §10.6).
bool replace_file_within(const std::filesystem::path& source, const std::filesystem::path& destination,
                         std::error_code& ec, std::chrono::milliseconds patience);

// `text` written beside `file` under a name of this writer's own and renamed over
// it (replace_file): a process reading the file while this one writes it sees the
// previous copy or the new one, never a part. False when it could not be written,
// the previous copy then unchanged. For the files of a home that processes started
// at once each write (config.toml, .xlings.json).
bool write_replacing(const std::filesystem::path& file, std::string_view text);

// The text of `file`, or nothing when it cannot be read. Windows refuses an
// open for a moment while another program renames over the file
// (write_replacing): an open refused for the reason another program's hold
// gives is retried, for up to two seconds, as the writer's rename is.
std::optional<std::string> read_whole(const std::filesystem::path& file);

// Whether a directory another program wrote may be read and run from: it
// belongs to this user or to the system (root; on Windows also Administrators
// and SYSTEM), and when it is not this user's, this user cannot write it.
// Empty: trusted; else why not. Using another person's home is running what
// that person can replace at any time.
std::string untrusted_because(const std::filesystem::path& dir);

// THE LAST USE OF A STORED ENTRY THAT NEVER CHANGES (design 2026-10-31 §4.6):
// a build cache entry, a host tool, a std module. Its files keep the time they
// were written, and a file system mounted `noatime` or `relatime` does not keep
// reads, so a use is stated: the time of the entry's record file is set to
// now, at most once in 12 hours, so a use costs one `stat`. `mcpp cache` and
// the collection after a build read this time.
void mark_used(const std::filesystem::path& recordFile);

}  // namespace mcpp::home

// The one primitive per system (src/native/<system>/lock.cpp). Not exported.
namespace mcpp::home::native {
// A lock on the file, taken without waiting: the handle; or -1 with `held`
// when another holds it; or -1 with the system's reason when the file cannot
// be locked at all, and whether the reason may pass in a moment (Windows
// refuses an open while another program renames over the file).
struct Attempt {
    std::intptr_t handle = -1;
    bool held = false;
    bool transient = false;
    std::string reason;
    std::string remedy;
};
Attempt lock_file(const std::filesystem::path& file, bool shared);
void unlock_file(std::intptr_t handle);
// The command that lists the processes holding `file` on this system.
std::string holder_listing(const std::filesystem::path& file);
}  // namespace mcpp::home::native
