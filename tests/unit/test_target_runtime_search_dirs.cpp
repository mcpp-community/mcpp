import std;
import mcpplibs.mtest;
import mcpp.manifest;
import mcpp.build.prepare;

using namespace mcpplibs::mtest;

namespace cfgpred = mcpp::build::cfgpred;

// `[target.<sel>.runtime] runtime_search_dirs` (SPEC-014 §4.8). A library package with
// the builds of two C++ libraries for one triple holds two shared libraries of one name,
// and each leg's own directory is searched first: the merge puts a matching selector's
// directories before the top-level ones.
namespace {

constexpr const char* kSrc = R"(
[package]
name    = "rsd"
version = "0.1.0"

[runtime]
runtime_search_dirs = ["lib/common"]

[target.'cfg(all(arch = "x86_64", os = "linux", env = "gnu"))'.runtime]
runtime_search_dirs = ["lib/x86_64-linux-gnu/shared"]

[target.'cfg(all(arch = "x86_64", os = "linux", env = "musl"))'.runtime]
runtime_search_dirs = ["lib/x86_64-linux-musl/shared"]
)";

std::vector<std::filesystem::path> searched_for(std::string_view triple) {
    auto m = mcpp::manifest::parse_string(kSrc);
    expect(m.has_value());
    if (!m) return {};
    mcpp::build::merge_conditional_config(*m, cfgpred::context_for(triple));
    return m->runtimeConfig.linkIntent.runtimeSearchDirs;
}

} // namespace

UTest search_dirs_follow_the_selector{"TargetRuntimeSearchDirs/ATargetsOwnAreSearchedBeforeThoseOfAll", [] {
    const std::vector<std::filesystem::path> gnu{"lib/x86_64-linux-gnu/shared", "lib/common"};
    const std::vector<std::filesystem::path> musl{"lib/x86_64-linux-musl/shared", "lib/common"};
    const std::vector<std::filesystem::path> other{"lib/common"};
    expect(searched_for("x86_64-linux-gnu") == gnu);
    expect(searched_for("x86_64-linux-musl") == musl);
    expect(searched_for("aarch64-linux-gnu") == other);
}};

// A table of this key alone is a condition that says something, and no key of it is unknown.
UTest a_table_of_search_dirs_alone_is_kept{"TargetRuntimeSearchDirs/ATableOfThisKeyAloneIsKeptAndKnown", [] {
    auto m = mcpp::manifest::parse_string(R"(
[package]
name    = "rsd"
version = "0.1.0"

[target.linux.runtime]
runtime_search_dirs = ["lib/shared"]
)");
    expect(fatal(m.has_value()));
    expect(eq(m->conditionalConfigs.size(), std::size_t{1}));
    for (auto const& warning : m->schemaWarnings) expect(!warning.contains("runtime_search_dirs")) << warning;
}};
