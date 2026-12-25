// The files a header directory gives a library package (mcpp.pack.library).
import std;
import mcpplibs.mtest;
import mcpp.pack.library;

using namespace mcpplibs::mtest;
namespace fs = std::filesystem;

namespace {

std::vector<std::string> headers(const fs::path& dir, const fs::path& package, std::vector<fs::path> units = {}) {
    std::vector<std::string> out;
    for (auto const& file : mcpp::pack::header_files(dir, package, units)) out.push_back(file.generic_string());
    return out;
}

} // namespace

UTest header_directories{"PackHeaders/ADirectoryGivesItsOwnFilesAndNoneOfTheStores", [] {
    using Names = std::vector<std::string>;
    const auto root = mcpplibs::mtest::temp_dir() / "version";
    for (auto const* file : {".xpkg/pkgs/a.lua", ".xpkg.lua", ".xlings-resolution.json", "a.h", "a.cpp",
                             "include/data", "include/target/b.h", "target/c.h", "src/target/d.h", "src/d.cppm"}) {
        fs::create_directories((root / file).parent_path());
        std::ofstream(root / file) << "int x;\n";
    }
    // A directory of headers gives each of its files, one named `target` among them.
    expect(eq(headers(root / "include", root), Names{"data", "target/b.h"}));
    // One that is source gives its headers; the package's own directory holds the build directory too.
    expect(eq(headers(root / "src", root, {root / "src/d.cppm"}), Names{"target/d.h"}));
    expect(eq(headers(root, root), Names{"a.h", "include/target/b.h", "src/target/d.h"}));
    // The records a store keeps in a version's directory are none of the package's files.
    expect(eq(headers(root / ".xpkg", root), Names{}));
    expect(eq(headers(root, root / "elsewhere"),
              Names{"a.cpp", "a.h", "include/data", "include/target/b.h", "src/d.cppm", "src/target/d.h", "target/c.h"}));
}};
