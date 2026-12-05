// mcpp.fallback.xlings_binary — xlings binary acquisition chain.
//
// One source is chosen (select_xlings_source) from:
//   - MCPP_VENDORED_XLINGS (an explicit override, taken when set);
//   - the xlings released with this mcpp, `<prefix>/registry/bin/xlings`;
//   - the xlings on PATH;
// the newer of the last two, the released one on a tie. With none, the error
// states how to provide one.

export module mcpp.fallback.xlings_binary;

import std;

export namespace mcpp::fallback {

// Try to acquire (copy) the xlings binary to destBin.
// Returns destBin on success or an error string.
// The version already vendored at destBin, or empty when it cannot be read.
std::string vendored_xlings_version(const std::filesystem::path& bin);

// The xlings that was released together with the running mcpp, when this mcpp
// runs from its release layout `<prefix>/bin/mcpp` and the file exists. Empty
// otherwise, and empty when it is `destBin` itself (a self-contained home is
// that layout, so its vendored binary is already the released one).
//
// WHY IT IS A SOURCE (mcpp#660). A release pins an xlings version and ships
// that binary beside the mcpp executable. A home that is not the release
// directory (an mcpp installed as an xlings package uses `~/.mcpp`) consulted
// only the override variable and the PATH, so on a machine whose system
// xlings was older than the pin it kept the older one and printed a note. The
// released binary is the one that satisfies the pin by construction.
std::filesystem::path released_xlings_source(const std::filesystem::path& destBin);

// A place an xlings binary can be copied from, with the version it answers.
struct XlingsSource {
    std::filesystem::path path;
    std::string           version;   // empty when it cannot be read
    std::string           origin;    // how the acquisition line names it
};

// THE ONE ANSWER TO "WHICH SOURCE" (mcpp#744). `MCPP_VENDORED_XLINGS` when it
// is set, as an explicit choice. Otherwise the newer of the xlings released
// with this mcpp and the xlings on PATH, the released one on a tie or when the
// PATH copy's version cannot be read. The check that decides whether to
// replace a vendored binary and the copy that replaces it both use this
// answer, so the version stated is the version copied. Before, the check took
// the first source that existed, not the newest: a released copy older than
// the pin hid a newer xlings on PATH, and mcpp stated that no newer source
// was available.
std::optional<XlingsSource> choose_xlings_source(std::optional<XlingsSource> override_,
                                                 std::optional<XlingsSource> released,
                                                 std::optional<XlingsSource> onPath);
// The same choice over this process's sources. Their versions are read
// through `versionMemo` (known_xlings_version).
std::optional<XlingsSource> select_xlings_source(const std::filesystem::path& destBin = {},
                                                 const std::filesystem::path& versionMemo = {});

// The version `bin` answers, asked at most once per process. With `memoFile`,
// the answer is also kept across processes, keyed by the binary's path, size
// and modification time: an update of xlings writes a new file and is asked
// again. Asking costs a process of xlings, measured at 0.35 s, and every
// command that loads the configuration asked (build wall-time plan, F6/W3).
std::string known_xlings_version(const std::filesystem::path& bin,
                                 const std::filesystem::path& memoFile = {});

// True when `have` is strictly older than `want`, comparing dot-separated
// numeric components. Anything unparseable answers false -- a version this
// code does not understand is not evidence of being behind.
bool version_is_older(std::string_view have, std::string_view want);

// Try to acquire (copy) the xlings binary to destBin.
//
// `pinnedVersion` is the version this mcpp expects. A vendored binary OLDER
// than the pin is replaced; one that is newer or equal is left alone.
//
// This used to return early on mere existence, with no version comparison at
// all, and nothing else ever revisited the file. A home created once kept
// whatever xlings it first acquired forever -- measured at 2026.8.2.1 against
// a pin of 2026.8.6.3, with `mcpp self env` printing both numbers side by side
// and saying nothing about the gap. The cost is not cosmetic: features mcpp
// reads from xlings simply do not appear. The subos_info block arrived in
// 2026.8.5.1, so on that machine the graphics packages' declarations were
// discarded by a client too old to have the API, and mcpp#352's fix could
// never take effect.
//
// Strictly-older, not not-equal: a user who put a newer xlings there on
// purpose must not be downgraded by an mcpp that happens to pin an older one.
//
// ONCE PER PROCESS. The configuration is loaded from about ten call sites, and
// one `mcpp pack` over a workspace printed its note three times per member
// (mcpp#744). A home settled once in a process is not examined again, and
// `Updating` and `Note` are each stated at most once.
std::expected<std::filesystem::path, std::string>
acquire_xlings_binary(const std::filesystem::path& destBin, bool quiet = false,
                      std::string_view pinnedVersion = {},
                      const std::filesystem::path& versionMemo = {});

std::string vendored_xlings_version(const std::filesystem::path& bin);

bool version_is_older(std::string_view have, std::string_view want);

std::filesystem::path released_xlings_source(const std::filesystem::path& destBin);

std::optional<XlingsSource> choose_xlings_source(std::optional<XlingsSource> override_,
                                                 std::optional<XlingsSource> released,
                                                 std::optional<XlingsSource> onPath);

std::optional<XlingsSource> select_xlings_source(const std::filesystem::path& destBin,
                                                 const std::filesystem::path& versionMemo);

std::string known_xlings_version(const std::filesystem::path& bin,
                                 const std::filesystem::path& memoFile);

} // namespace mcpp::fallback

module :private;

import mcpplibs.mwrap.libc;
import mcpplibs.os.platform;
import mcpp.invocation;
import mcpp.run;

namespace libc = mcpplibs::mwrap::libc::macros;

namespace mcpp::fallback {

std::expected<std::filesystem::path, std::string>
acquire_xlings_binary(const std::filesystem::path& destBin, bool quiet,
                      std::string_view pinnedVersion,
                      const std::filesystem::path& versionMemo) {
    static std::mutex m;
    static std::set<std::filesystem::path> settled;
    static bool noted = false, updated = false;
    std::lock_guard lock(m);
    if (settled.contains(destBin) && std::filesystem::exists(destBin)) return destBin;
    if (std::filesystem::exists(destBin)) {
        auto have = known_xlings_version(destBin, versionMemo);
        if (pinnedVersion.empty() || have.empty()
            || !version_is_older(have, pinnedVersion)) {
            settled.insert(destBin);
            return destBin;
        }

        // Behind the pin -- but replacing is only an improvement if what we
        // would put there is actually newer. The acquisition chain below ends
        // at whatever `which xlings` finds, and on a machine whose system
        // xlings is ANCIENT that is a downgrade dressed up as an update.
        //
        // Learned by doing it: this code first deleted the vendored binary and
        // re-acquired, which replaced 2026.8.2.1 with the system's 0.4.51 --
        // older still, and equally missing the feature the check exists to
        // restore. Look before leaping.
        auto candidate = select_xlings_source(destBin, versionMemo);
        if (!candidate || candidate->version.empty()
            || !version_is_older(have, candidate->version)) {
            // stderr, not stdout. This is a remark about the environment,
            // not output of the command that happens to be running -- and
            // `mcpp test --json` promises every stdout line is NDJSON, a
            // promise this line broke the moment a machine fell behind the
            // pin (e2e 155).
            if (!quiet && !noted)
                std::println(libc::stderr(),
                             "{:>12} vendored xlings {} is older than the "
                             "pinned {}, but no newer source is available "
                             "(keeping it; run `xlings self update`)",
                             "Note", have, pinnedVersion);
            noted = true;
            settled.insert(destBin);
            return destBin;
        }
        // Beside the binary first and renamed over it, so a copy that fails
        // (a full disk, a running binary) leaves the old one in place.
        std::error_code rec;
        auto staged = destBin;
        staged += ".new";
        std::filesystem::copy_file(candidate->path, staged,
            std::filesystem::copy_options::overwrite_existing, rec);
        if (!rec)
            std::filesystem::permissions(staged,
                std::filesystem::perms::owner_exec
              | std::filesystem::perms::group_exec
              | std::filesystem::perms::others_exec,
              std::filesystem::perm_options::add, rec);
        if (!rec) std::filesystem::rename(staged, destBin, rec);
        if (!rec) {
            if (!quiet && !updated)
                std::println(libc::stderr(),
                             "{:>12} vendored xlings {} -> {} from {} (pinned {})",
                             "Updating", have, candidate->version, candidate->origin,
                             pinnedVersion);
            updated = true;
            // The version is known: it is the one just copied.
            (void)known_xlings_version(destBin, versionMemo);
            settled.insert(destBin);
            return destBin;
        }
        // The copy failed: the old binary stays, as it would with no source.
        std::error_code sec;
        std::filesystem::remove(staged, sec);
        settled.insert(destBin);
        return destBin;
    }

    std::error_code ec;
    std::filesystem::create_directories(destBin.parent_path(), ec);

    // Right-pad verb to 12 columns (matches mcpp::ui::verb_padded layout), on
    // standard error: the stream mcpp.ui narrates on.
    auto print_status = [](std::string_view verb, std::string_view msg) {
        constexpr std::size_t W = 12;
        if (verb.size() >= W)
            std::println(libc::stderr(), "{} {}", verb, msg);
        else
            std::println(libc::stderr(), "{}{} {}", std::string(W - verb.size(), ' '), verb, msg);
    };

    // The first acquisition takes the source a replacement would take
    // (select_xlings_source): the override, otherwise the newer of the
    // released copy and the PATH copy.
    if (auto src = select_xlings_source(destBin, versionMemo)) {
        std::filesystem::copy_file(src->path, destBin,
            std::filesystem::copy_options::overwrite_existing, ec);
        if (!ec) {
            std::filesystem::permissions(destBin,
                std::filesystem::perms::owner_exec
              | std::filesystem::perms::group_exec
              | std::filesystem::perms::others_exec,
              std::filesystem::perm_options::add, ec);
            if (!quiet) print_status("Bundled",
                std::format("xlings{} (from {}: {})",
                            src->version.empty() ? std::string{} : " " + src->version,
                            src->origin, src->path.string()));
            settled.insert(destBin);
            return destBin;
        }
    }

    // Nothing to copy: say how to provide one.
    return std::unexpected(std::format(
        "xlings binary not found. Either:\n"
        "  - install via: curl -fsSL https://raw.githubusercontent.com/d2learn/xlings/refs/heads/main/tools/other/quick_install.sh | bash\n"
        "  - export MCPP_VENDORED_XLINGS=/abs/path/to/xlings\n"
        "  - set [xlings].binary = \"system\" in {}",
        (destBin.parent_path().parent_path() / "config.toml").string()));
}

std::string vendored_xlings_version(const std::filesystem::path& bin) {
    std::error_code ec;
    if (!std::filesystem::exists(bin, ec)) return {};
    // An argument vector, not a command string. The string form carried
    // `2>/dev/null`, which cmd.exe cannot open: on Windows it printed "The
    // system cannot find the path specified." in every command after the first,
    // did not run xlings, and so returned an empty version, which made the
    // pin comparison in acquire_xlings_binary return early forever.
    auto r = mcpp::run::capture_stdout({bin.string(), "--version"});
    if (r.exit_code != 0) return {};
    // Output carries ANSI colour; take the first dotted-numeric run.
    std::string out;
    for (std::size_t i = 0; i < r.output.size(); ++i) {
        if (r.output[i] == '\x1b') {              // skip CSI
            while (i < r.output.size() && r.output[i] != 'm') ++i;
            continue;
        }
        out += r.output[i];
    }
    std::size_t i = 0;
    while (i < out.size()) {
        if (std::isdigit(static_cast<unsigned char>(out[i]))) {
            auto j = i;
            while (j < out.size()
                   && (std::isdigit(static_cast<unsigned char>(out[j]))
                       || out[j] == '.')) ++j;
            auto cand = out.substr(i, j - i);
            if (cand.find('.') != std::string::npos) return cand;
            i = j;
        } else ++i;
    }
    return {};
}

bool version_is_older(std::string_view have, std::string_view want) {
    auto parts = [](std::string_view v) {
        std::vector<long long> out;
        std::size_t i = 0;
        while (i <= v.size()) {
            auto dot = v.find('.', i);
            auto seg = v.substr(i, dot == std::string_view::npos
                                       ? std::string_view::npos : dot - i);
            long long n = 0;
            auto [p, e] = std::from_chars(seg.data(), seg.data() + seg.size(), n);
            if (e != std::errc{}) return std::vector<long long>{};
            out.push_back(n);
            if (dot == std::string_view::npos) break;
            i = dot + 1;
        }
        return out;
    };
    auto a = parts(have), b = parts(want);
    if (a.empty() || b.empty()) return false;   // unparseable is not "behind"
    for (std::size_t i = 0; i < std::max(a.size(), b.size()); ++i) {
        long long x = i < a.size() ? a[i] : 0;
        long long y = i < b.size() ? b[i] : 0;
        if (x != y) return x < y;
    }
    return false;
}

std::filesystem::path released_xlings_source(const std::filesystem::path& destBin) {
    auto exe = mcpp::invocation::self_exe_path();
    if (exe.empty() || exe.parent_path().filename() != "bin") return {};
    auto released = exe.parent_path().parent_path() / "registry" / "bin"
        / (std::string("xlings") + std::string(mcpplibs::os::exe_suffix));
    std::error_code ec;
    if (!std::filesystem::is_regular_file(released, ec)) return {};
    if (!destBin.empty() && std::filesystem::equivalent(released, destBin, ec))
        return {};
    return released;
}

std::optional<XlingsSource> choose_xlings_source(std::optional<XlingsSource> override_,
                                                 std::optional<XlingsSource> released,
                                                 std::optional<XlingsSource> onPath) {
    if (override_) return override_;
    if (!released) return onPath;
    if (!onPath || onPath->version.empty()) return released;
    if (released->version.empty() || version_is_older(released->version, onPath->version))
        return onPath;
    return released;
}

std::optional<XlingsSource> select_xlings_source(const std::filesystem::path& destBin,
                                                 const std::filesystem::path& versionMemo) {
    std::optional<XlingsSource> override_, released, onPath;
    std::error_code ec;
    if (auto e = mcpp::invocation::get("MCPP_VENDORED_XLINGS")) {
        std::filesystem::path p{*e};
        if (std::filesystem::exists(p, ec))
            override_ = XlingsSource{p, known_xlings_version(p, versionMemo), "MCPP_VENDORED_XLINGS"};
    }
    if (!override_) {
        if (auto r = released_xlings_source(destBin); !r.empty())
            released = XlingsSource{r, known_xlings_version(r, versionMemo),
                                    "the release of this mcpp"};
        if (auto sys = mcpp::invocation::which(
                std::string("xlings") + std::string(mcpplibs::os::exe_suffix))) {
            const bool isDest = !destBin.empty() && std::filesystem::equivalent(*sys, destBin, ec);
            if (!isDest && std::filesystem::exists(*sys, ec))
                onPath = XlingsSource{*sys, known_xlings_version(*sys, versionMemo), "PATH"};
        }
    }
    return choose_xlings_source(std::move(override_), std::move(released), std::move(onPath));
}

std::string known_xlings_version(const std::filesystem::path& bin,
                                 const std::filesystem::path& memoFile) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(bin, ec);
    if (ec) return {};
    const auto mtime = std::filesystem::last_write_time(bin, ec);
    if (ec) return {};
    const auto u8 = bin.generic_u8string();
    const auto key = std::format("{}\t{}\t{}",
        std::string(reinterpret_cast<const char*>(u8.data()), u8.size()),
        size, mtime.time_since_epoch().count());

    static std::mutex m;
    static std::map<std::string, std::string> answered;   // key -> version
    std::lock_guard lock(m);
    if (auto it = answered.find(key); it != answered.end()) return it->second;

    // The memo holds one line per binary: `<path>\t<size>\t<mtime>\t<version>`.
    std::vector<std::string> lines;
    if (!memoFile.empty()) {
        std::ifstream is(memoFile, std::ios::binary);
        for (std::string line; std::getline(is, line);) {
            if (line.starts_with(key + "\t")) {
                auto v = line.substr(key.size() + 1);
                if (!v.empty()) return answered[key] = v;
            }
            lines.push_back(std::move(line));
        }
    }
    auto version = vendored_xlings_version(bin);
    answered[key] = version;
    if (!memoFile.empty() && !version.empty()) {
        // Replace this binary's line, keep the others, and write the file whole
        // beside itself before renaming it into place.
        const auto prefix = key.substr(0, key.find('\t') + 1);
        std::erase_if(lines, [&](const std::string& l) { return l.starts_with(prefix); });
        lines.push_back(key + "\t" + version);
        std::filesystem::create_directories(memoFile.parent_path(), ec);
        auto tmp = memoFile;
        tmp += std::format(".tmp-{}", std::chrono::steady_clock::now().time_since_epoch().count());
        {
            std::ofstream os(tmp, std::ios::binary | std::ios::trunc);
            for (auto const& l : lines) os << l << '\n';
        }
        std::filesystem::rename(tmp, memoFile, ec);
        if (ec) std::filesystem::remove(tmp, ec);
    }
    return version;
}

} // namespace mcpp::fallback

