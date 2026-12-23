// mcpp.pm.git_checkout -- a git repository on disk at one commit: which commit a branch points at,
// the clone that holds it, and the network steps of both, retried. A dependency declared with
// `git` and a project's `[indices]` entry with a `url` are fetched by these functions and no other.
//
// THE GIT THESE RUN is the machine's, when PATH holds one, and else the provider's `xim:git`,
// installed when a run first needs it: a machine without git builds a project with a git index or a
// git dependency as any other machine does.

export module mcpp.pm.git_checkout;

import std;
import mcpp.run;

export namespace mcpp::pm::git {

// Is this git remote reachable without a network round-trip?
//
// `--offline` means "never touch the network" (docs/04-mcpp-toml.md), and its
// standing promise is that anything already on disk still builds. A remote that
// names a local directory — or a file:// URL — is served by plain filesystem
// reads, so refusing it would break that promise without buying any isolation.
//
// Recognising a scheme (`https://`, `ssh://`, `git://`) or scp-like syntax
// (`git@host:path`) as remote first keeps a Windows drive letter (`C:\repo`,
// which contains a colon but no `@`) on the local side.
bool is_local_remote(std::string_view url);

// git with `args`, its errors read with its output. A machine where no git can be had answers 127
// and why.
mcpp::run::RunResult run(std::vector<std::string> args, mcpp::run::Options options = {});

// The commit a checkout is parked on, or "" when it cannot be read.
std::string head_commit(const std::filesystem::path& checkout);

// The remote a checkout was cloned from, or "".
std::string origin_url(const std::filesystem::path& checkout);

// A NETWORK STEP OF GIT, TRIED THREE TIMES, THE LAST FAILURE REPORTED UNCHANGED. A
// transport that hiccups once failed a whole build (measured twice on
// 2026-08-23). A wrong URL and a missing branch fail exactly as a transient
// fault does, so this cannot tell them apart: a permanent failure costs three
// seconds and produces the message it always did.
//
// `between` runs after a failed attempt: a clone needs its partial directory
// removed, or git's next attempt fails with "already exists and is not an empty
// directory". `progressLabel` draws git's download phase as every other
// acquisition is drawn; a step that writes nothing for fifteen minutes is
// stopped as stalled.
mcpp::run::RunResult with_retry(const std::vector<std::string>& args,
                                const std::function<void()>& between = {},
                                std::string_view progressLabel = {});

// The branch a remote's HEAD names, else `main`, else `master`, whichever it
// has; else why there is none: git's own words where the remote cannot be read.
std::expected<std::string, std::string> default_branch(std::string_view url);

// The commit `branch` points at now.
std::expected<std::string, std::string> branch_tip(std::string_view url, std::string_view branch);

struct Wanted {
    std::string url;
    std::string at;      // the commit, or the tag, the checkout ends at
    std::string tipOf;   // the branch whose tip `at` was just read as: a shallow clone holds it
};

// A clone of `wanted.url` in `dir`, checked out at `wanted.at`. `dir` does not
// exist before; it does not exist after a failure.
std::expected<void, std::string> clone_at(const Wanted& wanted, const std::filesystem::path& dir);

} // namespace mcpp::pm::git

module :private;

import mcpp.config;
import mcpp.effects;
import mcpp.fetcher;
import mcpp.fetcher.progress;
import mcpp.home;
import mcpp.invocation;
import mcpp.ui;
import mcpplibs.os.fs;
import mcpplibs.tinyhttps;

namespace mcpp::pm::git {

namespace {

struct Program {
    std::string    path;     // empty: none, and `missing` says why
    std::string    missing;
    mcpp::run::Env env;
};

Program installed() {
    Program p;
    auto cfg = mcpp::config::load_or_init(/*quiet=*/true, mcpp::fetcher::make_bootstrap_progress_callback());
    if (!cfg) {
        p.missing = cfg.error().message;
        return p;
    }
    mcpp::fetcher::Fetcher fetcher(*cfg);
    mcpp::fetcher::InstallProgressHandler progress;
    const auto payload = fetcher.resolve_xpkg_path("xim:git@latest", mcpp::fetcher::PayloadIntent::Use, &progress);
    if (!payload) {
        p.missing = payload.error().message;
        return p;
    }
    std::error_code ec;
    for (const auto rel : {"bin/git", "cmd/git.exe"})
        if (const auto at = payload->root / rel; std::filesystem::is_regular_file(at, ec)) p.path = mcpp::home::spelling(at);
    if (p.path.empty()) p.missing = std::format("{} holds no git", mcpp::home::spelling(payload->root));
    // It is linked to look for the machine's roots in one place, which most systems keep elsewhere.
    if (!mcpp::invocation::get("GIT_SSL_CAINFO"))
        for (const auto& roots : mcpplibs::tinyhttps::ca_bundle_paths(mcpp::invocation::get("PREFIX").value_or("")))
            if (p.env.empty() && std::filesystem::is_regular_file(roots, ec)) p.env.emplace_back("GIT_SSL_CAINFO", roots);
    return p;
}

const Program& program() {
    static const Program found = mcpp::invocation::which("git") ? Program{ .path = "git" } : installed();
    return found;
}

// The last line of what git wrote: a warning folded in before it is not the answer.
std::string last_line(std::string out) {
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r' || out.back() == ' ' || out.back() == '\t'))
        out.pop_back();
    if (const auto nl = out.find_last_of("\r\n"); nl != std::string::npos) out.erase(0, nl + 1);
    return out;
}

// stderr is folded in, so a git warning cannot leak to the user's terminal.
std::string answer_of(const std::filesystem::path& checkout, std::vector<std::string> args) {
    args.insert(args.begin(), {"-C", mcpp::home::spelling(checkout)});
    auto r = run(std::move(args), {.report_spawn_failure = false});
    return r.exit_code == 0 ? last_line(std::move(r.output)) : std::string{};
}

// One attempt, its download drawn when it has a label; the output is kept whole
// for the failure message.
mcpp::run::RunResult drawn(const std::vector<std::string>& args, std::string_view label) {
    std::string output;
    std::optional<mcpp::ui::ProgressBar> bar;
    auto out = run(args, {
        .idle = std::chrono::minutes{15},
        .on_line = [&](std::string_view line) {
            output.append(line).push_back('\n');
            auto g = mcpp::fetcher::parse_git_progress(line);
            if (!g || g->phase != "Receiving objects") return;
            if (!bar) bar.emplace("Fetching", label);
            bar->update(g->percent);
        },
        .split_on_cr = true });
    out.output = std::move(output) + out.output;
    const bool timedOut = out.timed_out;
    if (bar) {
        if (out.exit_code == 0 && !timedOut) bar->finish();
        else                                 bar->finish_failed(label);
    }
    if (timedOut && out.exit_code == 0) out.exit_code = 124;
    return out;
}

} // namespace

bool is_local_remote(std::string_view url) {
    if (url.starts_with("file://"))                     return true;
    if (url.contains("://"))                            return false;
    if (url.contains('@') && url.contains(':'))         return false;
    std::error_code ec;
    return std::filesystem::exists(std::filesystem::path(url), ec);
}

mcpp::run::RunResult run(std::vector<std::string> args, mcpp::run::Options options) {
    const auto& git = program();
    if (git.path.empty()) {
        mcpp::run::RunResult none{};
        none.exit_code = 127;
        none.output = std::format("git is not on PATH, and it could not be installed: {}\n", git.missing);
        return none;
    }
    args.insert(args.begin(), git.path);
    options.env.insert(options.env.end(), git.env.begin(), git.env.end());
    return mcpp::run::execute(args, options);
}

std::string head_commit(const std::filesystem::path& checkout) {
    return answer_of(checkout, {"rev-parse", "HEAD"});
}

std::string origin_url(const std::filesystem::path& checkout) {
    return answer_of(checkout, {"config", "--get", "remote.origin.url"});
}

mcpp::run::RunResult with_retry(const std::vector<std::string>& args,
                                const std::function<void()>& between,
                                std::string_view progressLabel) {
    mcpp::run::RunResult r{};
    mcpp::effects::note_network_access();   // the envelope's `effects` (#648 A4)
    for (int attempt = 1; attempt <= 3; ++attempt) {
        r = progressLabel.empty() ? run(args) : drawn(args, progressLabel);
        if (r.exit_code == 0 || r.exit_code == 127) return r;   // 127: no git, which a retry does not bring
        if (between) between();
        if (attempt < 3) std::this_thread::sleep_for(std::chrono::seconds(attempt));
    }
    return r;
}

std::expected<std::string, std::string> default_branch(std::string_view url) {
    const std::string remote{url};
    const auto head = with_retry({ "ls-remote", "--symref", remote, "HEAD" });
    if (head.exit_code != 0) return std::unexpected(std::format("git ls-remote of '{}' failed:\n{}", url, head.output));
    constexpr std::string_view kRef = "ref: refs/heads/";
    if (const auto p = head.output.find(kRef); p != std::string::npos) {
        const auto from = p + kRef.size();
        const auto end = head.output.find_first_of("\t \r\n", from);
        return head.output.substr(from, end == std::string::npos ? end : end - from);
    }
    for (const std::string candidate : { "main", "master" }) {
        const auto r = with_retry({ "ls-remote", remote, "refs/heads/" + candidate });
        if (r.exit_code == 0 && !r.output.empty()) return candidate;
    }
    return std::unexpected(std::format("'{}' announces no default branch and has neither `main` nor `master`; "
                                       "name one with tag, rev or branch", url));
}

std::expected<std::string, std::string> branch_tip(std::string_view url, std::string_view branch) {
    const auto r = with_retry({ "ls-remote", std::string(url), std::format("refs/heads/{}", branch) });
    if (r.exit_code != 0)
        return std::unexpected(std::format("git ls-remote of '{}' failed:\n{}", url, r.output));
    std::string commit;
    std::istringstream(r.output) >> commit;
    if (commit.empty()) return std::unexpected(std::format("git branch '{}' not found in '{}'", branch, url));
    return commit;
}

// A commit taken from a lock may sit behind the branch's tip, and a tag or a
// `rev` may sit anywhere in history: both need the full history before the
// checkout. Only a tip just read from ls-remote is in a depth-1 clone.
//
// AND ONLY WHILE THE BRANCH STAYS WHERE ls-remote SAW IT. A push between the two
// leaves the clone at a newer tip without the commit asked for; the commit is
// then fetched by its name, or, from a server that refuses that, the branch's
// whole history. Measured in mcpp's own CI: a push to mcpplibs.os between
// ls-remote and the clone ended the build with "unable to read tree (787988c…)".
//
// `git -C` rather than a working directory: every step names the clone it acts on.
std::expected<void, std::string> clone_at(const Wanted& wanted, const std::filesystem::path& dir) {
    const auto at = mcpp::home::spelling(dir);
    const auto discard = [&] { (void)mcpplibs::os::fs::remove_tree(dir); };
    const auto in_clone = [&](std::vector<std::string> args) {
        args.insert(args.begin(), { "-C", at });
        return args;
    };
    const auto checkout = [&] { return run(in_clone({ "checkout", "--quiet", wanted.at })); };

    std::vector<std::string> clone{ "clone", "--progress" };
    if (!wanted.tipOf.empty()) clone.insert(clone.end(), { "--depth", "1", "--branch", wanted.tipOf });
    clone.insert(clone.end(), { wanted.url, at });
    auto r = with_retry(clone, discard, wanted.url);
    if (r.exit_code == 0) {
        auto done = checkout();
        if (done.exit_code != 0 && !wanted.tipOf.empty()) {
            auto fetched = with_retry(in_clone({ "fetch", "--quiet", "--depth", "1", "origin", wanted.at }));
            if (fetched.exit_code != 0) fetched = with_retry(in_clone({ "fetch", "--quiet", "--unshallow", "origin" }));
            if (fetched.exit_code == 0) done = checkout();
            else                        done.output += fetched.output;
        }
        r.exit_code = done.exit_code;
        r.output += done.output;
    }
    if (r.exit_code == 0) return {};
    discard();
    return std::unexpected(std::format("git clone of '{}' failed:\n{}", wanted.url, r.output));
}

} // namespace mcpp::pm::git
