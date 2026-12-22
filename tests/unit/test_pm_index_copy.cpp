// The checkout of a project's git index and what it says it is of (mcpp#1116, mcpp#1117, mcpp#1118).
// The fetch itself is git's, and its cases are tests/e2e/index/git.cpp.
import std;
import mcpplibs.mtest;
import mcpp.pm.index_copy;
import mcpp.pm.index_spec;

using namespace mcpplibs::mtest;
namespace fs = std::filesystem;
namespace copy = mcpp::pm::index_copy;
using mcpp::pm::IndexSpec;

namespace {

constexpr std::string_view kCommit = "1a2b3c4d5e6f708192a3b4c5d6e7f80910213243";

// A project whose index `acme` was fetched as `spec`, at kCommit.
struct Project {
    fs::path root = fs::temp_directory_path() / std::format("mcpp-index-copy-{:x}", std::random_device{}());
    explicit Project(const IndexSpec& spec) {
        const auto dir = root / ".mcpp" / "indices" / "acme";
        fs::create_directories(dir / ".git");
        copy::record({.dir = dir, .commit = std::string(kCommit)}, spec);
    }
    ~Project() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
};

IndexSpec entry(std::string rev = {}, std::string tag = {}, std::string branch = {}) {
    return {.name = "acme", .url = "https://example.invalid/acme.git", .rev = std::move(rev), .tag = std::move(tag), .branch = std::move(branch)};
}

}  // namespace

UTest a_copy_is_held_for_what_it_was_fetched_as{"PmIndexCopy/HeldForWhatItWasFetchedAs", [] {
    const Project project{entry({}, "v1")};
    const auto have = copy::inspect(project.root, entry({}, "v1"));
    expect(have.state == copy::State::Held);
    expect(have.recorded);
    expect(eq(have.commit, std::string(kCommit)));

    auto elsewhere = entry({}, "v1");
    elsewhere.url = "https://example.invalid/fork.git";
    expect(copy::inspect(project.root, elsewhere).state == copy::State::Other);
    expect(copy::inspect(project.root, entry({}, "v2")).state == copy::State::Other);
    expect(copy::inspect(project.root, entry({}, {}, "v1")).state == copy::State::Other) << "a branch of the tag's name is another reference";
    expect(copy::inspect(project.root, entry()).state == copy::State::Other);
}};

// `mcpp index pin` writes the commit in use: nothing is fetched for it, and the record is brought up to it.
UTest a_pin_at_the_commit_held_is_held{"PmIndexCopy/PinAtTheCommitHeldIsHeld", [] {
    const Project project{entry()};
    const auto pinned = copy::inspect(project.root, entry(std::string(kCommit)));
    expect(pinned.state == copy::State::Held);
    expect(!pinned.recorded);
    expect(copy::inspect(project.root, entry(std::string(kCommit.substr(0, 10)))).state == copy::State::Held);
    expect(copy::inspect(project.root, entry("0000000")).state == copy::State::Other);
}};

UTest what_is_not_a_checkout{"PmIndexCopy/WhatIsNotACheckout", [] {
    const Project project{entry()};
    expect(copy::inspect(project.root / "none", entry()).state == copy::State::Absent);
    // What `mcpp fetch --from` brings holds the packages and no repository.
    fs::remove_all(project.root / ".mcpp/indices/acme/.git");
    expect(copy::inspect(project.root, entry()).state == copy::State::Unstated);
}};

UTest which_entries_are_checked_out{"PmIndexCopy/WhichEntriesAreCheckedOut", [] {
    expect(copy::applies(entry()));
    auto local = entry();
    local.path = "vendor/index";
    expect(!copy::applies(local));
    auto artifact = entry();
    artifact.artifact = "https://example.invalid/acme";
    expect(!copy::applies(artifact));
    artifact.rev = "1a2b3c4";
    expect(copy::applies(artifact)) << "a pin forces git";
    expect(eq(copy::reference(entry("1a2b3c4", "v1")), std::string("rev = 1a2b3c4"))) << "the strongest reference";
    expect(eq(copy::reference(entry()), std::string("the default branch")));
    expect(copy::fixed(entry({}, "v1")));
    expect(!copy::fixed(entry({}, {}, "main")));
}};
