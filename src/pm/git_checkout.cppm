// mcpp.pm.git_checkout -- a git repository on disk at one commit: which commit a branch points at,
// the clone that holds it, and the network steps of both. A dependency declared with `git` and a
// project's `[indices]` entry with a `url` are fetched by these functions and no other.
//
// A REPOSITORY IS READ IN THIS PROCESS (luban.git: libgit2 over the sockets of every other download),
// so a machine without git builds a project with a git index or a git dependency as any other machine
// does, through the same proxy and against the same trusted roots. A git program is asked for what
// that does not serve -- an address of ssh, a login git's credential helpers know, a certificate git
// was told to accept, the files of Git LFS -- and reads every repository where MCPP_GIT names one.
// It is that one, else the machine's when PATH holds one, else the provider's `xim:git`, installed
// when a run first needs it.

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

// A git program with `args`, its errors read with its output: for the bundles of
// clones, which are git's own format. A machine where none can be had answers 127
// and why.
mcpp::run::RunResult run(std::vector<std::string> args, mcpp::run::Options options = {});

// The commit a checkout is parked on, or "" when it cannot be read.
std::string head_commit(const std::filesystem::path& checkout);

// The remote a checkout was cloned from, or "".
std::string origin_url(const std::filesystem::path& checkout);

// The branch a remote's HEAD names, else `main`, else `master`, whichever it
// has; else why there is none.
std::expected<std::string, std::string> default_branch(std::string_view url);

// The commit `branch` points at now.
std::expected<std::string, std::string> branch_tip(std::string_view url, std::string_view branch);

struct Wanted {
    std::string url;
    std::string at;      // the commit, or the tag, the checkout ends at
    std::string tipOf;   // the branch whose tip `at` was just read as: a clone of that commit alone
};

// A clone of `wanted.url` in `dir`, checked out at `wanted.at`. `dir` does not
// exist before, and holds a whole clone or nothing after: it is made beside its
// place and renamed into it, so one that was cut short is never taken for a clone.
std::expected<void, std::string> clone_at(const Wanted& wanted, const std::filesystem::path& dir);

} // namespace mcpp::pm::git

module :private;

import luban.git;
import mcpp.config;
import mcpp.diag;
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

namespace fs = std::filesystem;
namespace library = luban::git;
using library::Failure;

// Why a step has no answer, in the reader's words, and whether that is because the repository has no such thing.
struct Refusal {
    std::string why;
    bool        missing = false;
};
template <typename T>
using Answer = std::expected<T, Refusal>;

// ── a git program ─────────────────────────────────────────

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
        if (const auto at = payload->root / rel; fs::is_regular_file(at, ec)) p.path = mcpp::home::spelling(at);
    if (p.path.empty()) p.missing = std::format("{} holds no git", mcpp::home::spelling(payload->root));
    // It is linked to look for the machine's roots in one place, which most systems keep elsewhere.
    if (!mcpp::invocation::get("GIT_SSL_CAINFO"))
        for (const auto& roots : mcpplibs::tinyhttps::ca_bundle_paths(mcpp::invocation::get("PREFIX").value_or("")))
            if (p.env.empty() && fs::is_regular_file(roots, ec)) p.env.emplace_back("GIT_SSL_CAINFO", roots);
    return p;
}

// MCPP_GIT: the git program that reads repositories in the library's place.
const std::string& stated() {
    static const std::string program = mcpp::invocation::get("MCPP_GIT").value_or("");
    return program;
}

bool on_machine() {
    static const bool there = !stated().empty() || mcpp::invocation::which("git").has_value();
    return there;
}

const Program& program() {
    static const Program found = on_machine() ? Program{ .path = stated().empty() ? "git" : stated() } : installed();
    return found;
}

// The last line of what git wrote: a warning folded in before it is not the answer.
std::string last_line(std::string out) {
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r' || out.back() == ' ' || out.back() == '\t'))
        out.pop_back();
    if (const auto nl = out.find_last_of("\r\n"); nl != std::string::npos) out.erase(0, nl + 1);
    return out;
}

// What git reads in a checkout the library cannot open (a format of references of git's own, for one).
std::string answer_of(const fs::path& checkout, std::vector<std::string> args) {
    std::error_code ec;
    if (!on_machine() || !fs::exists(checkout / ".git", ec)) return {};
    args.insert(args.begin(), {"-C", mcpp::home::spelling(checkout)});
    auto r = run(std::move(args), {.report_spawn_failure = false});
    return r.exit_code == 0 ? last_line(std::move(r.output)) : std::string{};
}

// ── a clone's download, drawn as every other acquisition is ──

class Drawn {
public:
    explicit Drawn(std::string_view label) : label_(label) {}

    void to(std::size_t percent) {
        if (!bar_) bar_.emplace("Fetching", label_);
        bar_->update(percent);
    }
    void end(bool whole) {
        if (!bar_) return;
        if (whole) bar_->finish();
        else       bar_->finish_failed(label_);
        bar_.reset();
    }

private:
    std::string label_;
    std::optional<mcpp::ui::ProgressBar> bar_;
};

// ── the library first ─────────────────────────────────────

// Whether a git program may do what the library did not. An address of ssh is worth installing one for; a login or a
// certificate is known to the machine's own alone. The network, a missing branch, the disk and a stop are the same for
// both.
bool left_to_git(const library::Error& e) {
    return e.kind == Failure::Unsupported || ((e.kind == Failure::Refused || e.kind == Failure::Untrusted) && on_machine());
}

// How often a step is asked for: a transport that hiccups once failed a whole build (measured twice on 2026-08-23).
constexpr int kTries = 3;

// One step over the network. What the network failed is asked again; a repository or a branch that is not there is told
// at once. A git program, whose failures do not say which they are, is asked as often where it is the first to ask, and
// once where the server has already answered the library: for the login or the certificate it may know.
template <typename Ask, typename ByGit>
auto step(Ask&& ask, ByGit&& by_git) -> decltype(by_git(kTries)) {
    if (!stated().empty()) return by_git(kTries);
    mcpp::effects::note_network_access();   // the envelope's `effects` (#648 A4)
    auto answer = ask();
    for (int attempt = 1; !answer && answer.error().kind == Failure::Network && attempt < kTries; ++attempt) {
        std::this_thread::sleep_for(std::chrono::seconds(attempt));
        answer = ask();
    }
    if (!answer && left_to_git(answer.error())) return by_git(answer.error().kind == Failure::Unsupported ? kTries : 1);
    return std::move(answer).transform_error([](library::Error&& e) { return Refusal{std::move(e.message), e.kind == Failure::Missing}; });
}

// ── the same by a git program ─────────────────────────────

// One attempt, its download drawn when it has a label; the output is kept whole
// for the failure message.
mcpp::run::RunResult attempt(const std::vector<std::string>& args, std::string_view label) {
    if (label.empty()) return run(args);
    std::string output;
    Drawn bar(label);
    auto out = run(args, {
        .idle = std::chrono::minutes{15},
        .on_line = [&](std::string_view line) {
            output.append(line).push_back('\n');
            auto g = mcpp::fetcher::parse_git_progress(line);
            if (g && g->phase == "Receiving objects") bar.to(g->percent);
        },
        .split_on_cr = true });
    out.output = std::move(output) + out.output;
    if (out.timed_out && out.exit_code == 0) out.exit_code = 124;
    bar.end(out.exit_code == 0);
    return out;
}

// A network step of git, asked for at most `tries` times, the last failure reported unchanged: a wrong address and a
// missing branch fail exactly as a transient fault does, so this cannot tell them apart. `between` runs after a failed
// attempt.
mcpp::run::RunResult with_retry(int tries, const std::vector<std::string>& args, const std::function<void()>& between = {},
                                std::string_view label = {}) {
    mcpp::effects::note_network_access();
    auto r = attempt(args, label);
    for (int n = 1; r.exit_code != 0 && r.exit_code != 127 && n < tries; ++n) {   // 127: no git, which a retry does not bring
        if (between) between();
        std::this_thread::sleep_for(std::chrono::seconds(n));
        r = attempt(args, label);
    }
    if (r.exit_code != 0 && between) between();
    return r;
}

Answer<std::string> default_branch_by_git(int tries, const std::string& remote) {
    const auto head = with_retry(tries, { "ls-remote", "--symref", remote, "HEAD" });
    if (head.exit_code != 0) return std::unexpected(Refusal{head.output});
    constexpr std::string_view kRef = "ref: refs/heads/";
    if (const auto p = head.output.find(kRef); p != std::string::npos) {
        const auto from = p + kRef.size();
        const auto end = head.output.find_first_of("\t \r\n", from);
        return head.output.substr(from, end == std::string::npos ? end : end - from);
    }
    for (const std::string candidate : { "main", "master" }) {
        const auto r = with_retry(tries, { "ls-remote", remote, "refs/heads/" + candidate });
        if (r.exit_code == 0 && !r.output.empty()) return candidate;
    }
    return std::unexpected(Refusal{"it announces no default branch and has neither `main` nor `master`"});
}

Answer<std::string> branch_tip_by_git(int tries, const std::string& remote, std::string_view branch) {
    const auto r = with_retry(tries, { "ls-remote", remote, std::format("refs/heads/{}", branch) });
    if (r.exit_code != 0) return std::unexpected(Refusal{r.output});
    std::string commit;
    std::istringstream(r.output) >> commit;
    if (commit.empty()) return std::unexpected(Refusal{{}, true});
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
Answer<void> clone_by_git(int tries, const Wanted& wanted, const fs::path& dir) {
    const auto at = mcpp::home::spelling(dir);
    const auto in_clone = [&](std::vector<std::string> args) {
        args.insert(args.begin(), { "-C", at });
        return args;
    };
    const auto checkout = [&] { return run(in_clone({ "checkout", "--quiet", wanted.at })); };

    std::vector<std::string> clone{ "clone", "--progress" };
    if (!wanted.tipOf.empty()) clone.insert(clone.end(), { "--depth", "1", "--branch", wanted.tipOf });
    clone.insert(clone.end(), { wanted.url, at });
    const auto r = with_retry(tries, clone, [&] { (void)mcpplibs::os::fs::remove_tree(dir); }, wanted.url);
    if (r.exit_code != 0) return std::unexpected(Refusal{r.output});
    auto done = checkout();
    if (done.exit_code != 0 && !wanted.tipOf.empty()) {
        auto fetched = with_retry(tries, in_clone({ "fetch", "--quiet", "--depth", "1", "origin", wanted.at }));
        if (fetched.exit_code != 0) fetched = with_retry(tries, in_clone({ "fetch", "--quiet", "--unshallow", "origin" }));
        if (fetched.exit_code == 0) done = checkout();
        else                        done.output += fetched.output;
    }
    if (done.exit_code != 0) return std::unexpected(Refusal{r.output + done.output});
    return {};
}

// The files of Git LFS come with a git that has git-lfs; what the library checked out are their pointers. A clone that
// git made has them already.
void fetch_large_files(const Wanted& wanted, const fs::path& dir, bool by_library) {
    const bool served = on_machine() && run({"lfs", "version"}).exit_code == 0;
    if (served && !by_library) return;
    auto whole = dir;
    whole += ".lfs";
    (void)mcpplibs::os::fs::remove_tree(whole);
    std::error_code ec;
    if (served && clone_by_git(kTries, wanted, whole)) {
        (void)mcpplibs::os::fs::remove_tree(dir);
        fs::rename(whole, dir, ec);
        if (!ec) return;
    }
    (void)mcpplibs::os::fs::remove_tree(whole);
    mcpp::diag::degraded("git/large-files", std::format("{} keeps files in Git LFS, which takes a git with git-lfs", wanted.url),
                         "the checkout holds the pointers to them in their place");
}

// `why`, without the address its reader was just told.
std::string said_of(std::string_view url, std::string why) {
    if (why.starts_with(url)) why.erase(0, std::min(why.size(), url.size() + (std::string_view(why).substr(url.size()).starts_with(": ") ? 2 : 0)));
    return why;
}

} // namespace

bool is_local_remote(std::string_view url) {
    if (url.starts_with("file://"))                     return true;
    if (url.contains("://"))                            return false;
    if (url.contains('@') && url.contains(':'))         return false;
    std::error_code ec;
    return fs::exists(fs::path(url), ec);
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

std::string head_commit(const fs::path& checkout) {
    auto commit = library::head_commit(checkout);
    return commit.empty() ? answer_of(checkout, {"rev-parse", "HEAD"}) : commit;
}

std::string origin_url(const fs::path& checkout) {
    auto url = library::origin_url(checkout);
    return url.empty() ? answer_of(checkout, {"config", "--get", "remote.origin.url"}) : url;
}

std::expected<std::string, std::string> default_branch(std::string_view url) {
    return step([&] { return library::default_branch(url); }, [&](int tries) { return default_branch_by_git(tries, std::string(url)); })
        .transform_error([&](const Refusal& r) {
            return std::format("the default branch of '{}' is not known: {}{}", url, said_of(url, r.why),
                               r.missing ? "\n  help: name one with tag, rev or branch" : "");
        });
}

std::expected<std::string, std::string> branch_tip(std::string_view url, std::string_view branch) {
    return step([&] { return library::branch_tip(url, branch); }, [&](int tries) { return branch_tip_by_git(tries, std::string(url), branch); })
        .transform_error([&](const Refusal& r) {
            return r.missing ? std::format("git branch '{}' not found in '{}'", branch, url)
                             : std::format("git branch '{}' of '{}' cannot be read: {}", branch, url, said_of(url, r.why));
        });
}

std::expected<void, std::string> clone_at(const Wanted& wanted, const fs::path& dir) {
    auto made = dir;
    made += std::format(".new-{}", mcpp::invocation::process_id());
    const auto discard = [&] { (void)mcpplibs::os::fs::remove_tree(made); };
    discard();
    std::error_code ec;
    fs::create_directories(made.parent_path(), ec);

    // What an interrupt cuts short is removed before mcpp ends.
    std::stop_source stop;
    const auto cleanup = mcpp::run::add_cleanup([&] { stop.request_stop(); discard(); });
    bool by_library = false;
    auto done = step([&] {
        Drawn bar(wanted.url);
        auto r = library::clone({ .url = wanted.url, .at = wanted.at, .whole_history = wanted.tipOf.empty() }, made,
                                { .progress = [&](const library::Progress& p) { if (p.total != 0) bar.to(100 * p.objects / p.total); },
                                  .stop = stop.get_token() });
        bar.end(r.has_value());
        by_library = r.has_value();
        return r;
    }, [&](int tries) { return clone_by_git(tries, wanted, made); });
    if (done && stated().empty() && library::uses_lfs(made)) fetch_large_files(wanted, made, by_library);
    mcpp::run::remove_cleanup(cleanup);

    if (done) {
        // At the name may be what an earlier mcpp left of a clone cut short, or another run's clone of the same commit.
        if (fs::exists(dir, ec) && !fs::exists(dir / ".git", ec)) (void)mcpplibs::os::fs::remove_tree(dir);
        const auto placed = mcpplibs::os::fs::place(made, dir);
        if (placed || fs::exists(dir / ".git", ec)) {
            discard();
            return {};
        }
        done = std::unexpected(Refusal{std::format("it could not be put in place at {}: {}", mcpp::home::spelling(dir), placed.error().message())});
    }
    discard();
    return std::unexpected(std::format("git clone of '{}' failed:\n{}", wanted.url, said_of(wanted.url, done.error().why)));
}

} // namespace mcpp::pm::git
