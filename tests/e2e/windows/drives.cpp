// A project on another drive than the home, and in the root of one: a drive has a root but no name
// above it, and a path of one drive has no relative form on another. `subst` gives a directory a
// drive letter of its own. A the project builds, its product is placed and runs; B a second build
// has nothing to do; C `mcpp clean` leaves the sources; D the products of a build program's own
// directory are placed on that drive too.
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

// A drive letter standing for `dir` until the end of the scope; none when each is taken.
struct drive {
    std::string letter;
    explicit drive(const fs::path& dir) {
        for (const char c : std::string_view("RSTUVWXYZ")) {
            const auto name = std::format("{}:", c);
            std::error_code ec;
            if (fs::exists(name + "\\", ec) || !e2e::succeeded(s::run("subst", {name, dir.string()}))) continue;
            letter = name;
            return;
        }
    }
    drive(const drive&) = delete;
    drive& operator=(const drive&) = delete;
    ~drive() { if (!letter.empty()) s::run("subst", {letter, "/D"}); }
    fs::path root() const { return letter + "\\"; }
};

E2E drives{"drives", s::home_fixture, [] {
    "a project in the root of a drive"_test[s::windows] = [] {
        const auto held = s::case_dir() / "held";
        s::project on_disk(held, {{"mcpp.toml", "[package]\nname    = \"rooted\"\nversion = \"0.1.0\"\n"},
                                  {"src/main.cpp", "import std;\nimport rooted;\nint main() { std::println(\"{}\", answer()); }\n"},
                                  {"src/rooted.cppm", "export module rooted;\nexport int answer() { return 42; }\n"}});
        const drive x(held);
        if (x.letter.empty()) skip("no drive letter is free, or subst gives none");
        const auto built = [&](std::vector<std::string> args) {
            const auto r = s::mcpp(std::move(args), x.root());
            expect(fatal(e2e::succeeded(r))) << s::text(r);
            return s::text(r);
        };
        built({"build"});
        const auto products = s::glob(x.root() / "target", "*/dev/bin/rooted.exe");
        expect(fatal(products.size() == 1u)) << "A: " << products.size() << " products";
        expect(e2e::contains(s::run(products.front()).out, "42")) << "A";
        expect(e2e::contains(built({"run"}), "42")) << "A: mcpp run";
        const auto at = fs::last_write_time(products.front());
        built({"build"});
        expect(fs::last_write_time(products.front()) == at) << "B";
        on_disk.write("build.mcpp", "import mcpp;\nint main() { mcpp::place_products(\"out\"); }\n");
        built({"build"});
        expect(on_disk.exists("out/rooted.exe")) << "D";
        built({"clean"});
        expect(!on_disk.exists("target") && !on_disk.exists("out/rooted.exe") && on_disk.exists("src/main.cpp")) << "C";
    };
}};

}  // namespace
