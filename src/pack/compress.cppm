// mcpp.pack.compress — the compression of a package's container (SPEC-014 §5).
//
// `mcpp pack` writes an archive in one of three compressions or none, chosen by
// `--compress <algorithm>[:<level>]` or `[pack] compress`: gzip (the default of
// `tar`, as every earlier release wrote it), zstd and xz. A zip's members are
// deflated or stored; a single file's payload is zstd. The codecs are the
// reference libraries (zlib, zstd, liblzma), dependencies of mcpp, so a
// package is written the same way on every host and nothing is looked for on
// PATH.
//
// Deterministic by construction: a gzip member carries no name, no time and the
// system byte 255 (unknown) whatever host wrote it, a zstd frame states its
// content size and its checksum, an xz stream checks with CRC64. Two packs of
// one tree produce the same bytes, on every host.

export module mcpp.pack.compress;

import std;

export namespace mcpp::pack::compress {

enum class Algorithm { None, Gzip, Zstd, Xz };

struct Choice {
    Algorithm algorithm = Algorithm::Gzip;
    // -1: the codec's own default (gzip 6, zstd 19, xz 6). Any other value is
    // the level stated, honoured as it is: `xz:0` is xz's fastest preset.
    int       level     = -1;
    bool      stated    = false;  // written by the user (flag or manifest)
};

// `none`, `gzip`, `zstd`, `xz`, each optionally `:<level>` (gzip 1-9, zstd
// 1-22, xz 0-9).
std::expected<Choice, std::string> parse(std::string_view text);

std::string_view name(Algorithm a);

// The extension of a tar archive under `a`: `.tar.gz`, `.tar.zst`, `.tar.xz`,
// `.tar`.
std::string_view tar_extension(Algorithm a);

// The compression a tar archive's file name states, the inverse of
// `tar_extension` (`.tgz` is `.tar.gz`); none for a name that is no tar
// archive's. Writers and readers of an archive by name take it from here.
std::optional<Algorithm> tar_algorithm(std::string_view filename);

// The whole of `in`, compressed to `out` under `c` (a gzip member, a zstd
// frame, an xz stream; a copy for None).
std::expected<void, std::string> file(const std::filesystem::path& in,
                                      const std::filesystem::path& out, Choice c);

// `in`, compressed under `c`.
std::expected<std::string, std::string> bytes(std::string_view in, Choice c);

// `in` as raw DEFLATE (a zip member's method 8), at `level` (-1: zlib's
// default).
std::expected<std::string, std::string> deflate_raw(std::string_view in, int level);

// What `bytes` compressed under `a`: a gzip member, a zstd frame, an xz
// stream, or the bytes themselves. `--merge` reads the archives it merges so.
std::expected<std::string, std::string> decompress(std::string_view in, Algorithm a);

// A raw DEFLATE stream's content, `size` bytes long (a zip member's method 8).
// A stream that holds more than `size` bytes is refused once it passes them,
// not inflated to its end: the size is the archive's word for the member, and
// a reader trusts no more of it than that.
std::expected<std::string, std::string> inflate_raw(std::string_view in, std::size_t size);

} // namespace mcpp::pack::compress

module :private;

import mcpplibs.mwrap.xz;
import mcpplibs.mwrap.zlib;
import mcpplibs.mwrap.zstd;

// The codecs themselves, in compress_codecs.cpp: the only unit that sees the
// libraries' headers.
namespace mcpp::pack::compress::codec {
std::expected<std::string, std::string> gzip(std::string_view in, int level);
std::expected<std::string, std::string> zstd(std::string_view in, int level);
std::expected<std::string, std::string> xz(std::string_view in, int level);
std::expected<std::string, std::string> deflate(std::string_view in, int level);
std::expected<std::string, std::string> unzstd(std::string_view frame);
std::expected<std::string, std::string> gunzip(std::string_view in);
std::expected<std::string, std::string> unxz(std::string_view in);
std::expected<std::string, std::string> inflate(std::string_view in, std::size_t size);
}  // namespace mcpp::pack::compress::codec

namespace mcpp::pack::compress {

std::string_view name(Algorithm a) {
    switch (a) {
        case Algorithm::None: return "none";
        case Algorithm::Gzip: return "gzip";
        case Algorithm::Zstd: return "zstd";
        case Algorithm::Xz:   return "xz";
    }
    return "gzip";
}

std::string_view tar_extension(Algorithm a) {
    switch (a) {
        case Algorithm::None: return ".tar";
        case Algorithm::Gzip: return ".tar.gz";
        case Algorithm::Zstd: return ".tar.zst";
        case Algorithm::Xz:   return ".tar.xz";
    }
    return ".tar.gz";
}

std::optional<Algorithm> tar_algorithm(std::string_view filename) {
    if (filename.ends_with(".tgz")) return Algorithm::Gzip;
    for (auto a : {Algorithm::Gzip, Algorithm::Zstd, Algorithm::Xz, Algorithm::None})
        if (filename.ends_with(tar_extension(a))) return a;
    return std::nullopt;
}

std::expected<Choice, std::string> parse(std::string_view text) {
    Choice c;
    c.stated = true;
    std::string_view alg = text;
    std::string_view lvl;
    if (auto colon = text.find(':'); colon != std::string_view::npos) {
        alg = text.substr(0, colon);
        lvl = text.substr(colon + 1);
    }
    struct Row { std::string_view word; Algorithm a; int lo, hi; };
    constexpr Row rows[] = {
        {"none", Algorithm::None, 0, 0},
        {"gzip", Algorithm::Gzip, 1, 9},
        {"zstd", Algorithm::Zstd, 1, 22},
        {"xz",   Algorithm::Xz,   0, 9},
    };
    const Row* row = nullptr;
    for (auto const& r : rows) if (r.word == alg) row = &r;
    if (!row)
        return std::unexpected(std::format(
            "compression '{}' is not one of none | gzip | zstd | xz (each with an optional "
            ":<level>)", alg));
    c.algorithm = row->a;
    if (!lvl.empty()) {
        if (row->a == Algorithm::None)
            return std::unexpected(std::string("compression 'none' takes no level"));
        int v = 0;
        auto [p, ec] = std::from_chars(lvl.data(), lvl.data() + lvl.size(), v);
        if (ec != std::errc{} || p != lvl.data() + lvl.size() || v < row->lo || v > row->hi)
            return std::unexpected(std::format(
                "the level of {} is {} to {}; '{}' is not", row->word, row->lo, row->hi, lvl));
        c.level = v;
    }
    return c;
}

std::expected<std::string, std::string> bytes(std::string_view in, Choice c) {
    switch (c.algorithm) {
        case Algorithm::None: return std::string(in);
        case Algorithm::Gzip: return codec::gzip(in, c.level);
        case Algorithm::Zstd: return codec::zstd(in, c.level);
        case Algorithm::Xz:   return codec::xz(in, c.level);
    }
    return std::string(in);
}

std::expected<void, std::string> file(const std::filesystem::path& in,
                                      const std::filesystem::path& out, Choice c) {
    std::string data;
    {
        std::ifstream is(in, std::ios::binary);
        if (!is) return std::unexpected(std::format("cannot read '{}'", in.string()));
        data.assign(std::istreambuf_iterator<char>(is), {});
    }
    auto packed = bytes(data, c);
    if (!packed) return std::unexpected(std::format("{}: {}", in.string(), packed.error()));
    std::error_code ec;
    if (out.has_parent_path()) std::filesystem::create_directories(out.parent_path(), ec);
    std::ofstream os(out, std::ios::binary | std::ios::trunc);
    if (!os) return std::unexpected(std::format("cannot write '{}'", out.string()));
    os.write(packed->data(), static_cast<std::streamsize>(packed->size()));
    if (!os) return std::unexpected(std::format("failed writing '{}'", out.string()));
    return {};
}

std::expected<std::string, std::string> deflate_raw(std::string_view in, int level) {
    return codec::deflate(in, level);
}

std::expected<std::string, std::string> decompress(std::string_view in, Algorithm a) {
    switch (a) {
        case Algorithm::None: return std::string(in);
        case Algorithm::Gzip: return codec::gunzip(in);
        case Algorithm::Zstd: return codec::unzstd(in);
        case Algorithm::Xz:   return codec::unxz(in);
    }
    return std::string(in);
}

std::expected<std::string, std::string> inflate_raw(std::string_view in, std::size_t size) {
    return codec::inflate(in, size);
}

}  // namespace mcpp::pack::compress

// The codecs of mcpp.pack.compress: zlib (gzip, raw deflate), zstd and liblzma
// (xz), each through its one-shot interface, from the mwrap modules of the
// three libraries; no header of theirs is included.

namespace zm = mcpplibs::mwrap::zlib::macros;
namespace zsm = mcpplibs::mwrap::zstd::macros;
namespace xm = mcpplibs::mwrap::xz::macros;

namespace mcpp::pack::compress::codec {

namespace {

// zlib's counters are `uInt` (32 bits) and `uLong` (32 bits on Windows): the
// input is handed over and the output taken in pieces of at most `kZlibPiece`,
// positions are kept here, so a tree over 4 GiB is one gzip member as any other.
constexpr std::size_t kZlibPiece = std::size_t{1} << 30;

// zlib's deflate with `windowBits`: 15 + 16 is a gzip member, -15 is raw
// DEFLATE. A gzip member's header is stated rather than left to zlib, whose own
// header names the system zlib was built for (3 on Unix, 10 or 11 on Windows):
// no name, no time, the system 255 (unknown), so the same tree is the same
// bytes on every host.
std::expected<std::string, std::string> zlib_deflate(std::string_view in, int level,
                                                     int windowBits) {
    z_stream s{};
    const int lvl = level < 0 ? zm::Z_DEFAULT_COMPRESSION : level;
    // deflateInit2 is a macro over deflateInit2_: the version and the stream's
    // size let the library check it was compiled against the same zlib.
    if (deflateInit2_(&s, lvl, zm::Z_DEFLATED, windowBits, 8, zm::Z_DEFAULT_STRATEGY,
                      zm::ZLIB_VERSION, static_cast<int>(sizeof(z_stream))) != zm::Z_OK)
        return std::unexpected(std::string("zlib: deflateInit2 failed"));
    gz_header header{};
    header.os = 255;
    if (windowBits > 15 && deflateSetHeader(&s, &header) != zm::Z_OK) {
        deflateEnd(&s);
        return std::unexpected(std::string("zlib: deflateSetHeader failed"));
    }
    std::string out;
    out.resize(std::min(in.size(), kZlibPiece) + in.size() / 1000 + 1024);
    std::size_t fed = 0, written = 0;
    int rc = zm::Z_OK;
    while (rc != zm::Z_STREAM_END) {
        if (s.avail_in == 0 && fed < in.size()) {
            const auto piece = std::min(in.size() - fed, kZlibPiece);
            s.next_in  = reinterpret_cast<Bytef*>(const_cast<char*>(in.data() + fed));
            s.avail_in = static_cast<uInt>(piece);
            fed += piece;
        }
        if (written == out.size()) out.resize(out.size() + std::max(out.size() / 2, std::size_t{1024}));
        const auto room = std::min(out.size() - written, kZlibPiece);
        s.next_out  = reinterpret_cast<Bytef*>(out.data() + written);
        s.avail_out = static_cast<uInt>(room);
        rc = ::deflate(&s, fed == in.size() ? zm::Z_FINISH : zm::Z_NO_FLUSH);
        written += room - s.avail_out;
        if (rc != zm::Z_OK && rc != zm::Z_STREAM_END && rc != zm::Z_BUF_ERROR) {
            deflateEnd(&s);
            return std::unexpected(std::format("zlib: deflate returned {}", rc));
        }
    }
    deflateEnd(&s);
    out.resize(written);
    return out;
}

}  // namespace

std::expected<std::string, std::string> gzip(std::string_view in, int level) {
    return zlib_deflate(in, level, 15 + 16);
}

std::expected<std::string, std::string> deflate(std::string_view in, int level) {
    return zlib_deflate(in, level, -15);
}

std::expected<std::string, std::string> zstd(std::string_view in, int level) {
    ZSTD_CCtx* cx = ZSTD_createCCtx();
    if (!cx) return std::unexpected(std::string("zstd: cannot create a context"));
    ZSTD_CCtx_setParameter(cx, ZSTD_c_compressionLevel, level < 0 ? 19 : level);
    ZSTD_CCtx_setParameter(cx, ZSTD_c_checksumFlag, 1);
    ZSTD_CCtx_setParameter(cx, ZSTD_c_contentSizeFlag, 1);
    std::string out;
    out.resize(ZSTD_compressBound(in.size()));
    const std::size_t n = ZSTD_compress2(cx, out.data(), out.size(), in.data(), in.size());
    ZSTD_freeCCtx(cx);
    if (ZSTD_isError(n)) return std::unexpected(std::format("zstd: {}", ZSTD_getErrorName(n)));
    out.resize(n);
    return out;
}

std::expected<std::string, std::string> unzstd(std::string_view frame) {
    const auto size = ZSTD_getFrameContentSize(frame.data(), frame.size());
    if (size == zsm::ZSTD_CONTENTSIZE_ERROR || size == zsm::ZSTD_CONTENTSIZE_UNKNOWN)
        return std::unexpected(std::string("zstd: the frame does not state its content size"));
    std::string out;
    out.resize(static_cast<std::size_t>(size));
    const std::size_t n = ZSTD_decompress(out.data(), out.size(), frame.data(), frame.size());
    if (ZSTD_isError(n)) return std::unexpected(std::format("zstd: {}", ZSTD_getErrorName(n)));
    out.resize(n);
    return out;
}

std::expected<std::string, std::string> xz(std::string_view in, int level) {
    std::string out;
    out.resize(lzma_stream_buffer_bound(in.size()));
    std::size_t pos = 0;
    const lzma_ret rc = lzma_easy_buffer_encode(
        static_cast<std::uint32_t>(level < 0 ? 6 : level), LZMA_CHECK_CRC64, nullptr,
        reinterpret_cast<const std::uint8_t*>(in.data()), in.size(),
        reinterpret_cast<std::uint8_t*>(out.data()), &pos, out.size());
    if (rc != LZMA_OK) return std::unexpected(std::format("xz: lzma_easy_buffer_encode returned {}",
                                                          static_cast<int>(rc)));
    out.resize(pos);
    return out;
}

namespace {

// zlib's inflate until the stream ends: a gzip member (windowBits 15 + 32
// detects the header), its output growing, or raw DEFLATE (-15) of a stated
// `size`, its output never more than that. Input and output pass in pieces
// (`kZlibPiece`), as for deflate.
std::expected<std::string, std::string> zlib_inflate(std::string_view in, int windowBits,
                                                     std::optional<std::size_t> size) {
    // DEFLATE expands at most 1032 times (a run of one byte): a stated size
    // beyond that is a lie, refused before anything is allocated, and a stream
    // that grows past it is refused as it grows.
    const std::size_t most = in.size() * 1032 + 64;
    if (size && *size > most)
        return std::unexpected(std::format("zlib: {} bytes cannot hold the {} it states", in.size(), *size));
    z_stream s{};
    if (inflateInit2_(&s, windowBits, zm::ZLIB_VERSION, static_cast<int>(sizeof(z_stream)))
        != zm::Z_OK)   // inflateInit2, as for deflateInit2 above
        return std::unexpected(std::string("zlib: inflateInit2 failed"));
    std::string out;
    // One byte past a stated size: a stream that fills it holds more than it
    // said.
    out.resize(size ? *size + 1 : in.size() * 4 + 1024);
    std::size_t fed = 0, written = 0;
    int rc = zm::Z_OK;
    while (rc == zm::Z_OK || rc == zm::Z_BUF_ERROR) {
        if (s.avail_in == 0 && fed < in.size()) {
            const auto piece = std::min(in.size() - fed, kZlibPiece);
            s.next_in  = reinterpret_cast<Bytef*>(const_cast<char*>(in.data() + fed));
            s.avail_in = static_cast<uInt>(piece);
            fed += piece;
        } else if (rc == zm::Z_BUF_ERROR && s.avail_in == 0 && written < out.size()) {
            break;   // the input ended before the stream did
        }
        if (written >= out.size()) {
            if (size) {
                inflateEnd(&s);
                return std::unexpected(std::format("zlib: the stream holds more than its {} bytes",
                                                   *size));
            }
            if (out.size() > most) {
                inflateEnd(&s);
                return std::unexpected(std::string("zlib: the stream expands beyond what DEFLATE can"));
            }
            out.resize(std::min(out.size() * 2, most + 1));
        }
        const auto room = std::min(out.size() - written, kZlibPiece);
        s.next_out  = reinterpret_cast<Bytef*>(out.data() + written);
        s.avail_out = static_cast<uInt>(room);
        rc = ::inflate(&s, zm::Z_NO_FLUSH);
        written += room - s.avail_out;
    }
    inflateEnd(&s);
    if (rc != zm::Z_STREAM_END) return std::unexpected(std::format("zlib: inflate returned {}", rc));
    out.resize(written);
    return out;
}

}  // namespace

std::expected<std::string, std::string> gunzip(std::string_view in) {
    return zlib_inflate(in, 15 + 32, std::nullopt);
}

std::expected<std::string, std::string> inflate(std::string_view in, std::size_t size) {
    return zlib_inflate(in, -15, size);
}

std::expected<std::string, std::string> unxz(std::string_view in) {
    lzma_stream s{};   // LZMA_STREAM_INIT: every member zero
    if (lzma_stream_decoder(&s, std::numeric_limits<std::uint64_t>::max(), 0) != LZMA_OK)
        return std::unexpected(std::string("xz: cannot start a decoder"));
    std::string out;
    out.resize(in.size() * 4 + 1024);
    s.next_in  = reinterpret_cast<const std::uint8_t*>(in.data());
    s.avail_in = in.size();
    lzma_ret rc = LZMA_OK;
    while (rc == LZMA_OK) {
        if (s.total_out >= out.size()) out.resize(out.size() * 2);
        s.next_out  = reinterpret_cast<std::uint8_t*>(out.data() + s.total_out);
        s.avail_out = out.size() - s.total_out;
        rc = lzma_code(&s, LZMA_FINISH);
    }
    const auto written = s.total_out;
    lzma_end(&s);
    if (rc != LZMA_STREAM_END)
        return std::unexpected(std::format("xz: lzma_code returned {}", static_cast<int>(rc)));
    out.resize(written);
    return out;
}

}  // namespace mcpp::pack::compress::codec
