import std;
import mcpplibs.mtest;
import mcpp.provider.roots;

using namespace mcpplibs::mtest;

namespace roots = mcpp::provider::roots;

// THE STORE'S PAYLOADS A GRAPH NAMES (design 2026-11-22 §3.11): each root a build registers is a
// payload of the home's store that its graph names. On Windows one store has several spellings in
// one graph: mcpp as an ok image kept the reused home as the machine's xlings names it and joined
// `/data/xpkgs` to it, the graph named the toolchain with `/` throughout, and the reuse lane's build
// registered no root (ci-reuse, windows-2025, 2026-12-20).
UTest a_store_spelled_with_either_separator_is_found_where_both_separate{
    "ProviderRoots/AStoreSpelledWithEitherSeparatorIsFoundWhereBothSeparate", [] {
    const std::filesystem::path store = "C:\\Users\\runneradmin\\.xlings/data/xpkgs";
    const std::string graph =
        "rule cxx\n  command = C$:/Users/runneradmin/.xlings/data/xpkgs/xim-x-llvm/23.1.3/bin/clang++.exe $in\n"
        "  deps = c:\\users\\RUNNERADMIN\\.xlings\\data\\xpkgs\\xim-x-ninja\\1.13.2-mcpp.1\\ninja.exe\n";
    const auto found = roots::named_in(graph, store, {.backslashSeparates = true, .caseInsensitive = true});
    expect(eq(found.size(), std::size_t{2})) << "found: " << found.size();
    expect(std::ranges::contains(found, std::string("xim-x-llvm/23.1.3")));
    expect(std::ranges::contains(found, std::string("xim-x-ninja/1.13.2-mcpp.1")))
        << "the payload is read as the graph spells it";
}};

// Where `\` is a character of a name and letters have case, a name is its bytes: a store spelled
// with another case is another directory.
UTest a_store_is_its_spelling_elsewhere{"ProviderRoots/AStoreIsItsSpellingElsewhere", [] {
    const std::filesystem::path store = "/home/u/.xlings/data/xpkgs";
    const std::string graph =
        "command = /home/u/.xlings/data/xpkgs/xim-x-gcc/16.2.0/bin/g++ "
        "/HOME/U/.xlings/data/xpkgs/xim-x-glibc/2.44.3/lib "
        "/home/u/.xlings/data/xpkgs/xim-x-gcc/16.2.0/lib64\n";
    const auto found = roots::named_in(graph, store, {});
    expect(eq(found.size(), std::size_t{1}));
    expect(std::ranges::contains(found, std::string("xim-x-gcc/16.2.0"))) << "one payload, named twice";
}};
