// mcpp.libs.blob_store — one copy of each build-cache payload, by its content (mcpp#1153).
//
// The build cache kept the same BMI or object bytes once per entry: two feature selections of
// one package, or two manifests of one unit, wrote the identical file under two keys. The bytes
// of a cache entry never change after publication (docs/25), so an entry can name a payload by a
// hard link to one blob instead of holding its own copy. The store keeps the blob under
// `blobs/<first two hex digits>/<rest of the SHA-256>`; an entry that is removed drops its link,
// and a blob whose last entry link is gone is an orphan `collect_orphans` removes.
//
// A file system that refuses a hard link (a volume without links, an account without the
// privilege) leaves the entry as it was: deduplication is an optimisation and never a reason a
// build fails. The metadata files of an entry (`entry.json`, `manifest.tsv`, `std-module.json`,
// `sizes`) are never linked: a use updates their time, and an inode shared by two entries would
// then record a use on both.

export module mcpp.libs.blob_store;

import std;

export namespace mcpp::libs::blob_store {

// A compressed payload keeps the original name plus this suffix, and an entry
// holding any compressed payload carries a marker at its root. Both are read
// by collection (`cache stats`), by `cache verify`, and by the readers that
// materialise a cold entry before using it.
inline constexpr std::string_view kCompressedSuffix = ".mcpp.zst";
inline constexpr std::string_view kCompressedMarker = ".mcpp-compressed";

// The lowercase SHA-256 of `file`'s bytes; empty when the file cannot be read.
std::string content_key(const std::filesystem::path& file);

struct Compression {
    bool          compressed = false;
    std::uintmax_t before = 0;
    std::uintmax_t after  = 0;
};

// Compress `file` to `file.mcpp.zst` (a zstd frame with a checksum) and remove
// the original when the frame is smaller; otherwise leave `file` as it is.
// A file that is already compressed is refused by the caller; this never
// leaves both the original and a smaller sidecar behind.
std::expected<Compression, std::string> compress_file(const std::filesystem::path& file, int level = 3);

// Materialise `file` from `file.mcpp.zst` when the sidecar exists and remove
// the sidecar. No-op when there is none.
std::error_code expand_file(const std::filesystem::path& file);

// Expand every compressed payload under `entry`; remove the entry's compressed
// marker when no sidecar remains. Returns how many files were expanded.
std::uintmax_t expand_entry(const std::filesystem::path& entry);

// Whether `file` currently has a compressed sidecar.
bool is_compressed(const std::filesystem::path& file);

// Replace `file` by a hard link to the blob holding its bytes under `root/blobs`. The first
// writer of a content links its file into the store; later writers link their file to the blob.
// The file keeps its bytes and size in every outcome.
std::error_code link_into(const std::filesystem::path& root, const std::filesystem::path& file);

// `link_into` for a list of files named below `entry` (as the entry's `sizes` file spells them).
std::error_code link_entry(const std::filesystem::path& root, const std::filesystem::path& entry,
                           std::span<const std::string> files);

// Remove the blobs no entry names any more and return the bytes they held. A blob another entry
// still links to has a link count above one and is kept.
std::uintmax_t collect_orphans(const std::filesystem::path& root);

struct BlobStats {
    std::uintmax_t blobs       = 0;   // blob files in the store
    std::uintmax_t bytes       = 0;   // bytes of all blobs, one copy per content
    std::uintmax_t saved       = 0;   // entry copies a blob link replaces
    std::uintmax_t orphanBytes = 0;   // blobs no entry links to
};

// What the store holds and how much entry storage its links save.
//
// `saved` counts the entry copies beyond the first: a blob linked by two entries is one physical
// copy where the cache would have held two, so the size of one copy is saved. The store's own
// link is a name, not a copy. A blob with a link count of one is an orphan: it costs its bytes
// and saves nothing.
BlobStats stats(const std::filesystem::path& root);

} // namespace mcpp::libs::blob_store

module :private;

import mcpp.libs.copy;
import mcpplibs.mwrap.zstd;

namespace zsm = mcpplibs::mwrap::zstd::macros;

namespace mcpp::libs::blob_store {

namespace {

namespace fs = std::filesystem;

// ─── SHA-256 (FIPS 180-4) ──────────────────────────────────────────────

constexpr std::array<std::uint32_t, 64> kRound{{
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
}};

constexpr std::uint32_t rotr(std::uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

struct Sha256 {
    std::array<std::uint32_t, 8> h{{0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                    0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19}};
    std::array<unsigned char, 64> block{};
    std::size_t used = 0;
    std::uint64_t bytes = 0;

    void compress() {
        std::array<std::uint32_t, 64> w{};
        for (int i = 0; i < 16; ++i)
            w[i] = (std::uint32_t(block[i * 4]) << 24) | (std::uint32_t(block[i * 4 + 1]) << 16)
                 | (std::uint32_t(block[i * 4 + 2]) << 8) | std::uint32_t(block[i * 4 + 3]);
        for (int i = 16; i < 64; ++i) {
            const auto s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const auto s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        auto a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            const auto s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            const auto ch = (e & f) ^ (~e & g);
            const auto t1 = hh + s1 + ch + kRound[i] + w[i];
            const auto s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            const auto maj = (a & b) ^ (a & c) ^ (b & c);
            const auto t2 = s0 + maj;
            hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }

    void update(const unsigned char* data, std::size_t n) {
        bytes += n;
        while (n > 0) {
            const auto take = std::min(n, block.size() - used);
            std::copy_n(data, take, block.begin() + static_cast<std::ptrdiff_t>(used));
            used += take;
            data += take;
            n -= take;
            if (used == block.size()) { compress(); used = 0; }
        }
    }

    std::string finish() {
        const auto bitCount = bytes * 8;
        block[used++] = 0x80;
        if (used > 56) {
            std::fill(block.begin() + static_cast<std::ptrdiff_t>(used), block.end(), 0);
            compress();
            used = 0;
        }
        std::fill(block.begin() + static_cast<std::ptrdiff_t>(used), block.begin() + 56, 0);
        for (int i = 0; i < 8; ++i)
            block[56 + i] = static_cast<unsigned char>(bitCount >> (56 - i * 8));
        compress();
        static constexpr char hex[] = "0123456789abcdef";
        std::string out;
        out.reserve(64);
        for (auto word : h)
            for (int i = 7; i >= 0; --i)
                out += hex[(word >> (i * 4)) & 0xf];
        return out;
    }
};

fs::path blob_path(const fs::path& root, std::string_view key) {
    return root / "blobs" / std::string(key.substr(0, 2)) / std::string(key.substr(2));
}

// Whether `blob` holds the same size as `file`.
bool same_size(const fs::path& a, const fs::path& b) {
    std::error_code ec;
    const auto sa = fs::file_size(a, ec);
    if (ec) return false;
    const auto sb = fs::file_size(b, ec);
    return !ec && sa == sb;
}

// A temporary name beside `file`; the link is renamed onto the file, so a reader never sees it
// absent.
fs::path beside(const fs::path& file) {
    auto tmp = file;
    tmp += std::format(".mcpp-blob-{:08x}", std::random_device{}());
    return tmp;
}

} // namespace

std::string content_key(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return {};
    Sha256 hash;
    std::array<unsigned char, 64 * 1024> buf{};
    while (in) {
        in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
        if (const auto got = in.gcount(); got > 0) hash.update(buf.data(), static_cast<std::size_t>(got));
    }
    if (in.bad()) return {};
    return hash.finish();
}

std::error_code link_into(const fs::path& root, const fs::path& file) {
    std::error_code ec;
    if (!fs::is_regular_file(file, ec) || ec) return ec;
    const auto size = fs::file_size(file, ec);
    if (ec) return ec;
    if (size == 0) return {};
    const auto key = content_key(file);
    if (key.empty()) return std::make_error_code(std::errc::io_error);
    const auto blob = blob_path(root, key);
    fs::create_directories(blob.parent_path(), ec);
    if (ec) return ec;

    // Already the blob's inode: nothing to do.
    if (fs::exists(blob, ec) && !ec) {
        if (!same_size(file, blob)) return {};   // a hash collision is never linked
        if (fs::equivalent(file, blob, ec) && !ec) return {};
    } else {
        // The first writer: the entry file's inode becomes the blob. The entry keeps its name;
        // the store gains one link to the same bytes.
        fs::create_hard_link(file, blob, ec);
        if (!ec) return {};
        // Another writer may have put the blob in place between the checks. Same content, same
        // size: fall through to link this entry's file to it. Any other failure leaves the entry
        // file untouched.
        std::error_code probe;
        if (!fs::exists(blob, probe) || probe) return ec;
        if (!same_size(file, blob)) return {};
    }

    const auto tmp = beside(file);
    ec.clear();
    fs::create_hard_link(blob, tmp, ec);
    if (ec) return ec;
    fs::rename(tmp, file, ec);
    if (ec) {
        // Some systems do not rename over an existing file. The temporary link
        // already holds the right bytes, so the old name can be removed first.
        std::error_code rm;
        fs::remove(file, rm);
        ec.clear();
        fs::rename(tmp, file, ec);
        if (ec) {
            // Leave the entry whole even when neither rename works: a copy is
            // not deduplicated but holds the bytes.
            const auto copied = mcpp::libs::copy::file(blob, file);
            std::error_code rm2;
            fs::remove(tmp, rm2);
            return copied ? copied : ec;
        }
    }
    return ec;
}

std::error_code link_entry(const fs::path& root, const fs::path& entry,
                           std::span<const std::string> files) {
    std::error_code last;
    for (const auto& rel : files) {
        const fs::path file = entry / fs::path(rel);
        if (auto ec = link_into(root, file); ec) last = ec;
    }
    return last;
}

std::uintmax_t collect_orphans(const fs::path& root) {
    std::uintmax_t freed = 0;
    std::error_code ec;
    const auto blobs = root / "blobs";
    if (!fs::is_directory(blobs, ec) || ec) return 0;
    for (auto it = fs::recursive_directory_iterator(blobs, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        std::error_code fe;
        if (!it->is_regular_file(fe) || fe) continue;
        const auto links = fs::hard_link_count(it->path(), fe);
        if (fe || links > 1) continue;
        const auto size = fs::file_size(it->path(), fe);
        if (fs::remove(it->path(), fe) && !fe) freed += size;
    }
    return freed;
}

std::string read_all(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return {};
    return {std::istreambuf_iterator<char>(in), {}};
}

std::error_code write_atomic(const fs::path& file, std::string_view bytes) {
    const auto tmp = beside(file);
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return std::make_error_code(std::errc::io_error);
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        if (!out) { std::error_code ec; fs::remove(tmp, ec); return std::make_error_code(std::errc::io_error); }
    }
    std::error_code ec;
    fs::rename(tmp, file, ec);
    if (ec) {
        // Some systems do not rename over an existing file.
        std::error_code rm;
        fs::remove(file, rm);
        ec.clear();
        fs::rename(tmp, file, ec);
    }
    if (ec) std::filesystem::remove(tmp, ec);
    return ec;
}

bool has_suffix(const fs::path& p, std::string_view suffix) {
    const auto name = p.filename().string();
    return name.size() > suffix.size() && name.ends_with(suffix);
}

std::expected<Compression, std::string> compress_file(const fs::path& file, int level) {
    std::error_code ec;
    if (!fs::is_regular_file(file, ec) || ec) return Compression{};
    const auto data = read_all(file);
    if (data.empty()) return Compression{false, 0, 0};
    std::string packed;
    packed.resize(ZSTD_compressBound(data.size()));
    ZSTD_CCtx* cctx = ZSTD_createCCtx();
    if (!cctx) return std::unexpected(std::string("zstd: cannot create a compression context"));
    ZSTD_CCtx_setParameter(cctx, ZSTD_c_compressionLevel, level);
    ZSTD_CCtx_setParameter(cctx, ZSTD_c_checksumFlag, 1);
    ZSTD_CCtx_setParameter(cctx, ZSTD_c_contentSizeFlag, 1);
    const auto written = ZSTD_compress2(cctx, packed.data(), packed.size(),
                                        data.data(), data.size());
    ZSTD_freeCCtx(cctx);
    if (ZSTD_isError(written))
        return std::unexpected(std::format("zstd: {}", ZSTD_getErrorName(written)));
    if (written >= data.size())
        return Compression{false, data.size(), static_cast<std::uintmax_t>(written)};
    packed.resize(written);
    auto sidecar = file;
    sidecar += kCompressedSuffix;
    if (auto wec = write_atomic(sidecar, packed); wec)
        return std::unexpected(std::format("cache compression: {}", wec.message()));
    fs::remove(file, ec);
    if (ec) {
        std::error_code rm;
        fs::remove(sidecar, rm);
        return std::unexpected(std::format("cache compression: {}", ec.message()));
    }
    return Compression{true, data.size(), static_cast<std::uintmax_t>(written)};
}

bool is_compressed(const fs::path& file) {
    auto sidecar = file;
    sidecar += kCompressedSuffix;
    std::error_code ec;
    return fs::is_regular_file(sidecar, ec) && !ec;
}

std::error_code expand_file(const fs::path& file) {
    auto sidecar = file;
    sidecar += kCompressedSuffix;
    std::error_code ec;
    if (!fs::is_regular_file(sidecar, ec) || ec) return {};
    const auto data = read_all(sidecar);
    if (data.empty()) return std::make_error_code(std::errc::invalid_argument);
    const auto size = ZSTD_getFrameContentSize(data.data(), data.size());
    if (size == zsm::ZSTD_CONTENTSIZE_ERROR || size == zsm::ZSTD_CONTENTSIZE_UNKNOWN)
        return std::make_error_code(std::errc::invalid_argument);
    std::string out;
    out.resize(static_cast<std::size_t>(size));
    const auto n = ZSTD_decompress(out.data(), out.size(), data.data(), data.size());
    if (ZSTD_isError(n) || n != size)
        return std::make_error_code(std::errc::invalid_argument);
    if (auto wec = write_atomic(file, out); wec) return wec;
    fs::remove(sidecar, ec);
    return ec;
}

std::uintmax_t expand_entry(const fs::path& entry) {
    std::vector<fs::path> sidecars;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(entry, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        std::error_code fe;
        if (it->is_regular_file(fe) && !fe && has_suffix(it->path(), kCompressedSuffix))
            sidecars.push_back(it->path());
    }
    std::uintmax_t expanded = 0;
    bool remaining = false;
    for (const auto& sidecar : sidecars) {
        const auto name = sidecar.filename().string();
        const auto original = sidecar.parent_path()
            / name.substr(0, name.size() - kCompressedSuffix.size());
        if (auto ec2 = expand_file(original); ec2) remaining = true;
        else ++expanded;
    }
    // The marker is gone once nothing compressed is left.
    if (!remaining) {
        std::error_code rm;
        fs::remove(entry / std::string(kCompressedMarker), rm);
    }
    return expanded;
}

BlobStats stats(const fs::path& root) {
    BlobStats out;
    std::error_code ec;
    const auto blobs = root / "blobs";
    if (!fs::is_directory(blobs, ec) || ec) return out;
    for (auto it = fs::recursive_directory_iterator(blobs, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        std::error_code fe;
        if (!it->is_regular_file(fe) || fe) continue;
        const auto size = fs::file_size(it->path(), fe);
        const auto links = fs::hard_link_count(it->path(), fe);
        if (fe) continue;
        ++out.blobs;
        out.bytes += size;
        if (links <= 1) out.orphanBytes += size;
        else if (links > 2) out.saved += size * (links - 2);
    }
    return out;
}

} // namespace mcpp::libs::blob_store
