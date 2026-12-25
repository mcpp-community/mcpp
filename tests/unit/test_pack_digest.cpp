// The digest of a package's interface set (mcpp.pack.digest): a consumer computes it over the files of the
// extracted package, which a directory walk gives in another order than the staged tree it was made from.
import std;
import mcpplibs.mtest;
import mcpp.pack.digest;

using namespace mcpplibs::mtest;

namespace {

namespace fs = std::filesystem;

fs::path write(const fs::path& file, std::string_view text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
    return file;
}

}  // namespace

UTest files_of_one_name_have_an_order{"PackDigest/FilesOfOneNameHaveTheirOwnOrder", [] {
    const auto root = mcpplibs::mtest::temp_dir() / "include";
    const auto one = write(root / "iostream" / "zfstream.h", "struct one {};\n");
    const auto two = write(root / "iostream3" / "zfstream.h", "struct two {};\n");
    const auto other = write(root / "zlib.h", "int zlib;\n");

    const auto walked = mcpp::pack::interface_set_digest({one, two, other});
    expect(walked == mcpp::pack::interface_set_digest({two, one, other}));
    expect(walked == mcpp::pack::interface_set_digest({other, two, one}));

    // The files' names and bytes are still what the digest is of.
    write(two, "struct three {};\n");
    expect(walked != mcpp::pack::interface_set_digest({one, two, other}));
}};
