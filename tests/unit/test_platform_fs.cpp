
import std;
import mcpplibs.mtest;
import mcpplibs.os.platform;
import mcpplibs.os.fs;
import mcpp.invocation;
import mcpp.home.files;

using namespace mcpplibs::mtest;

namespace {

struct TempDir {
    std::filesystem::path path = std::filesystem::temp_directory_path()
        / std::format("mcpp-platform-fs-{}",
                      std::chrono::steady_clock::now().time_since_epoch().count());

    TempDir() { std::filesystem::create_directories(path); }

    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

void write_file(const std::filesystem::path& path, std::string_view text) {
    std::ofstream out(path);
    out << text;
}

std::string read_file(const std::filesystem::path& path) {
    std::ifstream in(path);
    return {std::istreambuf_iterator<char>(in), {}};
}

UTest replace_file_atomically_replaces_existing_file{"PlatformFs/ReplaceFileAtomicallyReplacesExistingFile", [] {
    TempDir temp;
    auto source = temp.path / "new.tmp";
    auto destination = temp.path / "compile_commands.json";
    write_file(source, "new");
    write_file(destination, "old");

    std::error_code ec;
    expect(bool(mcpp::home::replace_file(source, destination, ec)))
        << ec.message();
    expect(!std::filesystem::exists(source));
    expect(eq(read_file(destination), "new"));
}};

UTest replace_failure_keeps_existing_destination{"PlatformFs/ReplaceFailureKeepsExistingDestination", [] {
    TempDir temp;
    auto destination = temp.path / "compile_commands.json";
    write_file(destination, "last-known-good");

    std::error_code ec;
    expect(!mcpp::home::replace_file(
        temp.path / "missing.tmp", destination, ec));
    expect(bool(ec));
    expect(eq(read_file(destination), "last-known-good"));
}};

} // namespace

// ── extended_length (mcpp#641, item 3) ────────────────────────────────────

// Outside Windows there is no path limit of this kind, so the helper is the
// identity: a relative path stays relative and nothing is spelled differently.
UTest extended_length_is_the_identity_outside_windows{"PlatformFs/ExtendedLengthIsTheIdentityOutsideWindows", [] {
    if constexpr (mcpplibs::os::is_windows) {
        skip("the Windows branch is covered by the spelling tests");
    } else {
        const std::filesystem::path rel{"obj/pkg/__pkg/dep/a.cpp.ddi"};
        expect(eq(mcpplibs::os::fs::extended(rel), rel));
        const std::filesystem::path abs{"/tmp/x/../y"};
        expect(eq(mcpplibs::os::fs::extended(abs), abs));
        expect(mcpplibs::os::fs::extended({}).empty());
    }
}};

// The Windows rule, as a pure function, so every host tests it.
UTest windows_extended_length_spells_a_drive_path{"PlatformFs/WindowsExtendedLengthSpellsADrivePath", [] {
    using mcpplibs::os::fs::windows_extended;
    expect(eq(mcpplibs::os::fs::windows_extended("C:/Users/runner/.mcpp/obj/a.ddi"), "\\\\?\\C:\\Users\\runner\\.mcpp\\obj\\a.ddi"));
    // `.` and `..` are resolved lexically, because the prefix turns their
    // processing off; `..` does not climb above the drive.
    expect(eq(mcpplibs::os::fs::windows_extended("C:\\a\\.\\b\\..\\c\\"), "\\\\?\\C:\\a\\c"));
    expect(eq(mcpplibs::os::fs::windows_extended("C:/../../x"), "\\\\?\\C:\\x"));
    expect(eq(mcpplibs::os::fs::windows_extended("D:/"), "\\\\?\\D:\\"));
}};

UTest windows_extended_length_spells_a_unc_path{"PlatformFs/WindowsExtendedLengthSpellsAUncPath", [] {
    using mcpplibs::os::fs::windows_extended;
    expect(eq(mcpplibs::os::fs::windows_extended("//server/share/dir/../f.o"), "\\\\?\\UNC\\server\\share\\f.o"));
    // `..` does not climb above the share.
    expect(eq(mcpplibs::os::fs::windows_extended("\\\\server\\share\\..\\..\\f"), "\\\\?\\UNC\\server\\share\\f"));
}};

UTest windows_extended_length_leaves_prefixed_and_relative_paths_alone{"PlatformFs/WindowsExtendedLengthLeavesPrefixedAndRelativePathsAlone", [] {
    using mcpplibs::os::fs::windows_extended;
    // Idempotent: a path handed on to a child process is converted again there.
    expect(eq(mcpplibs::os::fs::windows_extended("\\\\?\\C:\\a\\b"), "\\\\?\\C:\\a\\b"));
    expect(eq(mcpplibs::os::fs::windows_extended("\\\\.\\pipe\\x"), "\\\\.\\pipe\\x"));
    expect(eq(mcpplibs::os::fs::windows_extended("obj/a.ddi"), "obj/a.ddi"));
    expect(eq(mcpplibs::os::fs::windows_extended(""), ""));
}};

// A NAME THE SHELL ANSWERS FOR ITSELF still resolves to the program on PATH.
// `command -v true` prints `true`, because a shell runs its own builtin, and
// the path is then found by walking PATH (mcpp#755: a bare-name payload
// override of such a name was refused as "not found on PATH" on a machine
// carrying /usr/bin/true).
UTest which_resolves_a_name_that_is_also_a_shell_builtin{"PlatformFs/WhichResolvesANameThatIsAlsoAShellBuiltin", [] {
#if defined(_WIN32)
    skip("`where` reports programs only; the shell answers nothing");
#else
    std::error_code ec;
    if (!std::filesystem::is_regular_file("/usr/bin/true", ec)
        && !std::filesystem::is_regular_file("/bin/true", ec))
        skip("this host has no `true` program to find");
    const auto found = mcpp::invocation::which("true");
    expect(fatal(found.has_value()));
    expect(eq(found->filename(), "true"));
    if (auto&& failed = expect(std::filesystem::is_regular_file(*found, ec)); !failed) failed << found->string();
#endif
}};

UTest which_still_answers_nothing_for_a_name_no_host_has{"PlatformFs/WhichStillAnswersNothingForANameNoHostHas", [] {
    expect(!(mcpp::invocation::which("mcpp-no-such-program-7c25d9f6").has_value()));
}};

// THE STATE TURN (mcpp::home::Turn): one holder at a time across threads, as across processes, and
// a holder that takes the turn again nests in it. A turn reached through a link to its directory is
// the same turn.
UTest a_turn_is_held_once_and_nests{"PlatformFs/ATurnIsHeldOnceAndNests", [] {
    TempDir dir;
    std::atomic<bool> inside{false};
    std::atomic<int> overlaps{0};
    auto hold = [&](bool* waited) {
        mcpp::home::Turn outer(dir.path, ".turn", {.resource = "the test's turn", .doing = "test"}, waited);
        {
            mcpp::home::Turn inner(dir.path, ".turn", {.resource = "the test's turn", .doing = "test"});
            if (inside.exchange(true)) ++overlaps;
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            inside = false;
        }
    };
    bool firstWaited = true, secondWaited = false;
    std::jthread first([&] { hold(&firstWaited); });
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    std::jthread second([&] { hold(&secondWaited); });
    first.join();
    second.join();
    expect(eq(overlaps.load(), 0)) << "two holders held the turn at once";
    expect(!firstWaited) << "the first holder reports a wait it did not have";
    expect(secondWaited) << "the second holder does not report the wait";

    std::error_code ec;
    const auto link = dir.path.parent_path() / (dir.path.filename().string() + "-link");
    std::filesystem::create_directory_symlink(dir.path, link, ec);
    if (ec) return;
    bool linkedWaited = false;
    {
        std::optional<mcpp::home::Turn> held;
        held.emplace(dir.path, ".turn", mcpp::home::LockRequest{.resource = "the test's turn", .doing = "test"});
        std::jthread other([&] {
            mcpp::home::Turn through(std::filesystem::canonical(link), ".turn",
                                     {.resource = "the test's turn", .doing = "test"}, &linkedWaited);
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        held.reset();
        other.join();
    }
    std::filesystem::remove(link, ec);
    expect(linkedWaited) << "a turn reached through a link was not the same turn";
}};

// THE ONE WAIT (design 2026-11-27 §3.7): a wait for a lock another holder holds is reported, first
// with everything and then one line at a time, and ends at the limit with the holder's record; a
// file that cannot be locked at all is refused at once, never waited for.
UTest a_wait_is_reported_and_ends_at_its_limit{"PlatformFs/AWaitIsReportedAndEndsAtItsLimit", [] {
    TempDir dir;
    std::vector<mcpp::home::WaitReport> reports;
    std::mutex m;
    mcpp::home::set_wait_reporter([&](const mcpp::home::WaitReport& r) {
        std::lock_guard g(m);
        reports.push_back(r);
    });
    auto held = mcpp::home::FileLock::acquire(dir.path, ".lock", {.resource = "the test's lock", .doing = "holding"});
    expect(fatal(held.has_value()));
    mcpp::home::state_wait_limit(mcpp::home::WaitSource::Override, std::chrono::milliseconds(700), "--lock-wait");
    // Another open file description of the same file: flock and LockFileEx exclude it as they
    // exclude another process.
    std::expected<mcpp::home::FileLock, mcpp::home::LockFailure> second = std::unexpected(mcpp::home::LockFailure{});
    std::jthread other([&] {
        second = mcpp::home::FileLock::acquire(dir.path, ".lock", {.resource = "the test's lock", .doing = "waiting"});
    });
    other.join();
    mcpp::home::state_wait_limit(mcpp::home::WaitSource::Override, std::nullopt, "");
    mcpp::home::set_wait_reporter({});
    expect(fatal(!second.has_value()));
    expect(second.error().kind == mcpp::home::LockFailure::Kind::Exceeded);
    expect(eq(second.error().token(), std::string_view("lock-wait-exceeded")));
    expect(second.error().message().find("the limit --lock-wait states") != std::string::npos) << second.error().message();
    expect(second.error().message().find("doing=") == std::string::npos);
    expect(fatal(!reports.empty())) << "the wait was not reported";
    expect(reports.front().first);
    expect(eq(reports.front().resource, std::string("the test's lock")));
    expect(mcpp::home::parse_holder(reports.front().record).doing == "holding") << reports.front().record;
}};

UTest a_wait_limit_is_read_by_tier{"PlatformFs/AWaitLimitIsReadByTier", [] {
    using mcpp::home::WaitSource;
    expect(eq(mcpp::home::parse_wait("30s")->count(), 30'000));
    expect(eq(mcpp::home::parse_wait("2m")->count(), 120'000));
    expect(eq(mcpp::home::parse_wait("500ms")->count(), 500));
    expect(eq(mcpp::home::parse_wait("0")->count(), 0));
    expect(!mcpp::home::parse_wait("soon").has_value());
    expect(!mcpp::home::parse_wait("5 s").has_value());
    mcpp::home::state_wait_limit(WaitSource::Machine, std::chrono::milliseconds(3000), "config");
    mcpp::home::state_wait_limit(WaitSource::Project, std::chrono::milliseconds(2000), "project");
    expect(eq(mcpp::home::wait_limit()->count(), 2000));
    expect(eq(mcpp::home::wait_limit_source(), std::string("project")));
    mcpp::home::state_wait_limit(WaitSource::Override, std::chrono::milliseconds(1000), "--lock-wait");
    expect(eq(mcpp::home::wait_limit()->count(), 1000));
    for (auto w : {WaitSource::Override, WaitSource::Project, WaitSource::Machine})
        mcpp::home::state_wait_limit(w, std::nullopt, "");
    expect(!mcpp::home::wait_limit().has_value());
}};

UTest a_lock_whose_directory_goes_meanwhile_is_taken{"PlatformFs/ALockWhoseDirectoryGoesMeanwhileIsTaken", [] {
    // A collection removes a cache entry between the making of its directory and the open of its lock
    // file, and two builds make the file at one moment: neither is a file that cannot be locked.
    // Windows keeps a directory with an open file, so nothing goes there.
    if constexpr (mcpplibs::os::is_windows) return;
    TempDir dir;
    const auto entry = dir.path / "entry";
    const auto take = [&] {
        auto r = mcpp::home::FileLock::acquire(entry, ".lock", {.resource = "the test's lock"});
        return r ? std::string{} : r.error().message();
    };
    std::string refused;
    {
        // One removal for each taking, so the second try finds nothing in its way: the directory goes
        // while it is empty, which is between its making and the open.
        std::atomic<int> round{0};
        std::jthread collection([&](std::stop_token ends) {
            std::error_code ec;
            for (int removed = 0; !ends.stop_requested();) {
                const int now = round.load();
                if (now != removed && std::filesystem::remove(entry, ec)) removed = now;
            }
        });
        for (int i = 1; i <= 40 && refused.empty(); ++i) {
            std::error_code ec;
            std::filesystem::remove_all(entry, ec);
            round = i;
            refused = take();
        }
    }
    expect(refused.empty()) << "beside a collection: " << refused;
    for (int i = 0; i < 60 && refused.empty(); ++i) {
        std::error_code ec;
        std::filesystem::remove_all(entry, ec);
        std::array<std::string, 2> answers;
        {
            std::barrier start(2);
            std::jthread one([&] { start.arrive_and_wait(); answers[0] = take(); });
            std::jthread two([&] { start.arrive_and_wait(); answers[1] = take(); });
        }
        refused = answers[0] + answers[1];
    }
    expect(refused.empty()) << "two at one moment: " << refused;
}};

UTest a_file_that_cannot_be_locked_is_refused_at_once{"PlatformFs/AFileThatCannotBeLockedIsRefusedAtOnce", [] {
    // Windows grants an administrator what the permissions here would deny; the refusal by the
    // system's own words is the same code on every system.
    if constexpr (mcpplibs::os::is_windows) return;
    TempDir dir;
    { std::ofstream(dir.path / ".lock") << ""; }
    std::filesystem::permissions(dir.path / ".lock", std::filesystem::perms::none);
    // A user that reads every file (root) opens it anyway: nothing to observe.
    if (std::ifstream(dir.path / ".lock")) return;
    const auto start = std::chrono::steady_clock::now();
    auto r = mcpp::home::FileLock::acquire(dir.path, ".lock", {.resource = "the test's lock"});
    expect(std::chrono::steady_clock::now() - start < std::chrono::seconds(1)) << "it waited";
    expect(fatal(!r.has_value()));
    expect(r.error().kind == mcpp::home::LockFailure::Kind::Unavailable);
    expect(eq(r.error().token(), std::string_view("lock-unavailable")));
    expect(!r.error().reason.empty());
    expect(!r.error().remedy.empty());
    std::filesystem::permissions(dir.path / ".lock", std::filesystem::perms::owner_all);
}};
