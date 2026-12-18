// mcpp.provider.decision — which provider a home of mcpp uses (design 2026-12-18 D22, §5.13): the
// builtin registry, written by the libxlings mcpp links, or this machine's xlings and its home,
// reused. Decided once, when the home is initialized, and checked on every run that reuses.
export module mcpp.provider.decision;

import std;

export namespace mcpp::provider::decision {

inline constexpr std::string_view kBuiltin = "builtin";
inline constexpr std::string_view kXlings = "xlings";

// The xlings program a reused home is served by: its own entry.
std::filesystem::path program_of(const std::filesystem::path& home);

// What keeps the machine's xlings at `home` from serving this mcpp, empty when nothing: its program
// is gone, its handshake misses an entry of the requirement table, or the home is gone (D25,
// `provider-unavailable`).
std::string unavailable(const std::filesystem::path& home);

// The decision at initialization: `provider` is "xlings" with the home, or "builtin" with why an
// xlings that was found is not reused (empty when none was found).
struct Decision {
    std::string provider{kBuiltin};
    std::filesystem::path home;
    std::string why;
};

// The machine's xlings, looked for in order: the home whose store holds the running mcpp, the
// `xlings` on PATH, the home in the user's directory. The first one found decides: it is reused
// when its handshake meets the requirement table, it names the home it uses for this person, that
// home passes the trust rule, and this person can install into it.
Decision decide();

}  // namespace mcpp::provider::decision

module :private;

import mcpp.home;
import mcpp.home.files;
import mcpp.invocation;
import mcpp.provider;
import mcpp.provider.select;
import mcpplibs.os.platform;

namespace mcpp::provider::decision {

namespace {

std::string spelled(const std::filesystem::path& p) { return mcpp::home::spelling(p); }

// Whether this person can write under `dir`: a file made there and removed.
bool installable(const std::filesystem::path& dir) {
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) return false;
    const auto probe = dir / std::format(".mcpp-provider-probe-{}", mcpp::invocation::process_id());
    {
        std::ofstream out(probe, std::ios::binary);
        if (!out) return false;
    }
    std::filesystem::remove(probe, ec);
    return true;
}

// The home the program at `program` is the xlings of, judged as D22 states; `why` when it is not
// one to reuse.
Decision judge(const std::filesystem::path& program) {
    Decision d;
    const auto info = mcpp::provider::describe(program);
    if (auto missing = mcpp::provider::unmet(info); !missing.empty()) {
        d.why = std::format("the xlings at {} {}", spelled(program), missing);
        return d;
    }
    const auto home = mcpp::provider::home_answered(program);
    if (!home) {
        d.why = std::format("the xlings at {} does not name the home it uses (`xlings interface env`)", spelled(program));
        return d;
    }
    if (auto why = mcpp::home::untrusted_because(*home); !why.empty()) {
        d.why = std::format("the home of the xlings at {}, {}: {}", spelled(program), spelled(*home), why);
        return d;
    }
    std::error_code ec;
    if (!std::filesystem::is_regular_file(program_of(*home), ec)) {
        d.why = std::format("the home {} has no xlings entry at {}", spelled(*home), spelled(program_of(*home)));
        return d;
    }
    if (!installable(mcpp::provider::layout().store_of_home(*home))) {
        d.why = std::format("this user cannot install into the home {}", spelled(*home));
        return d;
    }
    d.provider = std::string(kXlings);
    d.home = *home;
    return d;
}

}  // namespace

std::filesystem::path program_of(const std::filesystem::path& home) {
    return home / "bin" / (std::string("xlings") + std::string(mcpplibs::os::conventions().exe_suffix));
}

std::string unavailable(const std::filesystem::path& home) {
    std::error_code ec;
    if (home.empty()) return "no home of xlings is stated ([xlings] home)";
    if (!std::filesystem::is_directory(home, ec))
        return std::format("the home {} is gone", spelled(home));
    const auto program = program_of(home);
    if (!std::filesystem::is_regular_file(program, ec))
        return std::format("the xlings of the home {} is gone ({})", spelled(home), spelled(program));
    if (auto missing = mcpp::provider::unmet(mcpp::provider::describe(program)); !missing.empty())
        return std::format("the xlings at {} {}", spelled(program), missing);
    return {};
}

Decision decide() {
    std::error_code ec;
    // The home whose store holds this mcpp: it was installed by that xlings.
    if (const auto store = mcpp::provider::store_of(mcpp::invocation::self_exe_path())) {
        const auto home = mcpp::provider::layout().home_of_store(*store);
        if (!home.empty() && std::filesystem::is_regular_file(program_of(home), ec))
            return judge(program_of(home));
    }
    if (const auto onPath = mcpp::invocation::which("xlings")) return judge(*onPath);
    if (const auto user = mcpp::invocation::get((mcpplibs::os::host() == mcpplibs::os::platform::windows) ? "USERPROFILE" : "HOME")) {
        const auto program = program_of(std::filesystem::path(*user) / ".xlings");
        if (std::filesystem::is_regular_file(program, ec)) return judge(program);
    }
    return {};
}

}  // namespace mcpp::provider::decision
