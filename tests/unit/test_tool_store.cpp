// The tool store's paths and keys. The key of a tool built from a `path`
// package names its tree by the digest of its content (mcpp#974), which
// test_source_digest.cpp covers.

import std;
import mcpplibs.mtest;
import mcpp.build.tool_store;
import mcpp.build.unit_cache;

using namespace mcpplibs::mtest;

namespace fs = std::filesystem;

// The sub-build scratch (mcpp#641, item 3). Every object path the sub-build
// writes is appended to it, so it spends no length on names the entry already
// records; it still separates two consumers of one entry, and a re-run by the
// same consumer finds the same directory.
UTest is_short_per_consumer_and_stable{"ToolStoreScratch/IsShortPerConsumerAndStable", [] {
    const fs::path cache{"/home/u/.mcpp/build-cache/v1"};
    const fs::path entry = cache / "tool" / "mcpplibs"
        / "installer@0.1.0+path.e285b2f02cb1c429" / "7005eaf9bd8c80ef";
    const auto a1 = mcpp::build::tool_store::scratch_dir(cache, entry, "/work/app");
    const auto a2 = mcpp::build::tool_store::scratch_dir(cache, entry, "/work/app");
    const auto b  = mcpp::build::tool_store::scratch_dir(cache, entry, "/work/other");
    const auto other = mcpp::build::tool_store::scratch_dir(
        cache, entry.parent_path() / "0000000000000000", "/work/app");

    expect(eq(a1, a2));
    expect(ne(a1, b));
    expect(ne(a1, other));
    expect(eq(a1.parent_path(), cache / "tool" / ".build"));
    expect(eq(a1.filename().string().size(), 16u)) << a1;
    // The old scratch lived inside the entry, as `<entry>/build-<16 hex>`.
    expect(lt(a1.generic_string().size(), (entry / "build-0123456789abcdef").generic_string().size()));
}};

// WHAT A TOOL WAS BUILT FROM (mcpp#1174): an entry of a path package serves where the files its build read hold what they
// held, and one of an earlier content of the tree serves the present one of the same shape.
namespace {
namespace store = mcpp::build::tool_store;

struct Store {
    fs::path dir = fs::temp_directory_path() / std::format("mcpp-tool-store-{:08x}", std::random_device{}());
    fs::path cache = dir / "cache";
    Store() { fs::create_directories(dir); }
    ~Store() { std::error_code ec; fs::remove_all(dir, ec); }

    void write(const fs::path& file, std::string_view text) const {
        fs::create_directories((dir / file).parent_path());
        std::ofstream(dir / file, std::ios::binary | std::ios::trunc) << text;
    }
    static store::Key key(std::string_view content) {
        store::Key k;
        k.indexName = "local"; k.packageName = "gen"; k.version = std::format("0.1.0+path.{}", content);
        k.targetName = "gen"; k.profile = "release";
        k.upstreamKeys = {"part@0.1.0+path.aaaaaaaaaaaaaaaa", "zlib@1.3.1"};
        return k;
    }
    // The entry of `k`, built in `tree` from the files `reads` (relative to it).
    fs::path keep(const store::Key& k, const fs::path& tree, std::vector<std::string> reads, bool whole = true,
                  std::string_view shape = "S") const {
        const auto entry = store::entry_dir(cache, k);
        fs::create_directories(entry / "bin");
        std::ofstream(entry / "bin/gen", std::ios::binary) << "tool";
        store::Inputs inputs{.whole = whole, .shape = std::string(shape)};
        for (auto& r : reads)
            inputs.reads.push_back({r, mcpp::build::unit_cache::stamp_of(tree / r).value_or(mcpp::build::unit_cache::Stamp{})});
        store::state_inputs(entry, inputs);
        store::write_entry(entry, k, std::array{std::string("bin/gen")}, tree);
        return entry;
    }
    std::optional<fs::path> find(const store::Key& k, const fs::path& tree, std::string_view shape = "S") const {
        return store::find_entry(cache, k, shape, tree, "");
    }
};
}  // namespace

UTest an_entry_serves_while_what_its_build_read_holds{"ToolStoreInputs/AnEntryServesWhileWhatItsBuildReadHolds", [] {
    const Store s;
    const auto tree = s.dir / "one/tools/gen";
    s.write("one/tools/gen/main.cpp", "int main() {}");
    s.write("one/shared/value.h", "1");
    const auto entry = s.keep(s.key("1111111111111111"), tree, {"main.cpp", "../../shared/value.h"});
    expect(fatal(s.find(s.key("1111111111111111"), tree) == std::optional(entry)));
    // The tree has another content, and what the tool read is as it was: its entry serves, where it is.
    expect(s.find(s.key("2222222222222222"), tree) == std::optional(entry));
    expect(!s.find(s.key("2222222222222222"), tree, "another shape"));
    auto other = s.key("2222222222222222");
    other.features = {"x"};
    expect(!s.find(other, tree)) << "another key but for the content";
    // Another checkout compares its own files, by content.
    s.write("two/tools/gen/main.cpp", "int main() {}");
    s.write("two/shared/value.h", "1");
    expect(s.find(s.key("1111111111111111"), s.dir / "two/tools/gen") == std::optional(entry));
    s.write("two/shared/value.h", "2");
    expect(!s.find(s.key("1111111111111111"), s.dir / "two/tools/gen"));
    // A file it read changed, one the tree's digest may not hold among them.
    s.write("one/shared/value.h", "2");
    expect(!s.find(s.key("1111111111111111"), tree));
    fs::remove(s.dir / "one/shared/value.h");
    expect(!s.find(s.key("1111111111111111"), tree)) << "and one that is gone";
}};

UTest an_entry_of_a_build_that_ran_other_steps_serves_its_own_tree{"ToolStoreInputs/AnEntryOfABuildThatRanOtherStepsServesItsOwnTree", [] {
    const Store s;
    const auto tree = s.dir / "gen";
    s.write("gen/main.cpp", "int main() {}");
    const auto entry = s.keep(s.key("1111111111111111"), tree, {"main.cpp"}, /*whole=*/false);
    expect(s.find(s.key("1111111111111111"), tree) == std::optional(entry));
    expect(!s.find(s.key("2222222222222222"), tree)) << "a program or an action may have read what changed";
    // One written before entries stated their inputs is built again.
    fs::remove(entry / "inputs.tsv");
    expect(!s.find(s.key("1111111111111111"), tree));
}};

UTest an_entry_beside_another_of_its_key_is_found{"ToolStoreInputs/AnEntryBesideAnotherOfItsKeyIsFound", [] {
    // Two checkouts whose trees are equal and whose files beyond them differ: one key, two tools.
    const Store s;
    for (const std::string_view at : {"one", "two"}) {
        s.write(std::format("{}/gen/main.cpp", at), "int main() {}");
        s.write(std::format("{}/value.h", at), at);
    }
    const auto first = s.keep(s.key("1111111111111111"), s.dir / "one/gen", {"main.cpp", "../value.h"});
    auto k = s.key("1111111111111111");
    k.observed = "0123456789abcdef";
    const auto second = s.keep(k, s.dir / "two/gen", {"main.cpp", "../value.h"});
    expect(ne(first, second));
    expect(s.find(s.key("1111111111111111"), s.dir / "one/gen") == std::optional(first));
    expect(s.find(s.key("1111111111111111"), s.dir / "two/gen") == std::optional(second));
}};

UTest the_directory_of_a_tools_build_does_not_name_the_content{"ToolStoreScratch/TheDirectoryOfAToolsBuildDoesNotNameTheContent", [] {
    // The unit cache's key holds the directory a unit is compiled in.
    const auto at = [](std::string_view content) {
        const auto k = Store::key(content);
        return store::scratch_dir("/c", store::entry_dir("/c", store::without_contents(k)), "/work/app");
    };
    expect(eq(at("1111111111111111"), at("2222222222222222")));
    auto k = Store::key("1111111111111111");
    k.profile = "dev";
    expect(ne(store::scratch_dir("/c", store::entry_dir("/c", store::without_contents(k)), "/work/app"), at("1111111111111111")));
}};
