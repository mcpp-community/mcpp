// mcpp.libs.blob_store: one copy of a content under blobs/, linked into the entries that hold it
// (mcpp#1153).
import std;
import mcpplibs.mtest;
import mcpp.libs.blob_store;

using namespace mcpplibs::mtest;
namespace fs = std::filesystem;
namespace blobs = mcpp::libs::blob_store;

namespace {
void write(const fs::path& file, std::string_view text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}
std::string read(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
}  // namespace

UTest a_content_key_is_the_sha256_of_the_bytes{"BlobStore/AContentKeyIsTheSha256OfTheBytes", [] {
    const auto file = temp_dir() / "abc";
    write(file, "abc");
    expect(eq(blobs::content_key(file), std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")));
    write(file, "");
    expect(eq(blobs::content_key(file), std::string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855")));
    const std::string long_text(100000, 'x');
    write(file, long_text);
    expect(eq(blobs::content_key(file).size(), std::size_t{64}));
}};

UTest identical_files_share_one_inode{"BlobStore/IdenticalFilesShareOneInode", [] {
    const auto root = temp_dir();
    const auto a = root / "pkg/a/bmi/x.gcm";
    const auto b = root / "unit/a/b/bmi";
    write(a, "same bytes");
    write(b, "same bytes");
    expect(!blobs::link_into(root, a));
    expect(!blobs::link_into(root, b));
    expect(eq(fs::hard_link_count(a), std::uintmax_t{3})) << "blob and two entries did not share one inode";
    expect(fs::equivalent(a, b));
    expect(eq(read(a), std::string("same bytes")));
    expect(eq(read(b), std::string("same bytes")));
    const auto st = blobs::stats(root);
    expect(eq(st.blobs, std::uintmax_t{1}));
    expect(eq(st.saved, std::uintmax_t{10})) << "one of the two copies should be reported as saved";
    // Removing one entry leaves the other's bytes intact.
    fs::remove(a);
    expect(eq(read(b), std::string("same bytes")));
    // Removing the last entry leaves the blob as an orphan until collected.
    fs::remove(b);
    expect(eq(blobs::stats(root).orphanBytes, std::uintmax_t{10}));
    expect(eq(blobs::collect_orphans(root), std::uintmax_t{10}));
    expect(eq(blobs::stats(root).blobs, std::uintmax_t{0}));
}};

UTest a_compressible_file_round_trips_through_a_sidecar{"BlobStore/ACompressibleFileRoundTripsThroughASidecar", [] {
    const auto dir = temp_dir();
    const auto file = dir / "bmi.gcm";
    const std::string body(20000, 'a');
    write(file, body);
    const auto packed = blobs::compress_file(file);
    if (auto&& failed = expect(fatal(bool(packed))); !failed) failed << packed.error();
    expect(packed->compressed);
    expect(packed->after < packed->before);
    expect(!fs::exists(file)) << "the original was kept beside the sidecar";
    expect(blobs::is_compressed(file));
    expect(eq(fs::file_size(file.string() + std::string(blobs::kCompressedSuffix)), packed->after));
    expect(!blobs::expand_file(file));
    expect(eq(read(file), body));
    expect(!blobs::is_compressed(file));
    // A file that does not shrink keeps its original.
    const auto tiny = dir / "tiny";
    write(tiny, "abc");
    const auto small = blobs::compress_file(tiny);
    expect(fatal(bool(small)));
    expect(!small->compressed);
    expect(eq(read(tiny), std::string("abc")));
}};

UTest expanding_an_entry_restores_every_sidecar_and_clears_the_marker{"BlobStore/ExpandingAnEntryRestoresEverySidecarAndClearsTheMarker", [] {
    const auto entry = temp_dir() / "entry";
    const auto a = entry / "bmi/a.gcm";
    const auto b = entry / "obj/b.o";
    write(a, std::string(5000, 'x'));
    write(b, std::string(5000, 'y'));
    expect(blobs::compress_file(a)->compressed);
    expect(blobs::compress_file(b)->compressed);
    write(entry / std::string(blobs::kCompressedMarker), "\n");
    expect(eq(blobs::expand_entry(entry), std::uintmax_t{2}));
    expect(eq(read(a), std::string(5000, 'x')));
    expect(eq(read(b), std::string(5000, 'y')));
    expect(!fs::exists(entry / std::string(blobs::kCompressedMarker)));
}};

UTest different_contents_stay_distinct{"BlobStore/DifferentContentsStayDistinct", [] {
    const auto root = temp_dir();
    const auto a = root / "a";
    const auto b = root / "b";
    write(a, "one");
    write(b, "two");
    expect(!blobs::link_into(root, a));
    expect(!blobs::link_into(root, b));
    expect(!fs::equivalent(a, b));
    expect(eq(read(a), std::string("one")));
    expect(eq(read(b), std::string("two")));
    expect(eq(blobs::stats(root).blobs, std::uintmax_t{2}));
}};
