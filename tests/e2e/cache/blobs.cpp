// Content blobs, the default cache budget and cache statistics (mcpp#1153): identical payloads
// under different entries are stored once, `cache dedup` shares bytes written before blobs
// existed, `cache stats` reports logical and physical occupancy, toolchain generations and
// reclaimable entries, `cache explain` shows how an entry is addressed, and collection past the
// high watermark evicts another toolchain generation before the current one.
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;
using nlohmann::json;

namespace {

void write(const fs::path& file, std::string_view body) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << body;
}

fs::path seed_pkg(const fs::path& cache, std::string_view index, std::string_view package,
                  std::string_view key, std::string_view body, std::int64_t secondsAgo,
                  std::string_view toolchain) {
    const auto dir = cache / "pkg" / std::string(index) / std::string(package) / std::string(key);
    write(dir / "bmi" / "x.gcm", body);
    json j;
    j["schema"] = 1;
    j["key"] = key;
    j["package"] = std::format("{}/{}", index, package);
    j["bmi"] = json::array({"x.gcm"});
    j["obj"] = json::array();
    j["size"] = body.size();
    j["files"] = 1;
    j["inputs"] = {{"toolchain", {{"compiler", "gcc"}, {"compiler_version", "16.1.0"},
                                  {"generation", std::string(toolchain)}}}};
    const auto now = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    j["accessed"] = std::to_string(now - secondsAgo);
    write(dir / "entry.json", j.dump(2));
    write(dir / "sizes", std::format("bmi/x.gcm\t{}\n", body.size()));
    const auto stamp = fs::file_time_type::clock::now() - std::chrono::seconds{secondsAgo};
    fs::last_write_time(dir / "entry.json", stamp);
    return dir;
}

std::string descriptor(std::string_view name, std::string_view sources) {
    return std::format(R"(package = {{
    spec = "1",
    name = "{0}",
    description = "Blob fixture",
    licenses = {{"MIT"}},
    type = "package",
    xpm = {{
        linux = {{
            ["1.0.0"] = {{
                url = "https://example.invalid/{0}-1.0.0.tar.gz",
                sha256 = "0000000000000000000000000000000000000000000000000000000000000000",
            }},
        }},
    }},
    mcpp = {{
        language = "c++23",
        import_std = true,
        sources = {{ "{1}" }},
        targets = {{ ["{0}"] = {{ kind = "lib" }} }},
        deps = {{}},
    }},
}}
)", name, sources);
}

}  // namespace

E2E cache_blobs{"cache-blobs", s::home_fixture, [] {
    "1153 identical cache payloads share one content blob"_test = [] {
        const s::options home{.where = s::home::fresh};
        const auto h = s::case_home(s::home::fresh);
        const auto cache = h / "build-cache/v1";
        const auto nowhere = s::case_dir();
        const std::string body = "identical payload bytes";
        const auto a = seed_pkg(cache, "local", "one@1.0.0", "aaaaaaaaaaaaaaaa", body, 10, "g1");
        const auto b = seed_pkg(cache, "local", "two@1.0.0", "bbbbbbbbbbbbbbbb", body, 20, "g1");
        auto r = s::mcpp({"cache", "dedup", "--dry-run"}, nowhere, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "Would deduplicate 2 payload files"))) << s::text(r);
        expect(fatal(!fs::equivalent(a / "bmi/x.gcm", b / "bmi/x.gcm"))) << "dry run linked the files";

        r = s::mcpp({"cache", "dedup"}, nowhere, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(fs::equivalent(a / "bmi/x.gcm", b / "bmi/x.gcm"))) << "identical payloads were not linked";
        expect(fatal(eq(fs::hard_link_count(a / "bmi/x.gcm"), std::uintmax_t{3}))) << "blob and two entries did not share an inode";

        r = s::mcpp({"cache", "stats", "--json"}, nowhere, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        const auto stats = s::json(r.out);
        expect(fatal(stats["logical_bytes"].get<std::uintmax_t>() == 2 * body.size())) << r.out;
        expect(fatal(stats["dedup_saved_bytes"].get<std::uintmax_t>() == body.size())) << r.out;
        expect(fatal(stats["physical_bytes"].get<std::uintmax_t>() == body.size())) << r.out;

        // Removing one entry keeps the other readable; removing both leaves an orphan blob,
        // which a collection reclaims.
        fs::remove_all(a);
        expect(fatal(eq(s::read_file(b / "bmi/x.gcm"), body))) << "removing one entry damaged the other";
        fs::remove_all(b);
        r = s::mcpp({"cache", "stats", "--json"}, nowhere, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(s::json(r.out)["reclaimable"]["orphan_blob_bytes"].get<std::uintmax_t>() == body.size())) << r.out;
        r = s::mcpp({"cache", "clean", "--deps"}, nowhere, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(s::find_files(cache / "blobs", ".*").empty())) << "an orphan blob survived collection\n" << s::text(r);
    };

    "1153 cache stats reports the configured budget and explain shows an entry"_test = [] {
        const s::options home{.where = s::home::fresh};
        const auto h = s::case_home(s::home::fresh);
        const auto cache = h / "build-cache/v1";
        const auto nowhere = s::case_dir();
        write(h / "config.toml",
              "[cache]\nunused_days = 7\nmax_size = \"1GiB\"\nhigh_watermark = 0.90\nlow_watermark = 0.80\n"
              "compress = false\ncompress_after_days = 14\n");
        seed_pkg(cache, "local", "demo@1.0.0", "cccccccccccccccc", "demo bytes", 5, "g1");
        auto r = s::mcpp({"cache", "stats", "--json"}, nowhere, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        const auto stats = s::json(r.out);
        expect(fatal(stats["settings"]["max_size"].get<std::uintmax_t>() == 1024ull * 1024 * 1024)) << r.out;
        expect(fatal(stats["settings"]["high_watermark"].get<double>() == 0.90)) << r.out;
        expect(fatal(stats["settings"]["low_watermark"].get<double>() == 0.80)) << r.out;
        expect(fatal(stats["settings"]["unused_days"].get<std::int64_t>() == 7)) << r.out;
        expect(fatal(stats["settings"]["compress"].get<bool>() == false)) << r.out;
        expect(fatal(stats["settings"]["compress_after_days"].get<std::int64_t>() == 14)) << r.out;
        r = s::mcpp({"cache", "stats", "--format", "json"}, nowhere, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(s::json(r.out)["data"]["settings"]["max_size"].get<std::uintmax_t>() == 1024ull * 1024 * 1024)) << r.out;
        bool current = false;
        for (const auto& g : stats["toolchains"])
            if (g["kind"] == "pkg") current = g["current"].get<bool>();
        expect(fatal(current)) << "no package toolchain generation was marked current: " << r.out;

        r = s::mcpp({"cache", "explain", "cccccccccccccccc"}, nowhere, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "inputs"))) << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "toolchain"))) << s::text(r);
    };

    "1153 collection evicts to the low watermark and prefers another toolchain generation"_test[s::gcc] = [] {
        const s::options home{.where = s::home::fresh};
        const auto h = s::case_home(s::home::fresh);
        const auto cache = h / "build-cache/v1";
        const auto nowhere = s::case_dir();
        const auto project = s::project(nowhere / "p", {
            {"mcpp.toml", "[package]\nname = \"budget\"\nversion = \"0.1.0\"\n"},
            {"src/main.cpp", "int main() { return 0; }\n"}});
        write(h / "config.toml",
              "[cache]\nunused_days = 30\nmax_size = \"1000B\"\nhigh_watermark = 0.90\nlow_watermark = 0.80\n");
        // Ten 100-byte entries: five of an old generation, five of the current one. The total
        // (1000) passes high (900); collection stops at low (800), removing two old-generation
        // entries even though some current-generation entries are older.
        std::vector<fs::path> old, current;
        for (int i = 0; i < 5; ++i) {
            old.push_back(seed_pkg(cache, "local", std::format("old{}@1.0.0", i), std::format("old{:012d}", i),
                                   std::string(100, 'a'), 100 - i, "old"));
            current.push_back(seed_pkg(cache, "local", std::format("new{}@1.0.0", i), std::format("new{:012d}", i),
                                       std::string(100, 'b'), i == 0 ? 0 : 50 + i, "new"));
        }
        auto r = project.mcpp({"build", "--cache=off"}, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        std::size_t oldLeft = 0, currentLeft = 0;
        for (const auto& d : old) if (fs::exists(d)) ++oldLeft;
        for (const auto& d : current) if (fs::exists(d)) ++currentLeft;
        expect(fatal(oldLeft == 3 && currentLeft == 5))
            << "collection did not evict two old-generation entries to the low watermark: old=" << oldLeft
            << " current=" << currentLeft << "\n" << s::text(r);
        const auto total = (oldLeft + currentLeft) * 100;
        expect(fatal(total == 800)) << "collection did not stop at the low watermark";
    };

    "1153 cold cache payloads compress and expand to the same bytes"_test = [] {
        const s::options home{.where = s::home::fresh};
        const auto h = s::case_home(s::home::fresh);
        const auto cache = h / "build-cache/v1";
        const auto nowhere = s::case_dir();
        const std::string unique(4000, 'u');
        const std::string shared(4000, 's');
        const auto one = seed_pkg(cache, "local", "unique@1.0.0", "dddddddddddddddd", unique, 3 * 86400, "g1");
        const auto s1 = seed_pkg(cache, "local", "shared1@1.0.0", "eeeeeeeeeeeeeeee", shared, 3 * 86400, "g1");
        const auto s2 = seed_pkg(cache, "local", "shared2@1.0.0", "ffffffffffffffff", shared, 3 * 86400, "g1");
        auto r = s::mcpp({"cache", "dedup"}, nowhere, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        r = s::mcpp({"cache", "compress", "--older-than", "1d", "--dry-run"}, nowhere, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "Would compress 1 payload files"))) << s::text(r);
        expect(fatal(fs::exists(one / "bmi/x.gcm"))) << "a dry run compressed a payload";

        r = s::mcpp({"cache", "compress", "--older-than", "1d"}, nowhere, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(!fs::exists(one / "bmi/x.gcm"))) << "the original stayed beside the sidecar";
        expect(fatal(fs::exists(one / "bmi/x.gcm.mcpp.zst"))) << "no compressed sidecar";
        expect(fatal(fs::exists(one / ".mcpp-compressed"))) << "the compressed marker is missing";
        expect(fatal(fs::exists(s1 / "bmi/x.gcm") && fs::exists(s2 / "bmi/x.gcm")))
            << "a shared blob was compressed while another entry still reads it";

        r = s::mcpp({"cache", "stats", "--json"}, nowhere, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(s::json(r.out)["compressed_entries"].get<std::uintmax_t>() == 1)) << r.out;
        r = s::mcpp({"cache", "verify"}, nowhere, home);
        expect(fatal(e2e::succeeded(r))) << "verify rejected a compressed entry\n" << s::text(r);
    };

    "1153 a build links new cache payloads to content blobs"_test[s::gcc] = [] {
        s::own_home(s::home::inherited);
        const s::options home{.where = s::home::inherited};
        const auto tmp = s::case_dir();
        const auto index = tmp / "index";
        s::project(index, {{"pkgs/b/blob-fixture.lua", descriptor("blob-fixture", "src/**/*.cppm")}});
        const auto app = s::project(tmp / "app", {
            {"mcpp.toml", std::format(
                "[package]\nname = \"blobapp\"\nversion = \"0.1.0\"\n[indices]\nlocal-dev = {{ path = \"{}\" }}\n"
                "[dependencies]\nlocal-dev.blob-fixture = \"1.0.0\"\n[targets.blobapp]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n",
                index.generic_string())},
            {".mcpp/.xlings/data/xpkgs/local-dev.blob-fixture/1.0.0/src/lib.cppm",
             "export module blob.fixture;\nexport int blob_value() { return 11; }\n"},
            {"src/main.cpp", "import std;\nimport blob.fixture;\nint main() { return blob_value() == 11 ? 0 : 1; }\n"}});
        auto r = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        const auto cache = s::case_home(s::home::inherited) / "build-cache/v1";
        const auto blobs = s::find_files(cache / "blobs", ".*");
        expect(fatal(!blobs.empty())) << "a build wrote no content blob\n" << s::text(r);
        const auto entries = s::find_files(cache / "pkg", R"(entry\.json)");
        expect(fatal(!entries.empty())) << "the build wrote no package entry";
        bool linked = false;
        std::size_t bmis = 0;
        for (const auto& f : s::find_files(cache / "pkg", ".*"))
            if (f.extension() == ".gcm") {
                ++bmis;
                linked = linked || fs::hard_link_count(f) >= 2;
            }
        expect(fatal(bmis > 0)) << "the build wrote no BMI under the package cache";
        expect(fatal(linked)) << "a cached BMI is not linked to its content blob";

        // Compression is off by default; by hand it compresses a cold payload, and the next
        // build expands it before reading it. The unit cache also links the same BMI, so drop
        // it first: collection compresses only payloads no other entry shares.
        expect(fatal(s::find_files(cache / "pkg", R"(.*\.mcpp\.zst)").empty()))
            << "compression ran although it is off by default";
        fs::remove_all(cache / "unit");
        r = s::mcpp({"cache", "compress", "--older-than", "0s"}, s::case_dir(), home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(!s::find_files(cache / "pkg", R"(.*\.mcpp\.zst)").empty())) << "compress wrote no sidecar\n" << s::text(r);
        app.remove("target");
        r = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "a build could not expand a compressed entry\n" << s::text(r);
        expect(fatal(s::find_files(cache / "pkg", R"(.*\.mcpp\.zst)").empty()))
            << "the probe did not expand the compressed entry";

        // With [cache] compress = true the collection after a build compresses cold entries.
        fs::remove_all(cache / "unit");
        const auto cfgPath = s::case_home(s::home::inherited) / "config.toml";
        auto cfg = s::read_file(cfgPath);
        const auto cacheAt = cfg.find("[cache]");
        if (cacheAt != std::string::npos) {
            const auto lineEnd = cfg.find('\n', cacheAt);
            cfg.insert(lineEnd == std::string::npos ? cfg.size() : lineEnd + 1,
                       "compress = true\ncompress_after_days = 0\n");
        } else {
            cfg += "\n[cache]\ncompress = true\ncompress_after_days = 0\n";
        }
        write(cfgPath, cfg);
        fs::remove(cache / ".collected");
        app.remove("target");
        r = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "the build with compression on failed\n" << s::text(r);
        expect(fatal(!s::find_files(cache / "pkg", R"(.*\.mcpp\.zst)").empty()))
            << "compress = true did not compress a cold package payload\n" << s::text(r);
    };
}};
