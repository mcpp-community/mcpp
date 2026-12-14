// The inherited PATH is visible to a build program and is not part of the home
// output directory's identity (design 2026-12-08, mcpp#1065). Naming PATH with
// `mcpp:rerun-if-env-changed` makes that value part of the identity.
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

constexpr std::string_view ran_again = R"(^ *build\.mcpp .* ran [0-9])";

struct OutHome {
    int dirs = 0;
    int runs = 0;
    std::string names;
    // The first digest directory the walk meets: the only one after a first run.
    fs::path first;
};

// Digest directories under the home output of one named program. `rerun-env`
// sits beside them and is not one of them.
OutHome out_home(std::string_view label) {
    OutHome h;
    const auto base = s::case_home() / "build-cache" / "v1" / "out" / std::string(label);
    std::error_code ec;
    if (!fs::is_directory(base, ec)) {
        h.names = "missing";
        return h;
    }
    for (const auto& entry : fs::directory_iterator(base, ec)) {
        if (ec || !entry.is_directory()) continue;
        if (h.dirs == 0) h.first = entry.path();
        ++h.dirs;
        h.names += entry.path().filename().generic_string();
        h.names += ' ';
        const auto runs = entry.path() / "out" / "runs.txt";
        if (!fs::is_regular_file(runs, ec)) continue;
        h.runs += static_cast<int>(std::ranges::count(s::read_file(runs), '\n'));
    }
    return h;
}

// A path library beside the app, so its sources are named and its program
// runs in the home. `program` is the text of build.mcpp.
s::project make_app(const fs::path& root, std::string_view name, std::string_view program) {
    s::project{root / name, {{"mcpp.toml", std::format(R"([package]
name    = "{0}"
version = "0.1.0"

[targets.{0}]
kind = "lib"
)", name)},
                            {"src/lib.cppm", std::format(
                                 "export module {};\nexport int {}_anchor() {{ return 1; }}\n", name, name)},
                            {"build.mcpp", program}}};
    return s::project{root / "app", {{"mcpp.toml", std::format(R"([package]
name    = "app"
version = "0.1.0"

[dependencies]
{0} = {{ path = "../{0}" }}

[targets.app]
kind = "bin"
main = "src/main.cpp"
)", name)},
                                 {"src/main.cpp", std::format(
                                      "import {};\nint main() {{ return {}_anchor() == 1 ? 0 : 1; }}\n",
                                      name, name)}}};
}

std::string prefixed(const fs::path& dir, std::string_view path) {
    const char sep = s::on_windows() ? ';' : ':';
    return dir.string() + sep + std::string(path);
}

E2E path_identity{"path-identity", s::home_fixture, [] {
    "an unnamed PATH does not split the output directory"_test = [] {
        s::own_home(s::home::inherited);
        (void)s::case_home(s::home::inherited);
        const auto tmp = s::case_dir();
        const auto empty_a = tmp / "empty-a";
        const auto empty_b = tmp / "empty-b";
        fs::create_directories(empty_a);
        fs::create_directories(empty_b);
        const char* path = std::getenv("PATH");
        expect(fatal(path != nullptr && *path != '\0')) << "PATH is unset";
        constexpr std::string_view program = R"(#include <cstdlib>
#include <fstream>
#include <string>
int main() {
    const char* out = std::getenv("MCPP_OUT_DIR");
    if (!out || !*out) return 2;
    std::ofstream(std::string(out) + "/runs.txt", std::ios::app) << "ran\n";
    return 0;
}
)";
        auto app = make_app(tmp, "pathid", program);
        auto first = app.mcpp({"build"}, {.env = {{"PATH", prefixed(empty_a, path)}}});
        expect(fatal(e2e::succeeded(first))) << s::text(first);
        auto once = out_home("pathid@0.1.0");
        expect(eq(once.dirs, 1)) << once.names;
        expect(eq(once.runs, 1)) << once.names;

        // A newer source declines the fast path, so preparation runs again and
        // the program's own record is what answers. The output directory does not.
        std::ofstream(app.at("src/main.cpp"), std::ios::app) << '\n';
        auto second = app.mcpp({"build", "-v"}, {.env = {{"PATH", prefixed(empty_b, path)}}});
        expect(fatal(e2e::succeeded(second))) << s::text(second);
        expect(s::has_line_nocase(s::text(second), R"(build\.mcpp.*cached)")) << s::text(second);
        expect(s::no_line(s::text(second), ran_again)) << s::text(second);
        auto still = out_home("pathid@0.1.0");
        expect(eq(still.dirs, 1)) << still.names;
        expect(eq(still.runs, 1)) << still.names;
    };

    "a named PATH is part of the output directory"_test = [] {
        // The first run has no name on record, so it stays in the directory of
        // the unnamed contract. The name is recorded after that run. The next
        // run of the same PATH is a second directory; the one after it is
        // cached there; a different PATH is a third directory.
        s::own_home(s::home::inherited);
        (void)s::case_home(s::home::inherited);
        const auto tmp = s::case_dir();
        const auto empty_a = tmp / "empty-a";
        const auto empty_b = tmp / "empty-b";
        fs::create_directories(empty_a);
        fs::create_directories(empty_b);
        const char* path = std::getenv("PATH");
        expect(fatal(path != nullptr && *path != '\0')) << "PATH is unset";
        constexpr std::string_view program = R"(#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
int main() {
    const char* out = std::getenv("MCPP_OUT_DIR");
    if (!out || !*out) return 2;
    std::ofstream(std::string(out) + "/runs.txt", std::ios::app) << "ran\n";
    std::puts("mcpp:rerun-if-env-changed=PATH");
    return 0;
}
)";
        auto app = make_app(tmp, "pathnamed", program);
        const auto path_a = prefixed(empty_a, path);
        const auto path_b = prefixed(empty_b, path);
        auto build = [&](std::string path_value, bool verbose) {
            std::vector<std::string> args{"build"};
            if (verbose) args.push_back("-v");
            return app.mcpp(std::move(args), {.env = {{"PATH", std::move(path_value)}}});
        };

        auto first = build(path_a, false);
        expect(fatal(e2e::succeeded(first))) << s::text(first);
        auto at = out_home("pathnamed@0.1.0");
        expect(eq(at.dirs, 1)) << at.names;
        expect(eq(at.runs, 1)) << at.names;
        const auto unnamed = at.first;

        auto second = build(path_a, true);
        expect(fatal(e2e::succeeded(second))) << s::text(second);
        at = out_home("pathnamed@0.1.0");
        expect(eq(at.dirs, 2)) << at.names;
        expect(eq(at.runs, 2)) << at.names;

        // A build that has the name on record does not enter the unnamed
        // directory. Removed here, its marker of last use is not written back,
        // so the cache collects that tree (design 2026-12-08 §7.4).
        const auto used = unnamed / ".mcpp-used";
        std::error_code ec;
        expect(fatal(fs::remove(used, ec) && !ec)) << "the unnamed directory carries no marker of last use";

        // The name is in the digest now. A newer source re-enters preparation,
        // and the program's record in that directory is a hit.
        std::ofstream(app.at("src/main.cpp"), std::ios::app) << '\n';
        auto third = build(path_a, true);
        expect(fatal(e2e::succeeded(third))) << s::text(third);
        expect(s::has_line_nocase(s::text(third), R"(build\.mcpp.*cached)")) << s::text(third);
        at = out_home("pathnamed@0.1.0");
        expect(eq(at.dirs, 2)) << at.names;
        expect(eq(at.runs, 2)) << at.names;
        expect(!fs::exists(used)) << "a build that had the name on record marked the unnamed directory used";

        auto fourth = build(path_b, false);
        expect(fatal(e2e::succeeded(fourth))) << s::text(fourth);
        at = out_home("pathnamed@0.1.0");
        expect(eq(at.dirs, 3)) << at.names;
        expect(eq(at.runs, 3)) << at.names;
    };

    "a contract variable named with rerun-if-env-changed does not split the output directory"_test = [] {
        // A variable already hashed verbatim in the environment contract (such as MCPP_TARGET) is
        // part of d0 and overrides the caller's environment for the child. Naming it with
        // `mcpp:rerun-if-env-changed` must not write it to `rerun-env`, split the home output
        // directory on the second project, or miss the global package cache.
        s::own_home(s::home::inherited);
        (void)s::case_home(s::home::inherited);
        const auto tmp = s::case_dir();
        constexpr std::string_view program = R"(#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
int main() {
    const char* out = std::getenv("MCPP_OUT_DIR");
    if (!out || !*out) return 2;
    std::ofstream(std::string(out) + "/runs.txt", std::ios::app) << "ran\n";
    const std::string gen = std::string(out) + "/gen.cppm";
    std::ofstream(gen) << "export module contractnamed.gen;\nexport int gen_value() { return 7; }\n";
    std::puts("mcpp:rerun-if-env-changed=MCPP_TARGET");
    std::printf("mcpp:generated=%s\n", gen.c_str());
    return 0;
}
)";
        auto one = make_app(tmp, "contractnamed", program);
        auto first = one.mcpp({"build"}, {.env = {{"MCPP_TARGET", "ambient-one"}}});
        expect(fatal(e2e::succeeded(first))) << s::text(first);
        auto at = out_home("contractnamed@0.1.0");
        expect(eq(at.dirs, 1)) << at.names;
        expect(eq(at.runs, 1)) << at.names;
        expect(!fs::exists(s::case_home() / "build-cache" / "v1" / "out" / "contractnamed@0.1.0" / "rerun-env"))
            << "a verbatim contract variable was recorded in rerun-env";

        s::project two{tmp / "app-two", {{"mcpp.toml", R"([package]
name    = "app-two"
version = "0.1.0"

[dependencies]
contractnamed = { path = "../contractnamed" }

[targets.app-two]
kind = "bin"
main = "src/main.cpp"
)"},
                                         {"src/main.cpp", "import contractnamed;\nint main() { return contractnamed_anchor() == 1 ? 0 : 1; }\n"}}};
        auto second = two.mcpp({"build", "-v"}, {.env = {{"MCPP_TARGET", "ambient-two"}}});
        expect(fatal(e2e::succeeded(second))) << s::text(second);
        expect(s::no_line(s::text(second), ran_again)) << s::text(second);
        expect(s::has_line(s::text(second), R"(Cached +contractnamed )")) << s::text(second);
        at = out_home("contractnamed@0.1.0");
        expect(eq(at.dirs, 1)) << at.names;
        expect(eq(at.runs, 1)) << at.names;
    };
}};

}  // namespace
