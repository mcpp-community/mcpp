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

// SEVERAL BUILDS RENEW ONE ROOT AT ONCE: a workspace built from two terminals, a matrix of targets. Where a volume
// exchanges two names by renames the root is absent in between, and a build that met the others at every attempt
// reported that the store's roots of this build were not registered (scan of the target matrix, windows-2022).
UTest a_root_is_renewed_by_any_number_of_builds_at_once{"ProviderRoots/ARootIsRenewedByAnyNumberOfBuildsAtOnce", [] {
    namespace fs = std::filesystem;
    const auto home = fs::temp_directory_path() / std::format("mcpp-roots-{:08x}", std::random_device{}());
    fs::create_directories(home / "xpkgs/xim-x-llvm/23.1.3");
    fs::create_directories(home / "roots/mcpp");
    const auto root = home / "roots/mcpp/xim-x-llvm@23.1.3";
    const auto target = fs::path("../../xpkgs/xim-x-llvm/23.1.3");
    std::vector<std::string> refused(8);
    {
        std::vector<std::jthread> builds;
        for (auto& why : refused) builds.emplace_back([&] {
            for (int turn = 0; turn < 40 && why.empty(); ++turn)
                if (auto r = roots::renew(target, root); !r) why = r.error();
        });
    }
    for (const auto& why : refused) expect(why.empty()) << why;
    expect(fs::is_directory(root)) << "the root reaches its payload";
    const auto left = std::ranges::distance(fs::directory_iterator(home / "roots/mcpp"), fs::directory_iterator{});
    expect(eq(left, std::ptrdiff_t{1})) << "nothing stays beside the root: " << left;
    std::error_code ec;
    fs::remove_all(home, ec);
}};
