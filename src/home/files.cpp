// mcpp.home.files: the waiting, the owner record and the trust rule over
// mcpplibs.os; the lock itself is each system's (src/native/<system>).
module mcpp.home.files;

import std;
import mcpplibs.os.fs;
import mcpplibs.os.env;
import mcpplibs.os.process;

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
    fs::create_directories(dir, ec);
    const auto file = dir / std::string(name);
    const auto start = std::chrono::steady_clock::now();
    const auto limit = request.bounded ? wait_limit() : std::nullopt;
    auto pause = std::chrono::milliseconds(20);
    auto reportAt = next_report(std::chrono::milliseconds(0));
    bool reported = false;
    bool heldOnce = false;
    for (;;) {
        const auto attempt = native::lock_file(file, request.shared);
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start);
        if (attempt.handle != -1) {
            if (heldOnce) g_waitedMs += elapsed.count();
            const auto record = dir / (std::string(name) + ".owner");
            (void)write_replacing(record, owner_record(request.doing));
            return FileLock{attempt.handle};
        }
        if (!attempt.held && !(attempt.transient && elapsed < std::chrono::seconds(2)))
            return std::unexpected(LockFailure{.kind = LockFailure::Kind::Unavailable, .file = file,
                                               .resource = request.resource, .reason = attempt.reason,
                                               .remedy = attempt.remedy, .waited = elapsed});
        if (attempt.held) {
            heldOnce = true;
            if (waited) *waited = true;
        }
        if (attempt.held && limit && elapsed >= *limit) {
            g_waitedMs += elapsed.count();
            return std::unexpected(LockFailure{.kind = LockFailure::Kind::Exceeded, .file = file,
                                               .resource = request.resource,
                                               .record = holder(dir, name),
                                               .limitSource = wait_limit_source(), .waited = elapsed});
        }
        if (attempt.held && elapsed >= reportAt) {
            report({.resource = request.resource, .file = file, .record = holder(dir, name),
                    .waited = elapsed, .first = !reported});
            reported = true;
            reportAt = next_report(elapsed);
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
    if (std::filesystem::is_symlink(path, ec))
        if (auto target = std::filesystem::canonical(path, ec); !ec) file = std::move(target);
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

void mark_used(const std::filesystem::path& recordFile) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const auto now = fs::file_time_type::clock::now();
    const auto was = fs::last_write_time(recordFile, ec);
    if (ec || now - was < std::chrono::hours(12)) return;
    fs::last_write_time(recordFile, now, ec);
}

}  // namespace mcpp::home
