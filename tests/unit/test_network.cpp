
import std;
import mcpplibs.mtest;
import mcpp.provider;
import mcpp.provider.xlings;
import mcpp.provider.network;
import mcpplibs.os.platform;
import mcpp.invocation;
import mcpp.run;

using namespace mcpplibs::mtest;

namespace {
struct NetworkFixture {
    std::filesystem::path dir = std::filesystem::temp_directory_path()
        / std::format("mcpp-network-{}", std::chrono::steady_clock::now().time_since_epoch().count());
    mcpp::provider::Location env;
    NetworkFixture(std::string_view script) {
        std::filesystem::create_directories(dir);
        env = {dir / "provider", dir, {}};
        std::ofstream(env.binary) << R"SH(#!/bin/sh
touch "$XLINGS_HOME/invoked"
if [ "$2" = "--version" ]; then
    echo '{"version":"9999.1.1.1","features":["network_diagnostics","read_only_queries"]}'
    exit 0
fi
)SH" << script;
        std::filesystem::permissions(env.binary, std::filesystem::perms::owner_all);
    }
    ~NetworkFixture() { std::error_code ec; std::filesystem::remove_all(dir, ec); }
};
}

UTest offline_never_invokes_the_provider{"NetworkCheck/OfflineNeverInvokesTheProvider", [] {
    if constexpr (mcpplibs::os::is_windows) skip("POSIX subprocess fixture");
    NetworkFixture f(R"SH(touch "$XLINGS_HOME/invoked"
exit 1
)SH");
    {
        mcpp::invocation::ScopedEnv online("MCPP_OFFLINE", "0");
        expect(eq(mcpp::provider::xlings::network_check(f.env, std::chrono::seconds(1)).status, "unsupported"));
        expect(fatal(std::filesystem::exists(f.dir / "invoked")));
        std::filesystem::remove(f.dir / "invoked");
    }
    mcpp::invocation::ScopedEnv offline("MCPP_OFFLINE", "1");
    const auto result = mcpp::provider::xlings::network_check(f.env, std::chrono::milliseconds(100));
    expect(eq(result.status, "offline"));
    expect(!std::filesystem::exists(f.dir / "invoked"));
}};

UTest discovery_and_probes_share_one_deadline{"NetworkCheck/DiscoveryAndProbesShareOneDeadline", [] {
    if constexpr (mcpplibs::os::is_windows) skip("POSIX subprocess fixture");
    NetworkFixture f(R"SH(
if [ "$2" = "network_endpoints" ]; then
    echo '{"kind":"data","dataKind":"network_endpoints","payload":{"endpoints":[{"url":"https://one.invalid"},{"url":"https://two.invalid"},{"url":"https://three.invalid"},{"url":"https://four.invalid"},{"url":"https://five.invalid"}]}}'
else
    sleep 1000
fi
)SH");
    mcpp::invocation::ScopedEnv offline("MCPP_OFFLINE", "0");
    const auto start = std::chrono::steady_clock::now();
    const auto result = mcpp::provider::xlings::network_check(f.env, std::chrono::milliseconds(400));
    expect(lt(std::chrono::steady_clock::now() - start, std::chrono::seconds(2)));
    expect(fatal(eq(result.endpoints.size(), 5u)));
    for (const auto& e : result.endpoints) expect(eq(e.status, "timeout"));
}};

UTest malformed_provider_data_does_not_escape_diagnosis{"NetworkCheck/MalformedProviderDataDoesNotEscapeDiagnosis", [] {
    if constexpr (mcpplibs::os::is_windows) skip("POSIX subprocess fixture");
    NetworkFixture f(R"SH(
if [ "$2" = "network_endpoints" ]; then
    echo '{"kind":"data","dataKind":"network_endpoints","payload":{"endpoints":[{"url":"https://one.invalid"}]}}'
else
    echo '{"kind":"data","dataKind":"network_probe","payload":{"reachable":"wrong-type"}}'
fi
)SH");
    mcpp::invocation::ScopedEnv offline("MCPP_OFFLINE", "0");
    const auto result = mcpp::provider::xlings::network_check(f.env, std::chrono::seconds(1));
    expect(fatal(eq(result.endpoints.size(), 1u)));
    expect(eq(result.endpoints.front().status, "invalid_response"));
}};

UTest heartbeats_cannot_keep_a_byte_stalled_download_alive{"NetworkCheck/HeartbeatsCannotKeepAByteStalledDownloadAlive", [] {
    using namespace std::chrono;
    mcpp::provider::xlings::DownloadWatchdog watchdog(seconds(30));
    const auto start = steady_clock::now();
    mcpp::provider::BootstrapProgress p;
    p.files.push_back({.name = "tool", .started = true, .sourceAttempt = 1});
    watchdog.observe(p, start);
    watchdog.observe(p, start + seconds(29)); // repeated protocol sample
    expect(bool(watchdog.expired(start + seconds(30))));
    p.files.front().downloadedBytes = 1;
    watchdog.observe(p, start + seconds(30));
    expect(!(watchdog.expired(start + seconds(59))));
    p.files.front().sourceAttempt = 2;
    p.files.front().downloadedBytes = 0;
    watchdog.observe(p, start + seconds(60));
    expect(!(watchdog.expired(start + seconds(89))));
    p.files.front().finished = true;
    watchdog.observe(p, start + seconds(90));
    expect(!(watchdog.expired(start + hours(3))));
}};

// xlings leaves a source that sent no byte for kSourceIdleTimeout and reports
// the next one; mcpp's own bound is longer, so the next source is reached.
// With the two equal, a source that connected and then sent nothing stopped the
// install at attempt 1 (CI, 2026-11-02).
UTest a_silent_source_is_left_before_the_install_stops{"NetworkCheck/ASilentSourceIsLeftBeforeTheInstallStops", [] {
    using namespace std::chrono;
    namespace x = mcpp::provider::xlings;
    static_assert(x::kSourceConnectTimeout < x::kSourceIdleTimeout);
    static_assert(x::kSourceIdleTimeout < x::kDownloadStallTimeout);
    x::DownloadWatchdog watchdog;
    const auto start = steady_clock::now();
    const auto left = start + x::kSourceIdleTimeout + seconds(1);
    mcpp::provider::BootstrapProgress p;
    p.files.push_back({.name = "pkg", .started = true, .sourceAttempt = 1});
    watchdog.observe(p, start);
    expect(!watchdog.expired(left));
    p.files.front().sourceAttempt = 2;
    watchdog.observe(p, left);
    expect(!watchdog.expired(left + x::kSourceIdleTimeout));
    expect(bool(watchdog.expired(left + x::kDownloadStallTimeout)));
}};

UTest another_download_cannot_renew_a_stalled_files_budget{"NetworkCheck/AnotherDownloadCannotRenewAStalledFilesBudget", [] {
    using namespace std::chrono;
    namespace x = mcpp::provider::xlings;
    const auto start = steady_clock::now();
    x::InstallDeadline deadline(seconds(120), seconds(45), start);
    deadline.observe(R"({"kind":"data","dataKind":"download_progress","payload":{"stream":"install:1","files":[{"name":"stalled","started":true,"finished":false,"sourceAttempt":1,"downloadedBytes":0},{"name":"healthy","started":true,"finished":false,"sourceAttempt":1,"downloadedBytes":1}]}})", start);
    deadline.observe(R"({"kind":"data","dataKind":"download_progress","payload":{"stream":"install:1","files":[{"name":"stalled","started":true,"finished":false,"sourceAttempt":1,"downloadedBytes":0},{"name":"healthy","started":true,"finished":false,"sourceAttempt":1,"downloadedBytes":100}]}})", start + seconds(44));
    expect(!(deadline.expired(start + seconds(44))));
    expect(eq(deadline.failure_reason(start + seconds(45)), "download 'stalled' made no byte progress or source change for 45s (attempt 1)"));
    deadline.observe(R"({"kind":"data","dataKind":"download_progress","payload":{"stream":"install:1","files":[{"name":"stalled","started":true,"finished":false,"sourceAttempt":2,"downloadedBytes":0},{"name":"healthy","started":true,"finished":true,"sourceAttempt":1,"downloadedBytes":100}]}})", start + seconds(46));
    expect(deadline.failure_reason(start + seconds(90)).empty());
    expect(eq(deadline.failure_reason(start + seconds(91)), "download 'stalled' made no byte progress or source change for 45s (attempt 2)"));
    deadline.observe(R"({"kind":"data","dataKind":"download_progress","payload":{"stream":"install:1","files":[{"name":"stalled","started":true,"finished":true,"sourceAttempt":2,"downloadedBytes":1}]}})", start + seconds(92));
    expect(deadline.failure_reason(start + hours(1)).empty());
}};

UTest a_queued_files_budget_starts_when_it_becomes_active{"NetworkCheck/AQueuedFilesBudgetStartsWhenItBecomesActive", [] {
    using namespace std::chrono;
    namespace x = mcpp::provider::xlings;
    const auto start = steady_clock::now();
    x::DownloadWatchdog watchdog(seconds(45));
    mcpp::provider::BootstrapProgress progress;
    progress.files.push_back({.name = "queued", .started = false});
    watchdog.observe(progress, start);
    expect(!(watchdog.expired(start + seconds(96))));
    // Neither bytes nor sourceAttempt changes when the worker obtains a slot.
    progress.files.front().started = true;
    watchdog.observe(progress, start + seconds(96));
    expect(!(watchdog.expired(start + seconds(140))));
    expect(eq(watchdog.failure_reason(start + seconds(141)), "download 'queued' made no byte progress or source change for 45s (attempt 0)"));
    progress.files.front().sourceAttempt = 1;
    watchdog.observe(progress, start + seconds(142));
    expect(!(watchdog.expired(start + seconds(186))));
    progress.files.front().finished = true;
    watchdog.observe(progress, start + seconds(187));
    expect(!(watchdog.expired(start + hours(1))));
}};

UTest progress_cancellation_is_polled_while_output_continues{"NetworkProcess/ProgressCancellationIsPolledWhileOutputContinues", [] {
    using namespace std::chrono;
    const auto start = steady_clock::now();
    const auto cmd = mcpplibs::os::is_windows
        ? "for /L %i in (1,1,10000000) do @echo heartbeat"
        : "while :; do echo heartbeat; done";
    int lines = 0;
    bool stopped = false;
    const auto sh = mcpp::run::shell(cmd);
    stopped = mcpp::run::execute(sh.argv, {
        .total = seconds(5), .idle = seconds(2),
        .on_line = [&](std::string_view) { ++lines; },
        .should_stop = [&] { return steady_clock::now() - start >= milliseconds(200); },
        .one_string = sh.one_string }).timed_out;
    expect(bool(stopped));
    expect(gt(lines, 0));
    expect(lt(steady_clock::now() - start, seconds(3)));
}};

UTest index_preparation_is_bounded_before_the_first_download_event{"NetworkCheck/IndexPreparationIsBoundedBeforeTheFirstDownloadEvent", [] {
    using namespace std::chrono;
    const auto start = steady_clock::now();
    mcpp::provider::xlings::InstallDeadline deadline(seconds(120), seconds(30), start);
    deadline.observe(R"({"kind":"heartbeat","ts":100})", start + seconds(119));
    expect(bool(deadline.expired(start + seconds(120))));
    deadline.observe(R"({"kind":"progress","phase":"extract","percent":0})", start + seconds(119));
    expect(!(deadline.expired(start + minutes(10))));
}};

UTest legacy_status_and_handshake_do_not_write_the_selected_home{"NetworkCheck/LegacyStatusAndHandshakeDoNotWriteTheSelectedHome", [] {
    const auto dir = std::filesystem::temp_directory_path()
        / std::format("mcpp-legacy-probe-{}", std::chrono::steady_clock::now().time_since_epoch().count());
    struct Cleanup {
        std::filesystem::path dir, previousCwd;
        ~Cleanup() {
            std::error_code ec;
            std::filesystem::current_path(previousCwd, ec);
            std::filesystem::remove_all(dir, ec);
        }
    } cleanup{dir, std::filesystem::current_path()};
    const auto home = dir / "home";
    std::filesystem::create_directories(home);
    const auto binary = dir / (mcpplibs::os::is_windows ? "provider.cmd" : "provider");
    {
        std::ofstream script(binary, std::ios::binary);
        if constexpr (mcpplibs::os::is_windows)
            script << "@echo off\r\necho invoked>>\"%XLINGS_HOME%\\invoked\"\r\necho invoked>metadata-cwd\r\n"
                      "echo {\"version\":\"9999.1.1.1\",\"features\":[]}\r\n";
        else
            script << "#!/bin/sh\necho invoked >> \"$XLINGS_HOME/invoked\"\necho invoked > metadata-cwd\n"
                      "echo '{\"version\":\"9999.1.1.1\",\"features\":[]}'\n";
    }
    std::filesystem::permissions(binary, std::filesystem::perms::owner_all);
    const auto project = dir / "project";
    std::filesystem::create_directories(project);
    std::filesystem::current_path(project);
    mcpp::provider::Location env{binary, home, {}};
    const auto metadata = mcpp::provider::xlings::describe(std::filesystem::relative(binary, project));
    expect(fatal(bool(metadata.answered))) << "the legacy handshake fixture never ran";
    expect(eq(metadata.version, "9999.1.1.1"));
    for (const auto* capability : {"system_status", "payload_status"}) {
        const auto result = mcpp::provider::xlings::call(env, capability, "{}");
        expect(fatal(!result));
        expect(ne(result.error().find("read_only_queries"), std::string::npos));
    }
    mcpp::invocation::ScopedEnv online("MCPP_OFFLINE", "0");
    expect(eq(mcpp::provider::xlings::network_check(env, std::chrono::seconds(1)).status, "unsupported"));
    expect(std::filesystem::is_empty(home)) << "legacy metadata or status touched the selected home";
    expect(std::filesystem::is_empty(project)) << "legacy metadata touched the current project";
}};

UTest bootstrap_requires_download_budgets_and_read_only_queries{"NetworkCheck/BootstrapRequiresDownloadBudgetsAndReadOnlyQueries", [] {
    // The requirement table (design 2026-12-18 §5.4): a machine's xlings is reused only when its
    // handshake names every feature and capability of the table, whatever version it says it is.
    mcpp::provider::ProviderInfo info;
    info.answered = true;
    info.version = "1.0.0";
    for (auto capability : mcpp::provider::xlings::kRequiredCapabilities) info.capabilities.emplace_back(capability);
    for (auto feature : mcpp::provider::xlings::kRequiredFeatures) {
        expect(ne(mcpp::provider::xlings::unmet(info).find(feature), std::string::npos)) << feature;
        info.features.emplace_back(feature);
    }
    expect(mcpp::provider::xlings::unmet(info).empty()) << mcpp::provider::xlings::unmet(info);
    info.capabilities.pop_back();
    expect(ne(mcpp::provider::xlings::unmet(info).find("capability"), std::string::npos));
    // The linked library meets it by construction.
    mcpp::provider::ProviderInfo linked{.version = "2026.12.18.1", .protocol = "libxlings-1", .answered = true};
    expect(mcpp::provider::xlings::unmet(linked).empty());
}};


UTest metadata_and_resource_deadlines_stop_descendants{"NetworkProcess/MetadataAndResourceDeadlinesStopDescendants", [] {
    if constexpr (mcpplibs::os::is_windows) skip("POSIX subprocess fixture");
    const std::string writer = R"SH(
(file="${0%/*}/ticks"; i=0
while [ "$i" -lt 50 ]; do
    printf x >> "$file"
    sleep 0.05
    i=$((i+1))
done) >/dev/null 2>&1 &
wait
)SH";
    mcpp::invocation::ScopedEnv online("MCPP_OFFLINE", "0");
    for (bool metadata : {true, false}) {
        NetworkFixture f("if [ \"$2\" = \"network_endpoints\" ]; then\n"
            "echo '{\"kind\":\"data\",\"dataKind\":\"network_endpoints\",\"payload\":{\"endpoints\":[{\"url\":\"https://one.invalid\"}]}}'\n"
            "else\n" + writer + "fi\n");
        if (metadata) std::ofstream(f.env.binary) << "#!/bin/sh\n" << writer;
        const auto start = std::chrono::steady_clock::now();
        if (metadata)
            expect(!(mcpp::provider::xlings::describe(f.env.binary, std::chrono::milliseconds(500)).answered));
        else {
            const auto report = mcpp::provider::xlings::network_check(f.env, std::chrono::milliseconds(500));
            expect(fatal(eq(report.endpoints.size(), 1u)));
            expect(eq(report.endpoints.front().status, "timeout"));
        }
        expect(lt(std::chrono::steady_clock::now() - start, std::chrono::seconds(2)));
        const auto ticks = f.dir / "ticks";
        expect(fatal(std::filesystem::exists(ticks))) << "the descendant fixture never ran";
        const auto before = std::filesystem::file_size(ticks);
        expect(fatal(gt(before, 0u)));
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        expect(eq(std::filesystem::file_size(ticks), before))
            << (metadata ? "metadata" : "resource") << " deadline left a descendant writing";
    }
}};

// THE MIRROR'S INITIAL VALUE (design 2026-11-27 §3.13.2, items 4 and 5): mainland China's time
// zone gives CN; a zone elsewhere gives GLOBAL whatever the language; a zone that says nothing
// (UTC, unknown) leaves it to the locale's region. The check keeps the prior unless only the
// other region was reached.
UTest the_mirror_is_chosen_by_where_the_user_is{"Network/TheMirrorIsChosenByWhereTheUserIs", [] {
    namespace net = mcpp::provider::network;
    using L = net::Locale;
    auto s = [](const char* v) { return std::optional<std::string>(v); };
    expect(eq(net::prior(L{s("Asia/Shanghai"), s("US")}), std::string_view("CN"))) << "a developer in China with en_US";
    expect(eq(net::prior(L{s("China Standard Time"), std::nullopt}), std::string_view("CN"))) << "Windows' key";
    expect(eq(net::prior(L{s("China Standard Time"), s("HK")}), std::string_view("GLOBAL")))
        << "Windows names Hong Kong's zone as Beijing's: the region decides";
    expect(eq(net::basis(L{s("China Standard Time"), s("CN")}), std::string("region CN (time zone China Standard Time)")));
    expect(eq(net::prior(L{s("America/Los_Angeles"), s("CN")}), std::string_view("GLOBAL"))) << "a zh_CN user abroad";
    expect(eq(net::prior(L{s("Asia/Taipei"), s("TW")}), std::string_view("GLOBAL"))) << "only mainland China";
    expect(eq(net::prior(L{s("UTC"), s("CN")}), std::string_view("CN"))) << "a container in China: the region decides";
    expect(eq(net::prior(L{s("Etc/UTC"), s("US")}), std::string_view("GLOBAL"))) << "a CI runner";
    expect(eq(net::prior(L{std::nullopt, std::nullopt}), std::string_view("GLOBAL"))) << "nothing stated";
    expect(eq(net::basis(L{s("Asia/Shanghai"), s("US")}), std::string("time zone Asia/Shanghai")));
    expect(eq(net::basis(L{s("UTC"), s("CN")}), std::string("region CN (time zone UTC)")));
    expect(eq(net::checked("CN", true, true), std::string_view("CN"))) << "both reached: the prior stands";
    expect(eq(net::checked("CN", false, true), std::string_view("GLOBAL"))) << "only the other reached";
    expect(eq(net::checked("GLOBAL", false, false), std::string_view("GLOBAL"))) << "none reached: the prior stands";
    const auto advice = net::advice("GLOBAL");
    expect(advice.find("mcpp self config --mirror <CN|GLOBAL> (now GLOBAL)") != std::string::npos)
        << "the advice names the command and the mirror in effect, and chooses none: " << advice;
}};

// SLOW DOWNLOADS (§3.13.2, items 11 and 13): judged over a window of 30 s of downloading, said
// once, and never while nothing is active.
UTest slow_downloads_are_judged_over_thirty_seconds{"Network/SlowDownloadsAreJudgedOverThirtySeconds", [] {
    using namespace std::chrono_literals;
    const auto t0 = std::chrono::steady_clock::time_point{} + 1h;
    mcpp::provider::network::SlowWatch fast, slow;
    bool said = false;
    for (int s = 0; s <= 40; ++s) {
        expect(!fast.observe(static_cast<std::uint64_t>(s) * 1024 * 1024, true, t0 + std::chrono::seconds(s)))
            << "1 MB/s is not slow";
        const bool now = slow.observe(static_cast<std::uint64_t>(s) * 20 * 1024, true, t0 + std::chrono::seconds(s));
        if (s < 30) expect(!now) << "a window shorter than 30 s is not judged (" << s << " s)";
        if (now) { expect(!said) << "slow is said once"; said = true; }
    }
    expect(said) << "20 KB/s over 30 s is slow";
    expect(slow.rate() < 100.0 * 1024) << slow.rate();
    mcpp::provider::network::SlowWatch idle;
    for (int s = 0; s <= 40; ++s)
        expect(!idle.observe(0, false, t0 + std::chrono::seconds(s))) << "nothing active, nothing judged";
}};
