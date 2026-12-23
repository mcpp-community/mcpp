// mcpp.pm.index_copy -- the checkout of a project's git index.
//
// `[indices] <ns> = { url = "…" }` names a repository at a reference: a `rev`, a `tag`, a `branch`,
// or none, the remote's default branch. mcpp makes the checkout, at `<project>/.mcpp/indices/<ns>`,
// by the functions that fetch a git dependency, and the provider is given that directory as a local
// index. The provider used to clone the repository itself and knew neither the reference nor a
// change of the url, so a pinned index was read at the branch's head (mcpp#1116), a changed url kept
// the old copy (mcpp#1117), and a removed copy was not fetched again (mcpp#1118).
//
// A COPY STATES WHAT IT IS OF. `.git/mcpp-index` inside it holds the url, the reference and the
// commit, written before the copy takes its name: a directory with the record is a whole checkout,
// and one whose record says another url or reference is not the declared index.

export module mcpp.pm.index_copy;

import std;
import mcpp.pm.index_spec;

export namespace mcpp::pm::index_copy {

// Is the entry a repository mcpp checks out? A `path`, the builtin index and an artifact, which is
// the provider's to fetch, are not.
bool applies(const IndexSpec& spec);

// `rev = 1a2b…`, `tag = v1`, `branch = main`, or "the default branch".
std::string reference(const IndexSpec& spec);

// Does the entry name one commit for good? `mcpp index update` has nothing to renew there.
bool fixed(const IndexSpec& spec);

enum class State {
    Held,      // the copy is of the declared url and reference
    Unstated,  // a copy that does not say what it is of: one a bundle brought (`mcpp fetch --from`)
    Other,     // of another url or reference, or a link to a tree that is not mcpp's
    Absent,
};

struct Copy {
    std::filesystem::path dir;
    State                 state = State::Absent;
    std::string           commit;            // of a held copy
    bool                  recorded = false;  // whether the copy states it in these words
};

// What the project holds for the entry. Reads only.
Copy inspect(const std::filesystem::path& projectDir, const IndexSpec& spec);

// The declared reference, resolved now and checked out in place of what was there. The copy in
// place is kept when the reference still is its commit, and when the fetch fails.
std::expected<Copy, std::string> fetch(const std::filesystem::path& projectDir, const IndexSpec& spec);

// States a held copy in the entry's words: one an earlier mcpp left, or one pinned where it is.
void record(const Copy& copy, const IndexSpec& spec);

} // namespace mcpp::pm::index_copy

module :private;

import mcpp.config;
import mcpp.home;
import mcpp.invocation;
import mcpp.libs.path_identity;
import mcpp.pm.git_checkout;
import mcpplibs.os.fs;

namespace mcpp::pm::index_copy {

namespace fs = std::filesystem;

namespace {

// The strongest reference the entry states; both halves empty for none.
struct Reference { std::string kind, name; };

Reference reference_of(const IndexSpec& s) {
    if (!s.rev.empty())    return {"rev", s.rev};
    if (!s.tag.empty())    return {"tag", s.tag};
    if (!s.branch.empty()) return {"branch", s.branch};
    return {};
}

// What a copy says it is of: three lines of its record.
struct Stated { std::string url, reference, commit; };

fs::path record_file(const fs::path& dir) { return dir / ".git" / "mcpp-index"; }

std::optional<Stated> read_record(const fs::path& dir) {
    std::ifstream in(record_file(dir), std::ios::binary);
    Stated s;
    if (!std::getline(in, s.url) || !std::getline(in, s.reference) || !std::getline(in, s.commit)) return std::nullopt;
    return s;
}

// The provider served a repository of this machine through a link to it (a junction on Windows).
bool is_link(const fs::path& dir) {
    namespace id = mcpp::libs::path_identity;
    return id::resolved(dir) != id::resolved(dir.parent_path()) / dir.filename();
}

// The old copy, gone. A link is removed as the entry it is, never followed.
bool discard(const fs::path& dir) {
    std::error_code ec;
    if (!is_link(dir)) return mcpplibs::os::fs::remove_tree(dir).has_value();
    return fs::remove(dir, ec) || !ec;
}

void write_record(const fs::path& dir, const IndexSpec& spec, std::string_view commit) {
    std::ofstream(record_file(dir), std::ios::binary) << spec.url << '\n' << reference(spec) << '\n' << commit << '\n';
}

} // namespace

bool applies(const IndexSpec& spec) {
    return !spec.is_builtin() && !spec.is_local() && !spec.artifact_applicable();
}

std::string reference(const IndexSpec& spec) {
    const auto r = reference_of(spec);
    return r.kind.empty() ? "the default branch" : std::format("{} = {}", r.kind, r.name);
}

bool fixed(const IndexSpec& spec) { return !spec.rev.empty() || !spec.tag.empty(); }

Copy inspect(const fs::path& projectDir, const IndexSpec& spec) {
    Copy c{ .dir = mcpp::config::project_index_copy(projectDir, spec.name) };
    std::error_code ec;
    if (!fs::is_directory(c.dir, ec)) return c;
    if (is_link(c.dir)) {
        c.state = State::Other;
        return c;
    }
    auto says = read_record(c.dir);
    c.recorded = says.has_value();
    if (!says && !fs::is_directory(c.dir / ".git", ec)) {
        c.state = State::Unstated;
        return c;
    }
    // A clone an earlier mcpp had the provider make: the default branch's head of its origin. It is
    // the declared index when the entry asks for no more, so an upgrade moves no project to a newer one.
    if (!says) says = Stated{git::origin_url(c.dir), reference({}), git::head_commit(c.dir)};
    const bool here = !says->commit.empty() && says->url == spec.url;
    const bool asked = says->reference == reference(spec);
    const bool pinned = !spec.rev.empty() && says->commit.starts_with(spec.rev);   // `mcpp index pin` at the commit held
    c.recorded = c.recorded && asked;
    c.state = here && (asked || pinned) ? State::Held : State::Other;
    if (c.state == State::Held) c.commit = says->commit;
    return c;
}

void record(const Copy& copy, const IndexSpec& spec) { write_record(copy.dir, spec, copy.commit); }

std::expected<Copy, std::string> fetch(const fs::path& projectDir, const IndexSpec& spec) {
    auto have = inspect(projectDir, spec);
    if (have.state == State::Held && fixed(spec)) return have;

    const auto want = reference_of(spec);
    git::Wanted wanted{ .url = spec.url, .at = want.name };
    if (!fixed(spec)) {
        auto branch = want.name.empty() ? git::default_branch(spec.url) : want.name;
        if (!branch) return std::unexpected(branch.error());
        wanted.tipOf = std::move(*branch);
        auto tip = git::branch_tip(spec.url, wanted.tipOf);
        if (!tip) return std::unexpected(tip.error());
        wanted.at = std::move(*tip);
        if (have.state == State::Held && have.commit == wanted.at) return have;
    }

    // Beside its place, then renamed into it: an interrupted fetch leaves the copy in place whole.
    mcpp::home::mark_project_state(projectDir / ".mcpp");
    auto made = have.dir;
    made += std::format(".new-{}", mcpp::invocation::process_id());
    std::error_code ec;
    fs::create_directories(made.parent_path(), ec);
    discard(made);
    if (auto cloned = git::clone_at(wanted, made); !cloned) return std::unexpected(cloned.error());
    const auto commit = git::head_commit(made);
    write_record(made, spec, commit);

    if (!discard(have.dir))
        return std::unexpected(std::format("the old copy at {} could not be removed", mcpp::home::spelling(have.dir)));
    fs::rename(made, have.dir, ec);
    if (ec) {
        discard(made);
        // Another run of the same project put its copy there first.
        if (auto theirs = inspect(projectDir, spec); theirs.state == State::Held) return theirs;
        return std::unexpected(std::format("the copy at {} could not be put in place: {}",
                                           mcpp::home::spelling(have.dir), ec.message()));
    }
    return Copy{ .dir = have.dir, .state = State::Held, .commit = commit, .recorded = true };
}

} // namespace mcpp::pm::index_copy
