// mcpp.home.files — the files mcpp keeps under a home and a project that other
// processes share: a lock compatible with every release of mcpp, a file
// replaced without losing the last good copy, and whether a directory another
// person controls may be trusted.
export module mcpp.home.files;

import std;
import mcpplibs.os.fs;
import mcpplibs.os.env;
import mcpplibs.os.process;
import mcpp.libs.path_identity;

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
// RAII file lock, exclusive or shared: mcpplibs::os::fs::lock over the whole
// file. It is mcpp's contract with its own earlier releases, which took flock(2)
// on Linux and macOS and the first byte by LockFileEx on Windows; the lock over
// the whole file excludes each of them, and a native mcpp and an ok image take
// the one implementation (design 2026-12-18 D28).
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

// THE FILE OF A PROGRAM THAT RUNS, ON WINDOWS (SPEC-011 §3): it may be neither
// written nor replaced, and may be renamed. `set_aside` renames `file` to
// `<file>.old-<n>`, which the program keeps, and gives that path, or an empty one
// where nothing was renamed; `drop_set_aside` removes those that nothing holds any
// more, and tells whether none is left; `is_set_aside` tells a file name of that form.
std::filesystem::path set_aside(const std::filesystem::path& file);
bool drop_set_aside(const std::filesystem::path& file);
bool is_set_aside(std::string_view name);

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
// now, at most once in ten minutes, so a use costs one `stat`. `mcpp cache` and
// the collection after a build read this time. At most once in 12 hours, a
// collection to a size took what a running build had just been given: its
// entries were no newer than those of the morning (2026-12-23). Whether the use
// was stated now.
bool mark_used(const std::filesystem::path& recordFile);

} // namespace mcpp::home

module :private;

import mcpplibs.os.error;
import mcpplibs.os.platform;

// mcpp.home.files: the waiting, the owner record and the trust rule over
// mcpplibs.os.

// THE LOCK IS mcpplibs.os's LOCK OVER THE WHOLE FILE, ON EVERY TARGET (design 2026-12-18 D28).
// A native build and an ok image take one implementation, so the two forms exclude each other,
// and each excludes what earlier releases took: `flock` on Linux and macOS (openkal-linux takes
// it beside its record lock; on macOS the record lock and `flock` are one family) and the first
// byte on Windows, which the whole file's range contains.
namespace mcpp::home::native {
namespace {
namespace os = mcpplibs::os;

// A lock on the file, taken without waiting: the handle; or -1 with `held`
// when another holds it; or -1 with the system's reason when the file cannot
// be locked at all, and whether the reason may pass in a moment.
struct Attempt {
    std::intptr_t handle = -1;
    bool held = false;
    bool transient = false;
    std::string reason;
    std::string remedy;
};

// What to do about a file that cannot be locked, by the condition.
std::string remedy_for(os::errc code, const std::filesystem::path& file) {
    const auto dir = file.parent_path().string();
    switch (code) {
    case os::errc::permission:
        return std::format("this user cannot create or write files in {}, or it is on a read-only volume: "
                           "give it write access, or point MCPP_HOME (or the project) at a writable "
                           "directory it owns", dir);
    case os::errc::not_supported:
        return std::format("the file system of {} does not support file locks: point MCPP_HOME (or the "
                           "project) at a directory on a local file system", dir);
    case os::errc::no_space:
        return std::format("the volume of {} is full: free space, or point MCPP_HOME (or the project) "
                           "elsewhere", dir);
    default:
        return std::format("check that {} exists and this user can write it; a network file system "
                           "without file locks cannot hold one", dir);
    }
}

Attempt lock_file(const std::filesystem::path& file, bool shared) {
    auto taken = os::fs::lock::acquire(file, shared ? os::fs::lock::kind::shared : os::fs::lock::kind::exclusive,
                                       /*wait=*/false);
    if (taken) return {.handle = reinterpret_cast<std::intptr_t>(new os::fs::lock(std::move(*taken)))};
    const auto code = taken.error().code;
    if (code == os::errc::again) return {.held = true};
    // Windows refuses an open for a moment while another program renames over the file or a
    // scanner holds it; retried by the caller, as a read is. The open creates the file, so "not
    // found" is its directory, gone since it was made. macOS says "invalid argument" of that as
    // well (9,165 of 20,000 such opens, 7,817 ENOENT), and "not found" to one of two programs whose
    // `openat` creates one file at one moment, its directory being there (2,589 of 10,000; none of
    // them when asked again). Measured on macOS 27.0.1.
    const bool transient = code == os::errc::not_found || code == os::errc::invalid
                        || (os::host() == os::platform::windows && code == os::errc::permission);
    return {.transient = transient, .reason = taken.error().message(), .remedy = remedy_for(code, file)};
}

void unlock_file(std::intptr_t handle) {
    delete reinterpret_cast<os::fs::lock*>(handle);
}

// The command that lists the processes holding `file` on this system.
std::string holder_listing(const std::filesystem::path& file) {
    if (os::host() == os::platform::windows)
        return std::format("handle.exe {} (Sysinternals), or Resource Monitor's \"Associated Handles\"",
                           file.string());
    return std::format("lsof {}", file.string());
}

}  // namespace
}  // namespace mcpp::home::native

namespace mcpp::home {

void contention_point() {
    struct jitter {
        int max_ms = 0;
        std::mt19937_64 random;
        std::mutex lock;
        jitter() {
            const auto max = mcpplibs::os::env::get("MTEST_JITTER").value_or("");
            std::from_chars(max.data(), max.data() + max.size(), max_ms);
            std::uint64_t seed = 0;
            const auto given = mcpplibs::os::env::get("MTEST_JITTER_SEED").value_or("");
            std::from_chars(given.data(), given.data() + given.size(), seed);
            random.seed(seed);
        }
    };
    static jitter j;
    if (j.max_ms <= 0) return;
    int wait = 0;
    {
        std::lock_guard g(j.lock);
        wait = std::uniform_int_distribution<int>(0, j.max_ms)(j.random);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds{wait});
}

// ── Holder records ────────────────────────────────────────────────────────

namespace {
std::string& command_slot() {
    static std::string command = "mcpp";
    return command;
}
std::int64_t now_seconds() {
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}
}  // namespace

void set_command(std::string command) { command_slot() = std::move(command); }
const std::string& command() { return command_slot(); }

Holder parse_holder(std::string_view record) {
    Holder h;
    std::size_t pos = 0;
    while (pos < record.size()) {
        auto end = record.find('\n', pos);
        if (end == std::string_view::npos) end = record.size();
        const auto line = record.substr(pos, end - pos);
        pos = end + 1;
        const auto eq = line.find('=');
        // A record before 2026.12.4.1 may be one line of prose (a turn's
        // `what`): it is what the holder was doing.
        if (eq == std::string_view::npos) {
            if (h.doing.empty()) h.doing = std::string(line);
            continue;
        }
        const auto key = line.substr(0, eq);
        auto value = std::string(line.substr(eq + 1));
        if (key == "pid") h.pid = std::move(value);
        else if (key == "command") h.command = std::move(value);
        else if (key == "client") h.client = std::move(value);
        else if (key == "doing") h.doing = std::move(value);
        else if (key == "started") {
            std::int64_t v = 0;
            if (std::from_chars(value.data(), value.data() + value.size(), v).ec == std::errc{}) h.startedAt = v;
        }
    }
    return h;
}

std::string describe(const Holder& h, std::int64_t now) {
    if (h.pid.empty()) return h.doing.empty() ? "another mcpp" : std::format("another mcpp, {}", h.doing);
    std::vector<std::string> parts;
    if (!h.command.empty()) parts.push_back(h.command);
    if (!h.doing.empty()) parts.push_back(h.doing);
    if (!h.client.empty()) parts.push_back("from " + h.client);
    if (h.startedAt > 0 && now >= h.startedAt) parts.push_back(std::format("started {}s ago", now - h.startedAt));
    std::string out = "pid " + h.pid;
    if (!parts.empty()) {
        out += " (";
        for (std::size_t i = 0; i < parts.size(); ++i) out += (i ? ", " : "") + parts[i];
        out += ")";
    }
    return out;
}

bool holder_visible(const Holder& h) {
    std::uint64_t id = 0;
    if (std::from_chars(h.pid.data(), h.pid.data() + h.pid.size(), id).ec != std::errc{} || id == 0) return false;
    return mcpplibs::os::process::describe(id).has_value();
}

std::string holder_listing(const std::filesystem::path& file) { return native::holder_listing(file); }

std::string owner_record(std::string_view doing) {
    const auto client = mcpplibs::os::env::get("MCPP_CLIENT").value_or("");
    auto self = mcpplibs::os::process::self();
    return std::format("pid={}\nstarted={}\ncommand={}\nclient={}\ndoing={}\n",
                       self ? self->id : 0, now_seconds(), command_slot(), client, doing);
}

// ── Waiting ───────────────────────────────────────────────────────────────

namespace {
std::mutex g_waitMutex;
std::function<void(const WaitReport&)>& reporter_slot() {
    static std::function<void(const WaitReport&)> r;
    return r;
}
std::array<std::optional<std::chrono::milliseconds>, 3> g_limits;
std::array<std::string, 3> g_limitSources;
std::atomic<long long> g_waitedMs{0};

void report(const WaitReport& r) {
    std::function<void(const WaitReport&)> reporter;
    {
        std::lock_guard g(g_waitMutex);
        reporter = reporter_slot();
    }
    if (reporter) reporter(r);
}

// The waits at which a wait is reported: 300 ms, 10 s, 30 s, 60 s, then each minute.
std::chrono::milliseconds next_report(std::chrono::milliseconds after) {
    using namespace std::chrono_literals;
    for (auto at : {300ms, 10'000ms, 30'000ms, 60'000ms})
        if (after < at) return at;
    return (after / 60'000ms + 1) * 60'000ms;
}
}  // namespace

void set_wait_reporter(std::function<void(const WaitReport&)> reporter) {
    std::lock_guard g(g_waitMutex);
    reporter_slot() = std::move(reporter);
}
void state_wait_limit(WaitSource source, std::optional<std::chrono::milliseconds> limit,
                      std::string stated) {
    std::lock_guard g(g_waitMutex);
    g_limits[static_cast<std::size_t>(source)] = limit;
    g_limitSources[static_cast<std::size_t>(source)] = std::move(stated);
}
std::string wait_limit_source() {
    std::lock_guard g(g_waitMutex);
    for (std::size_t i = 0; i < g_limits.size(); ++i)
        if (g_limits[i]) return g_limitSources[i];
    return {};
}
std::optional<std::chrono::milliseconds> wait_limit() {
    std::lock_guard g(g_waitMutex);
    for (auto const& l : g_limits)
        if (l) return l;
    return std::nullopt;
}
std::chrono::milliseconds time_waited() { return std::chrono::milliseconds(g_waitedMs.load()); }

std::optional<std::chrono::milliseconds> parse_wait(std::string_view text) {
    std::uint64_t n = 0;
    const auto* first = text.data();
    const auto* last = text.data() + text.size();
    const auto [end, ec] = std::from_chars(first, last, n);
    if (ec != std::errc{} || end == first) return std::nullopt;
    const std::string_view unit(end, static_cast<std::size_t>(last - end));
    std::uint64_t ms = 0;
    if (unit.empty() || unit == "s") ms = n * 1000;
    else if (unit == "ms") ms = n;
    else if (unit == "m") ms = n * 60'000;
    else if (unit == "h") ms = n * 3'600'000;
    else return std::nullopt;
    return std::chrono::milliseconds(static_cast<long long>(ms));
}

std::string LockFailure::message() const {
    if (kind == Kind::Unavailable)
        return std::format("cannot lock {} for {}: {}; {}", file.string(), resource, reason, remedy);
    return std::format("waited {}s for {} ({}), the limit {} states; last recorded holder: {}. "
                       "It ends when that process does; wait longer with --lock-wait <duration>, or stop "
                       "the holder (`{}` lists it)",
                       std::chrono::duration_cast<std::chrono::seconds>(waited).count(), resource,
                       file.string(), limitSource.empty() ? std::string("the wait limit") : limitSource,
                       describe(parse_holder(record), now_seconds()), native::holder_listing(file));
}

std::string_view LockFailure::token() const {
    return kind == Kind::Unavailable ? "lock-unavailable" : "lock-wait-exceeded";
}

// ── FileLock ──────────────────────────────────────────────────────────────

std::optional<FileLock> FileLock::try_acquire(const std::filesystem::path& dir, std::string_view name) {
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const auto attempt = native::lock_file(dir / std::string(name), false);
    if (attempt.handle == -1) return std::nullopt;
    return FileLock{attempt.handle};
}

FileLock::~FileLock() { if (native_ != -1) native::unlock_file(native_); }

FileLock::FileLock(FileLock&& o) noexcept : native_(o.native_) { o.native_ = -1; }

FileLock& FileLock::operator=(FileLock&& o) noexcept {
    if (this != &o) {
        if (native_ != -1) native::unlock_file(native_);
        native_ = o.native_;
        o.native_ = -1;
    }
    return *this;
}

std::expected<FileLock, LockFailure> FileLock::acquire(
    const std::filesystem::path& dir, std::string_view name, const LockRequest& request, bool* waited) {
    namespace fs = std::filesystem;
    if (waited) *waited = false;
    contention_point();
    std::error_code ec;
    const auto file = dir / std::string(name);
    const auto start = std::chrono::steady_clock::now();
    const auto limit = request.bounded ? wait_limit() : std::nullopt;
    auto pause = std::chrono::milliseconds(20);
    auto reportAt = next_report(std::chrono::milliseconds(0));
    bool reported = false;
    bool heldOnce = false;
    for (;;) {
        // Before each try: a collection may have removed the entry since the last.
        fs::create_directories(dir, ec);
        const auto attempt = native::lock_file(file, request.shared);
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start);
        if (attempt.handle != -1) {
            if (heldOnce) g_waitedMs += elapsed.count();
            const auto record = dir / (std::string(name) + ".owner");
            (void)write_replacing(record, owner_record(request.doing));
            return FileLock{attempt.handle};
        }
        if (!attempt.held && !(attempt.transient && !ec && elapsed < std::chrono::seconds(2)))
            return std::unexpected(LockFailure{.kind = LockFailure::Kind::Unavailable, .file = file,
                                               .resource = request.resource, .reason = attempt.reason,
                                               .remedy = attempt.remedy, .waited = elapsed});
        if (attempt.held) {
            heldOnce = true;
            if (waited) *waited = true;
        }
        // Before the limit is asked: a thread woken late finds both passed, and the wait was one that is reported.
        if (attempt.held && elapsed >= reportAt) {
            report({.resource = request.resource, .file = file, .record = holder(dir, name),
                    .waited = elapsed, .first = !reported});
            reported = true;
            reportAt = next_report(elapsed);
        }
        if (attempt.held && limit && elapsed >= *limit) {
            g_waitedMs += elapsed.count();
            return std::unexpected(LockFailure{.kind = LockFailure::Kind::Exceeded, .file = file,
                                               .resource = request.resource,
                                               .record = holder(dir, name),
                                               .limitSource = wait_limit_source(), .waited = elapsed});
        }
        std::this_thread::sleep_for(pause);
        pause = (std::min)(pause * 2, std::chrono::milliseconds(200));   // parenthesised: <windows.h> defines min
    }
}

std::string FileLock::holder(const std::filesystem::path& dir, std::string_view name) {
    return read_whole(dir / (std::string(name) + ".owner")).value_or("");
}

namespace {
// The turns this thread holds, by lock: how deeply, and the lock.
struct HeldTurn { int depth = 0; std::optional<FileLock> lock; };
std::map<std::string, HeldTurn>& held_turns() {
    thread_local std::map<std::string, HeldTurn> turns;
    return turns;
}
}  // namespace

Turn::Turn(const std::filesystem::path& dir, std::string_view name, const LockRequest& request, bool* waited) {
    if (waited) *waited = false;
    // A state not yet made has its directory made here when the directory
    // above it exists (a home's first install, before the provider wrote its
    // state); a relative or unrooted directory names no state, and gives no turn.
    std::error_code ec;
    if (!dir.is_absolute() || !std::filesystem::is_directory(dir.parent_path(), ec)) return;
    std::filesystem::create_directory(dir, ec);
    key_ = (dir / std::string(name)).lexically_normal().generic_string();
    auto& t = held_turns()[key_];
    if (t.depth++ > 0) return;
    auto lock = FileLock::acquire(dir, name, request, waited);
    if (lock) {
        t.lock = std::move(*lock);
        return;
    }
    // Not held: the writer refuses with why, rather than writing alone.
    failure_ = lock.error();
    held_turns().erase(key_);
    key_.clear();
}

Turn::~Turn() {
    if (key_.empty()) return;
    auto& turns = held_turns();
    if (auto it = turns.find(key_); it != turns.end() && --it->second.depth == 0) turns.erase(it);
}

// A refusal another program's hold on the file explains, which a moment
// later may not be there: Windows refuses an open or a rename while another
// program holds the file, or while a rename over it leaves the replaced copy
// pending deletion (a sharing violation, or access denied). Elsewhere these
// answers are final, and cost the failing call the wait.
namespace {
bool refused_for_now(const mcpplibs::os::error& e) {
    return e.code == mcpplibs::os::errc::again || e.code == mcpplibs::os::errc::permission;
}
}  // namespace

bool replace_file(const std::filesystem::path& source, const std::filesystem::path& destination,
                  std::error_code& ec) {
    // Windows refuses the rename while another program holds the destination
    // open (a sharing violation): an editor, a virus scanner, or another mcpp
    // reading config.toml, which holds it for the length of one read. Tries
    // with a pause that starts short and grows to 20 ms, for two seconds, then
    // the failure. A longer pause lost to readers that hold the file most of
    // the time: programs started at once on a loaded Windows runner each read
    // config.toml, and a writer that tried a dozen times in two seconds found
    // it held at each (unit Config/ConfigValueIsReplacedWhole, 2026-11-14).
    return replace_file_within(source, destination, ec, std::chrono::seconds{2});
}

bool is_set_aside(std::string_view name) {
    const auto at = name.rfind(".old-");
    if (at == std::string_view::npos || at == 0) return false;
    const auto number = name.substr(at + 5);
    return !number.empty() && std::ranges::all_of(number, [](char c) { return c >= '0' && c <= '9'; });
}

bool drop_set_aside(const std::filesystem::path& file) {
    std::error_code ec;
    const auto name = mcpplibs::os::fs::utf8(file.filename()) + ".old-";
    const auto dir = file.has_parent_path() ? file.parent_path() : std::filesystem::path(".");
    std::vector<std::filesystem::path> found;
    for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        if (const auto other = mcpplibs::os::fs::utf8(it->path().filename()); other.starts_with(name) && is_set_aside(other))
            found.push_back(it->path());
    // One a program that runs holds is kept.
    return std::ranges::count_if(found, [](auto const& f) { std::error_code e; return !std::filesystem::remove(f, e); }) == 0;
}

std::filesystem::path set_aside(const std::filesystem::path& file) {
    drop_set_aside(file);
    std::error_code ec;
    if (!std::filesystem::exists(file, ec)) return {};
    for (int n = 1; n < 10000; ++n) {
        auto aside = file;
        aside += std::format(".old-{}", n);
        if (std::filesystem::exists(aside, ec)) continue;
        std::filesystem::rename(file, aside, ec);
        return ec ? std::filesystem::path{} : aside;
    }
    return {};
}

bool replace_file_within(const std::filesystem::path& source, const std::filesystem::path& destination,
                         std::error_code& ec, std::chrono::milliseconds patience) {
    const auto deadline = std::chrono::steady_clock::now() + patience;
    auto delay = std::chrono::milliseconds{1};
    for (;;) {
        const auto r = mcpplibs::os::fs::rename(source, destination, true);
        if (r) { ec.clear(); return true; }
        if (!refused_for_now(r.error()) || std::chrono::steady_clock::now() + delay > deadline) {
            ec = std::make_error_code(r.error().code == mcpplibs::os::errc::not_found
                                          ? std::errc::no_such_file_or_directory
                                          : std::errc::permission_denied);
            return false;
        }
        std::this_thread::sleep_for(delay);
        delay = std::min(delay * 2, std::chrono::milliseconds{20});
    }
}

bool write_replacing(const std::filesystem::path& path, std::string_view text) {
    std::error_code ec;
    // A link (a config.toml a dotfile manager keeps elsewhere) is written
    // through: the file it names is replaced, and the link stays.
    auto file = path;
    if (std::filesystem::is_symlink(path, ec)) file = mcpp::libs::path_identity::resolved(path);
    std::filesystem::create_directories(file.parent_path(), ec);
    auto tmp = file;
    tmp += std::format(".{:x}.tmp", std::random_device{}());
    {
        // The bytes as given: a text-mode stream on Windows writes each `\n`
        // as `\r\n`, and a reader that looks for `\n` (write_config_value)
        // no longer finds the line it wrote.
        std::ofstream os(tmp, std::ios::binary);
        if (!os) return false;
        os << text;
        if (!os.flush()) {
            os.close();
            std::filesystem::remove(tmp, ec);
            return false;
        }
    }
    // The replaced file's permissions carry over (a config.toml kept private).
    if (const auto st = std::filesystem::status(file, ec); !ec && std::filesystem::exists(st))
        std::filesystem::permissions(tmp, st.permissions(), std::filesystem::perm_options::replace, ec);
    if (!replace_file(tmp, file, ec)) {
        std::filesystem::remove(tmp, ec);
        return false;
    }
    return true;
}

std::optional<std::string> read_whole(const std::filesystem::path& file) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{2};
    auto delay = std::chrono::milliseconds{5};
    for (;;) {
        // Through mcpplibs.os, whose Windows open shares the file for reading,
        // writing and deletion: a writer's rename over it is not refused for
        // this reader's sake, as it was for a std::ifstream's.
        auto text = mcpplibs::os::fs::read(file);
        if (text) return std::move(*text);
        // The refusal is read from the open's own error, not from a second
        // question: while a writer renames over the file, Windows answers the
        // reader's open and the query of the name alike with a refusal (the
        // copy being replaced is pending deletion), and a reader that took the
        // query's failure for absence gave up within the rename (unit
        // Config/ConfigValueIsReplacedWhole, 2026-11-14).
        if (!refused_for_now(text.error()) || std::chrono::steady_clock::now() + delay > deadline)
            return std::nullopt;
        std::this_thread::sleep_for(delay);
        delay = std::min(delay * 2, std::chrono::milliseconds{200});
    }
}

std::string untrusted_because(const std::filesystem::path& dir) {
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec)) return "it is not a directory";
    switch (mcpplibs::os::fs::owner_of(dir)) {
        case mcpplibs::os::fs::owner::this_user:    return {};
        case mcpplibs::os::fs::owner::another_user: return "it belongs to another user";
        case mcpplibs::os::fs::owner::unknown:      return "its owner cannot be read";
        case mcpplibs::os::fs::owner::system:
            return mcpplibs::os::fs::writable(dir) ? "it belongs to the system and this user can write it"
                                                   : std::string{};
    }
    return {};
}

bool mark_used(const std::filesystem::path& recordFile) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const auto now = fs::file_time_type::clock::now();
    const auto was = fs::last_write_time(recordFile, ec);
    if (ec || now - was < std::chrono::minutes(10)) return false;
    fs::last_write_time(recordFile, now, ec);
    return !ec;
}

}  // namespace mcpp::home
