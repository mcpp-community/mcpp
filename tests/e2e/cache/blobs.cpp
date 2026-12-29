// One copy of equal bytes in the build cache, what the cache occupies, and its limit (mcpp#1153,
// SPEC-004 §9 item 28): A entries whose files hold the same bytes share one copy, those a build writes and
// those written before; B a file that differs is never replaced; C `cache stats` states what the
// entries hold and what they occupy, and `cache info` what one shares; D over `[cache] max_size`
// the entry used least recently goes, one of the last three hours and a std module stay, and the build
// that collects says so; E a size that is none is reported and the default holds.
import std;
import mcpplibs.mtest;
import nlohmann.json;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;
using nlohmann::json;

namespace {

// A package entry with one object of `size` bytes of `content`, last used `days` ago.
fs::path seed(const fs::path& cache, std::string_view name, char content, std::size_t size, int hours) {
    const auto entry = cache / "pkg/seeded" / std::format("{}@1.0.0", name) / "0123456789abcdef";
    fs::create_directories(entry / "obj");
    std::ofstream(entry / "obj/x.o", std::ios::binary) << std::string(size, content);
    std::ofstream(entry / "entry.json", std::ios::binary)
        << std::format(R"({{"schema":1,"package":"seeded/{}@1.0.0","obj":["x.o"],"inputs":{{"features":["{}"]}}}})", name, name);
    fs::last_write_time(entry / "entry.json", fs::file_time_type::clock::now() - std::chrono::hours{hours});
    return entry;
}

json stats(const fs::path& cwd, const s::options& home) {
    const auto r = s::mcpp({"cache", "stats", "--format", "json"}, cwd, home);
    expect(fatal(e2e::succeeded(r))) << s::text(r);
    return json::parse(r.out)["data"];
}

constexpr std::size_t kSize = 600 * 1024;

E2E blobs{"cache-blobs", s::home_fixture, [] {
    "1153 entries of the same bytes occupy them once"_test = [] {
        const s::options home{.where = s::home::fresh};
        const auto cache = s::case_home(s::home::fresh) / "build-cache/v1";
        const auto nowhere = s::case_dir();
        const auto one = seed(cache, "one", 'a', kSize, 0), two = seed(cache, "two", 'a', kSize, 0);
        const auto other = seed(cache, "other", 'b', kSize, 0);
        auto d = stats(nowhere, home);
        expect(eq(d["entries"].get<std::size_t>(), std::size_t{3})) << d.dump(2);
        const auto before = d["occupied"].get<std::uintmax_t>();
        // A: with no limit on the command line `cache gc` does what a build does by itself.
        auto r = s::mcpp({"cache", "gc"}, nowhere, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fs::equivalent(one / "obj/x.o", two / "obj/x.o")) << "A: the same bytes are kept twice";
        // B
        expect(!fs::equivalent(one / "obj/x.o", other / "obj/x.o")) << "B: two contents became one file";
        expect(s::read_file(other / "obj/x.o") == std::string(kSize, 'b')) << "B";
        // C
        d = stats(nowhere, home);
        expect(eq(d["occupied"].get<std::uintmax_t>(), before - kSize)) << "C: " << d.dump(2);
        expect(d["bytes"].get<std::uintmax_t>() >= 3 * kSize) << "C: " << d.dump(2);
        expect(eq(d["limits"]["max_size"].get<std::uintmax_t>(), std::uintmax_t{50} << 30));
        const auto text = s::text(s::mcpp({"cache", "stats"}, nowhere, home));
        expect(e2e::contains(text, "shared by content") && e2e::contains(text, "50.0 GiB")) << text;
        r = s::mcpp({"cache", "info", "one@1.0.0"}, nowhere, home);
        expect(e2e::succeeded(r) && e2e::contains(s::text(r), "600.0 KiB shared with other entries of the same bytes")) << s::text(r);
        // One of the two goes: the other keeps its bytes, and what nothing names is removed.
        r = s::mcpp({"cache", "gc", "--older-than", "0s", "--dry-run"}, nowhere, home);
        fs::last_write_time(one / "entry.json", fs::file_time_type::clock::now() - std::chrono::hours{72});
        r = s::mcpp({"cache", "gc", "--older-than", "2d"}, nowhere, home);
        expect(!fs::exists(one) && s::read_file(two / "obj/x.o") == std::string(kSize, 'a')) << s::text(r);
        fs::last_write_time(two / "entry.json", fs::file_time_type::clock::now() - std::chrono::hours{72});
        r = s::mcpp({"cache", "gc", "--older-than", "2d"}, nowhere, home);
        expect(eq(s::find_files(cache / "blob", ".*").size(), std::size_t{1})) << "a content no entry names stayed\n" << s::text(r);
    };

    "1153 the entries a build writes share their bytes"_test = [] {
        // Two packages whose keys differ and whose unit is one: the object is kept once. A cache of
        // the case beside the machine's payloads: the unit cache holds what a compiler of a store made.
        const s::options home{.where = s::home::registry};
        const auto cache = s::case_home(s::home::registry) / "build-cache/v1";
        const auto work = s::case_dir();
        const auto package = [&](std::string_view define) {
            s::project p(work / "app", {
                {"mcpp.toml", std::format("[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n[build]\ndefines = [\"{}\"]\n", define)},
                {"src/main.cpp", "extern const char table[];\nconst char table[65536] = {1};\nint main() { return table[0] - 1; }\n"}});
            // Without debug information, which holds the compile's command on the MSVC ABI.
            const auto r = p.mcpp({"build", "--release"}, home);
            expect(fatal(e2e::succeeded(r))) << s::text(r);
        };
        package("ONE");
        package("TWO");
        std::vector<fs::path> objects;
        for (const auto& o : s::find_files(cache / "unit", "object"))
            if (fs::file_size(o) > 65536) objects.push_back(o);
        expect(fatal(objects.size() == 2u)) << objects.size() << " entries hold the unit";
        expect(fs::equivalent(objects[0], objects[1])) << "A: one object is kept twice";
    };

    "1153 over max_size the entry used least recently goes"_test = [] {
        const s::options home{.where = s::home::linked};
        const auto root = s::case_home(s::home::linked);
        const auto cache = root / "build-cache/v1";
        const auto nowhere = s::case_dir();
        // What the case's home holds before: the limit is stated above it.
        auto r = s::mcpp({"self", "config", "--cache-max-size", "0"}, nowhere, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        s::project p{{"mcpp.toml", "[package]\nname = \"hello\"\nversion = \"0.1.0\"\n"}, {"src/main.cpp", "int main() { return 0; }\n"}};
        r = p.mcpp({"build"}, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        const auto oldest = seed(cache, "oldest", 'a', kSize, 9 * 24), older = seed(cache, "older", 'b', kSize, 5 * 24);
        const auto newest = seed(cache, "newest", 'c', kSize, 0);
        const auto held = stats(nowhere, home)["occupied"].get<std::uintmax_t>();
        r = s::mcpp({"self", "config", "--cache-max-size", std::to_string(held - kSize / 2)}, nowhere, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        // D: a build that did something collects, at most every three hours.
        std::error_code ec;
        fs::remove(cache / ".collected", ec);
        p.write("src/main.cpp", "int main() { return 1 - 1; }\n");
        r = p.mcpp({"build"}, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(!fs::exists(oldest)) << "D: over the limit, and the oldest entry stayed\n" << s::text(r);
        expect(fs::exists(older) && fs::exists(newest)) << "D: more went than the limit asks\n" << s::text(r);
        expect(e2e::contains(s::text(r), "used least recently")) << "D: collected in silence\n" << s::text(r);
        // The record of a collection two hours old spares the next build one, and that of four hours does not.
        const auto again = [&](int hours) {
            fs::last_write_time(cache / ".collected", fs::file_time_type::clock::now() - std::chrono::hours(hours));
            p.write("src/main.cpp", std::format("int main() {{ return {} - {}; }}\n", hours, hours));
            r = p.mcpp({"build"}, home);
            expect(fatal(e2e::succeeded(r))) << s::text(r);
        };
        const auto four = seed(cache, "four-hours", 'd', kSize, 4);
        s::mcpp({"self", "config", "--cache-max-size", std::to_string(held - kSize / 2)}, nowhere, home);
        again(2);
        expect(fs::exists(older) && fs::exists(four)) << s::text(r);
        again(4);
        expect(!fs::exists(older) && fs::exists(newest)) << s::text(r);
        // An entry of the last three hours stays, and that the limit does not hold is said.
        s::mcpp({"self", "config", "--cache-max-size", "1KiB"}, nowhere, home);
        fs::remove(cache / ".collected", ec);
        e2e::expect_diagnostic("over 1.0 KiB");
        r = s::mcpp({"cache", "gc"}, nowhere, home);
        expect(!fs::exists(four) && fs::exists(newest)) << s::text(r);
        expect(e2e::contains(s::text(r), "used in the last three hours")) << s::text(r);
        // E
        const auto config = root / "config.toml";
        auto text = s::read_file(config);
        text.replace(text.find("\"1KiB\""), 6, "\"many\"");
        std::ofstream(config, std::ios::binary) << text;
        e2e::expect_diagnostic("max_size = \"many\" is no size");
        r = s::mcpp({"cache", "stats"}, nowhere, home);
        expect(e2e::contains(s::text(r), "50.0 GiB")) << "E: " << s::text(r);
        e2e::expect_diagnostic("expected a size");
        expect(e2e::exited(s::mcpp({"self", "config", "--cache-max-size", "many"}, nowhere, home), 2));
    };
}};

}  // namespace
