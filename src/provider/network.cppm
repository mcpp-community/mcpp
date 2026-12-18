// mcpp.provider.network - where the provider downloads from, and what mcpp
// says when the network is in the way (design 2026-11-27 §3.13).
//
// The provider's resources are in two regions: GLOBAL (GitHub, the source) and
// CN (GitCode, a mirror kept in step). The mirror is chosen once, when a home
// is made: by where the user is (the time zone, then the locale's region), and
// then by which region the network check reached. A run with no network
// problem says nothing about the mirror; a problem is advised once, with the
// command that changes it and the value in effect, and never stops the run.
export module mcpp.provider.network;

import std;
import mcpplibs.os;

export namespace mcpp::provider::network {

inline constexpr std::string_view kGlobal = "GLOBAL";
inline constexpr std::string_view kCn = "CN";

// What the initial value is chosen by: the system's time zone and the region
// of the user's locale (mcpplibs.os.locale), either unknown.
struct Locale {
    std::optional<std::string> zone;
    std::optional<std::string> region;
};
Locale this_machine();

// CN where the time zone places the machine in mainland China, or, when the
// zone is UTC or unknown (or Windows' China Standard Time, which Hong Kong
// shares, and a region is stated), where the locale's region does; GLOBAL
// otherwise.
std::string_view prior(const Locale& at);

// The prior, unless it was unreachable and the other region was reached.
std::string_view checked(std::string_view prior, bool priorReachable, bool otherReachable);

std::string_view other(std::string_view mirror);

// What `prior` was decided by, as one phrase: `time zone Asia/Shanghai`,
// `region CN (time zone UTC)`, `no time zone or region stated`.
std::string basis(const Locale& at);

// The host a region's resources come from, for a reader: GitHub, GitCode.
std::string_view host(std::string_view mirror);

// The one advice a network problem gets: what to check, and the command that
// chooses a mirror, naming none for the reader and stating the one in effect.
std::string advice(std::string_view current);

// Whose the mirror is (design 2026-12-18 D25): mcpp's (`mcpp self config --mirror`), or, when the
// home reuses the machine's xlings, that xlings' (`xlings config --mirror`). Stated once, when the
// configuration is read; the advice names its command.
void mirror_owned_by_xlings(bool owned);

// SLOW DOWNLOADS: the bytes the active downloads of one install gained over the
// last 30 s, below 100 KB/s. A window of less than 30 s of downloading is not
// judged; the first slow window answers true, and none after it.
class SlowWatch {
public:
    static constexpr auto kWindow = std::chrono::seconds(30);
    static constexpr double kFloor = 100.0 * 1024;   // bytes per second
    bool observe(std::uint64_t total, bool active, std::chrono::steady_clock::time_point now);
    double rate() const { return rate_; }
private:
    std::deque<std::pair<std::chrono::steady_clock::time_point, std::uint64_t>> samples_;
    double rate_ = 0;
    bool said_ = false;
};

// Network trouble this process met (`domain`: network/slow, network/unreachable):
// a warning with the advice, once per domain, and one closing `tip:` after the
// command's output, the last line a reader or an agent sees.
void trouble(std::string_view domain, std::string_view what, std::string_view current);

// The closing `tip:` alone, for a problem an error already states with the
// advice.
void remember(std::string_view current);

} // namespace mcpp::provider::network

module :private;

import mcpp.diag;

namespace mcpp::provider::network {

namespace {

// Mainland China's zones, as IANA and Windows name them.
constexpr std::array<std::string_view, 8> kMainland = {
    "Asia/Shanghai", "Asia/Chongqing", "Asia/Chungking", "Asia/Harbin",
    "Asia/Urumqi",   "Asia/Kashgar",   "PRC",            "China Standard Time"};

// A zone that says nothing of where a machine is: a container's, a CI
// runner's, a server's.
constexpr std::array<std::string_view, 11> kUninformative = {
    "UTC", "UCT", "GMT", "Universal", "Zulu", "Etc/UTC", "Etc/UCT", "Etc/GMT",
    "Etc/Universal", "Etc/Zulu", "Coordinated Universal Time"};

bool among(std::string_view value, std::span<const std::string_view> set) {
    return std::ranges::find(set, value) != set.end();
}

// The zone decides, unless it says nothing of the place, or is Windows' key
// for Beijing and Hong Kong alike and a region is stated.
bool zone_decides(const Locale& at) {
    if (!at.zone || at.zone->empty() || among(*at.zone, kUninformative)) return false;
    return !(*at.zone == "China Standard Time" && at.region);
}

}  // namespace

Locale this_machine() {
    return {mcpplibs::os::locale::time_zone(), mcpplibs::os::locale::region()};
}

std::string_view prior(const Locale& at) {
    if (zone_decides(at)) return among(*at.zone, kMainland) ? kCn : kGlobal;
    return at.region == std::optional<std::string>("CN") ? kCn : kGlobal;
}

std::string_view checked(std::string_view prior, bool priorReachable, bool otherReachable) {
    return !priorReachable && otherReachable ? other(prior) : prior;
}

std::string_view other(std::string_view mirror) { return mirror == kCn ? kGlobal : kCn; }

std::string basis(const Locale& at) {
    const bool zone = at.zone && !at.zone->empty();
    if (zone_decides(at)) return std::format("time zone {}", *at.zone);
    if (at.region) return zone ? std::format("region {} (time zone {})", *at.region, *at.zone)
                               : std::format("region {}", *at.region);
    return zone ? std::format("time zone {}, no region stated", *at.zone) : "no time zone or region stated";
}

std::string_view host(std::string_view mirror) { return mirror == kCn ? "GitCode" : "GitHub"; }

namespace {
std::atomic<bool> g_xlings_mirror{false};
}

void mirror_owned_by_xlings(bool owned) { g_xlings_mirror.store(owned, std::memory_order_relaxed); }

std::string advice(std::string_view current) {
    return std::format("check the network or proxy, or choose a mirror: {} --mirror <CN|GLOBAL>{}",
                       g_xlings_mirror.load(std::memory_order_relaxed) ? "xlings config" : "mcpp self config",
                       current.empty() ? std::string() : std::format(" (now {})", current));
}

bool SlowWatch::observe(std::uint64_t total, bool active, std::chrono::steady_clock::time_point now) {
    if (!active) { samples_.clear(); return false; }
    samples_.emplace_back(now, total);
    while (samples_.size() > 1 && now - samples_[1].first >= kWindow) samples_.pop_front();
    const auto span = now - samples_.front().first;
    if (span < kWindow) return false;
    const auto seconds = std::chrono::duration<double>(span).count();
    rate_ = static_cast<double>(total - std::min(total, samples_.front().second)) / seconds;
    if (said_ || rate_ >= kFloor) return false;
    said_ = true;
    return true;
}

void remember(std::string_view current) {
    static std::once_flag once;
    std::call_once(once, [&] {
        mcpp::diag::closing("network", std::format("this run met a network problem: {}", advice(current)));
    });
}

void trouble(std::string_view domain, std::string_view what, std::string_view current) {
    static std::mutex m;
    static std::set<std::string, std::less<>> said;
    {
        std::lock_guard lock(m);
        if (!said.emplace(domain).second) return;
    }
    mcpp::diag::warning(domain, what, advice(current));
    remember(current);
}

}  // namespace mcpp::provider::network
