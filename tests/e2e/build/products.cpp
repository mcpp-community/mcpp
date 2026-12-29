// The products of a build stand under a path its target and its profile name (design 2026-12-28 §2,
// SPEC-004 §9): `target/<target>/<profile>/bin/`. A the path does not state the compiler, the level
// or an earlier build, and a wildcard over it finds one file for each profile; B the members of a
// workspace that build in two configurations each have theirs; C a build that fails changes none,
// and one no target makes any more goes; D a build program places the products in a directory of its
// own through one call, and a plugin's feature alone does so; E a directory an earlier mcpp built in
// is taken over; F the levels of `[build] reproducibility` decide which inputs are accepted and which
// of the engine's directories stay, never the path.
import std;
import mcpplibs.mtest;
import nlohmann.json;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

void build_ok(const e2e::outcome& r, std::string_view what) {
    expect(fatal(e2e::succeeded(r))) << what << "\n" << s::text(r);
}

// The one directory of products `target/<target>/<profile>/bin`.
fs::path products(const s::project& p, std::string_view profile) {
    const auto found = s::glob(p.at("target"), std::format("*/{}/bin", profile));
    expect(fatal(found.size() == 1u)) << found.size() << " directories of products for " << profile;
    return found.front();
}
// The programs of a directory of products. On the MSVC ABI a program database is beside each
// (windows/msvc.cpp) and the DLLs of the C++ runtime (windows/placement.cpp).
std::vector<std::string> names(const fs::path& dir) {
    std::vector<std::string> out;
    std::error_code ec;
    for (const auto& e : fs::recursive_directory_iterator(dir, ec))
        if (!e.is_directory() && e.path().extension() != ".pdb" && e.path().extension() != ".dll") out.push_back(e.path().lexically_relative(dir).generic_string());
    std::ranges::sort(out);
    return out;
}
std::size_t configurations(const s::project& p) { return s::glob(p.at("target"), ".build/*").size(); }

constexpr std::string_view kManifest = "[package]\nname    = \"hello\"\nversion = \"0.1.0\"\n";
constexpr std::string_view kMain = "#include <cstdio>\nint main() { std::puts(\"hello\"); }\n";

E2E products_suite{"products", s::home_fixture, [] {
    "a product stands under its target and profile"_test = [] {
        s::project p{{"mcpp.toml", kManifest}, {"src/main.cpp", kMain}};
        auto r = p.mcpp({"build"});
        build_ok(r, "build");
        const auto dev = products(p, "dev") / s::exe("hello");
        expect(fatal(fs::is_regular_file(dev) && !fs::is_symlink(dev))) << "A: no product, or a link";
        const auto shown = dev.lexically_relative(p.dir()).generic_string();
        expect(e2e::contains(s::text(r), std::format("→ {}", shown))) << "A: `Finished` does not name " << shown << "\n" << s::text(r);
        expect(e2e::contains(s::run(dev).out, "hello"));
        const auto at = fs::last_write_time(dev);

        // Nothing to do: the same line, and the product is not written.
        r = p.mcpp({"build"});
        build_ok(r, "the second build");
        expect(e2e::contains(s::text(r), std::format("→ {}", shown))) << s::text(r);
        expect(fs::last_write_time(dev) == at) << "A: a build with nothing to do wrote the product";

        build_ok(p.mcpp({"build", "--release"}), "build --release");
        expect(eq(s::glob(p.at("target"), "*/*/bin/" + s::exe("hello")).size(), std::size_t{2})) << "A: a wildcard finds one for each profile";

        // `run` names the product, and the record gives both paths.
        r = p.mcpp({"run"});
        build_ok(r, "run");
        expect(e2e::contains(s::text(r), "dev/bin/")) << "A: `Running` does not name the product\n" << s::text(r);
        const auto last = s::json_file(p.at("target/.last-result.json"))["data"]["result"].get<std::string>();
        const auto artifact = s::json_file(last)["data"]["artifacts"][0];
        expect(eq(artifact["productPath"].get<std::string>(), shown));
        expect(fs::is_regular_file(artifact["path"].get<std::string>()));

        // A product removed by hand is placed again although nothing is compiled.
        fs::remove(dev);
        build_ok(p.mcpp({"build"}), "the build after the product was removed");
        expect(fs::exists(dev)) << "A: the product was not placed again";
    };

    "debug is another spelling of dev and an unknown profile is refused"_test = [] {
        s::project p{{"mcpp.toml", kManifest}, {"src/main.cpp", kMain}};
        build_ok(p.mcpp({"build", "--profile", "debug"}), "--profile debug");
        expect(fs::exists(products(p, "dev") / s::exe("hello")));
        expect(s::glob(p.at("target"), "*/debug").empty()) << "one concept has two directories";
        e2e::expect_diagnostic("no profile is named `relase`");
        const auto r = p.mcpp({"build", "--profile", "relase"});
        expect(!e2e::succeeded(r)) << "a misspelt profile was built";
        expect(e2e::contains(s::text(r), "no profile is named `relase`; did you mean `release`?")) << s::text(r);
        // A project's own [profile.debug] is a profile of that name.
        p.write("mcpp.toml", std::string(kManifest) + "\n[profile.debug]\nopt = 1\ndebug = true\n");
        build_ok(p.mcpp({"build", "--profile", "debug"}), "a [profile.debug] of the project");
        expect(fs::exists(products(p, "debug") / s::exe("hello")));
    };

    "a failed build changes no product and a product no target makes goes"_test = [] {
        s::project p{{"mcpp.toml", std::string(kManifest) + "\n[targets.one]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"
                                                            "\n[targets.two]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"},
                     {"src/main.cpp", kMain}};
        build_ok(p.mcpp({"build"}), "build");
        const auto dir = products(p, "dev");
        expect(eq(names(dir), std::vector{s::exe("one"), s::exe("two")}));
        const auto before = s::read_file(dir / s::exe("one"));
        p.write("src/main.cpp", "int main() { return no_such_name; }\n");
        e2e::expect_diagnostic("build failed in hello");
        expect(!e2e::succeeded(p.mcpp({"build"})));
        expect(s::read_file(dir / s::exe("one")) == before) << "C: a failed build changed a product";
        p.write("src/main.cpp", kMain);
        p.write("mcpp.toml", std::string(kManifest) + "\n[targets.one]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"
                                                      "\n[targets.three]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n");
        build_ok(p.mcpp({"build"}), "the renamed target");
        expect(eq(names(dir), std::vector{s::exe("one"), s::exe("three")})) << "C: the product of a target that is gone stayed";
    };

    "a program that runs does not hold back the build that replaces it"_test = [] {
        // SPEC-011 §3: Windows refuses to write over the file of a running program, and lets it be renamed.
        s::project p{{"mcpp.toml", kManifest}};
        // With an argument the program runs until its input ends.
        const auto source = [](std::string_view word) {
            return std::format("#include <cstdio>\nint main(int argc, char**) {{\n    std::puts(\"{}\");\n    std::fflush(stdout);\n"
                               "    while (argc > 1 && std::getchar() != EOF) {{}}\n}}\n", word);
        };
        p.write("src/main.cpp", source("first"));
        build_ok(p.mcpp({"build"}), "build");
        const auto dev = products(p, "dev") / s::exe("hello");
        auto running = e2e::session::start({.argv = {dev.string(), "wait"}, .cwd = p.dir()});
        expect(fatal(running.started()));
        expect(fatal(running.saw("first", std::chrono::seconds{30}))) << "C: the program did not start";
        p.write("src/main.cpp", source("second"));
        const auto r = p.mcpp({"build"});
        const auto now = s::run(dev);
        running.close_input();
        const auto first = running.finish(std::chrono::minutes{1});
        build_ok(r, "C: the build beside the running program");
        expect(e2e::contains(now.out, "second")) << "C: the product is the earlier program\n" << s::text(now);
        expect(e2e::succeeded(first)) << "C: the running program did not end well\n" << running.transcript();
        // What was set aside goes with the next placement.
        p.write("src/main.cpp", source("third"));
        build_ok(p.mcpp({"build"}), "C: the build after it ended");
        expect(eq(names(products(p, "dev")), std::vector{s::exe("hello")})) << "C: the file of the ended program stayed";
    };

    "members in two configurations each have their products"_test = [] {
        s::project ws{{"mcpp.toml", "[workspace]\nmembers = [\"a\", \"b\"]\n"},
                      {"a/mcpp.toml", "[package]\nname = \"a\"\nversion = \"0.1.0\"\nstandard = \"c++23\"\n"}, {"a/src/main.cpp", kMain},
                      {"b/mcpp.toml", "[package]\nname = \"b\"\nversion = \"0.1.0\"\nstandard = \"c++26\"\n"}, {"b/src/main.cpp", kMain}};
        const auto r = ws.mcpp({"build", "--workspace"});
        build_ok(r, "build --workspace");
        expect(eq(configurations(ws), std::size_t{2})) << "B: the case needs two configurations";
        expect(eq(names(products(ws, "dev")), std::vector{"a/" + s::exe("a"), "b/" + s::exe("b")}));
        expect(e2e::contains(s::text(r), "/dev/bin/ (2 products)")) << s::text(r);
    };

    "a build program and a plugin place the products in a directory of their own"_test = [] {
        const auto work = s::case_dir();
        s::project app(work / "app", {
            {"mcpp.toml", kManifest}, {"src/main.cpp", kMain}, {".gitignore", "target/\n"},
            {"build.mcpp", "import mcpp;\nint main() { mcpp::place_products(\"out/bin\"); }\n"}});
        build_ok(app.mcpp({"build"}), "a build program that places its products");
        expect(fs::exists(app.at("out/bin") / s::exe("hello"))) << "D: not placed";
        expect(fs::exists(products(app, "dev") / s::exe("hello"))) << "D: the engine's own path is gone";
        app.write("build.mcpp", "import mcpp;\nint main() { mcpp::place_products(\"../elsewhere\"); }\n");
        e2e::expect_diagnostic("stated mcpp::place_products");
        auto r = app.mcpp({"build"});
        expect(!e2e::succeeded(r) && e2e::contains(s::text(r), "mcpp::place_products(\"../elsewhere\")")) << s::text(r);
        app.write("build.mcpp", "import mcpp;\nint main() { mcpp::place_products(\"out/bin\"); }\n");
        build_ok(app.mcpp({"clean"}), "clean");
        expect(!app.exists("out") && !app.exists("target")) << "D: `mcpp clean` left what was placed outside target/";

        // The feature alone: no build program, no source the module compiles.
        s::project plugin(work / "plugin", {
            {"mcpp.toml", "[package]\nname = \"layouts\"\nversion = \"0.1.0\"\n\n[build]\nsources = [\"src/layouts.cppm\"]\n\n"
                          "[features.layout-flat]\nsources = [\"src/flat.cppm\"]\nrule_module = \"demo.layout.flat\"\n"},
            {"src/layouts.cppm", "export module demo.layouts;\n"},
            {"src/flat.cppm", "export module demo.layout.flat;\nimport std;\nimport mcpp;\nexport namespace demo::layout::flat {\n"
                              "bool apply() { mcpp::place_products((std::string(\"target/\") + mcpp::profile()).c_str()); return true; }\n}\n"}});
        s::project user(work / "user", {
            {"mcpp.toml", std::string(kManifest) + "\n[build-dependencies]\nlayouts = { path = \"../plugin\", features = [\"layout-flat\"] }\n"},
            {"src/main.cpp", kMain}});
        build_ok(user.mcpp({"build"}), "a project that requests the layout");
        expect(user.exists("target/dev/" + s::exe("hello"))) << "D: the feature alone placed nothing";
        user.write("mcpp.toml", kManifest);
        build_ok(user.mcpp({"build"}), "the project without the layout");
        expect(!user.exists("target/dev")) << "D: the layout's files stayed after it was dropped";

        // Two members that would give one file.
        s::project ws(work / "ws", {
            {"mcpp.toml", "[workspace]\nmembers = [\"a\", \"b\"]\n\n[workspace.dependencies]\n"
                          "layouts = { path = \"../plugin\", features = [\"layout-flat\"] }\n"},
            {"a/mcpp.toml", "[package]\nname = \"a\"\nversion = \"0.1.0\"\n[build-dependencies]\nlayouts.workspace = true\n"
                            "[targets.same]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"}, {"a/src/main.cpp", kMain},
            {"b/mcpp.toml", "[package]\nname = \"b\"\nversion = \"0.1.0\"\n[build-dependencies]\nlayouts.workspace = true\n"
                            "[targets.same]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"}, {"b/src/main.cpp", kMain}});
        e2e::expect_diagnostic("two products are placed at");
        r = ws.mcpp({"build", "--workspace"});
        expect(!e2e::succeeded(r) && e2e::contains(s::text(r), "two products are placed at `target/dev/" + s::exe("same") + "`")) << s::text(r);
    };

    "a directory an earlier mcpp built in is taken over"_test = [] {
        s::project p{{"mcpp.toml", kManifest}, {"src/main.cpp", kMain}};
        build_ok(p.mcpp({"build"}), "build");
        const auto dir = s::glob(p.at("target"), ".build/*").front();
        const auto triple = products(p, "dev").parent_path().parent_path();
        // As 2026.12.27.3 left it: the configuration beside its target's name, no products placed. Copied, and
        // the graph removed: on Windows a process of the compiler may hold a file of the directory a while yet.
        fs::remove_all(triple);
        fs::create_directories(triple);
        fs::copy(dir, triple / dir.filename(), fs::copy_options::recursive);
        fs::remove(dir / "build.ninja");
        std::error_code held;
        fs::remove_all(p.at("target/.build"), held);
        for (const auto* record : {".products.json", ".build_cache"}) p.remove(std::format("target/{}", record));
        build_ok(p.mcpp({"build"}), "the first build after the upgrade");
        expect(eq(configurations(p), std::size_t{1}));
        expect(!fs::exists(triple / dir.filename())) << "E: the earlier directory stands beside the new one";
        expect(fs::exists(products(p, "dev") / s::exe("hello")));
    };

    "a level keeps the path and decides what is accepted and what stays"_test = [] {
        // A dependency a branch names, which only a lock holds to one commit.
        s::project lib(s::case_dir() / "lib", {{"mcpp.toml", "[package]\nname = \"lib\"\nversion = \"0.1.0\"\n\n[targets.lib]\nkind = \"lib\"\n"},
                                               {"src/lib.cpp", "int lib() { return 0; }\n"}});
        const auto git = s::on_path("git");
        if (!git) skip("git is not installed");
        for (const auto& args : std::vector<std::vector<std::string>>{
                 {"init", "--quiet", "-b", "main"}, {"add", "-A"},
                 {"-c", "user.name=test", "-c", "user.email=test@local", "commit", "--quiet", "-m", "lib"}}) {
            auto words = args;
            words.insert(words.begin(), {"-C", lib.dir().string()});
            expect(fatal(e2e::succeeded(s::run(*git, words)))) << "git " << args.front();
        }
        s::project p{{"mcpp.toml", std::string(kManifest) + std::format("\n[dependencies]\nlib = {{ git = \"file://{}\", branch = \"main\" }}\n",
                                                                        lib.dir().generic_string())}, {"src/main.cpp", kMain}};
        // Strict: the resolution is the recorded one.
        e2e::expect_diagnostic("there is no mcpp.lock");
        e2e::expect_diagnostic("expected \"strict\", \"default\" or \"relaxed\"");
        auto r = p.mcpp({"build", "--reproducibility", "strict"});
        expect(!e2e::succeeded(r)) << "F: a strict build without a lock\n" << s::text(r);
        expect(e2e::contains(s::text(r), "reproducibility = \"strict\" was given and there is no mcpp.lock")) << s::text(r);
        build_ok(p.mcpp({"build"}), "build");
        const auto dev = products(p, "dev") / s::exe("hello");
        build_ok(p.mcpp({"build", "--reproducibility", "strict"}), "a strict build");
        expect(eq(configurations(p), std::size_t{2})) << "F: a strict build has a directory of its own";
        expect(eq(products(p, "dev") / s::exe("hello"), dev)) << "F: the path states the level";
        // `trim_paths` is on. The debug map of a Mach-O program names its objects, which no prefix map reaches.
        if (!s::on_macos())
            expect(!e2e::contains(s::read_file(dev), p.dir().generic_string())) << "F: a strict product names where it was built";
        // The project states it, and a word that names no level is refused.
        p.write("mcpp.toml", p.read("mcpp.toml") + "\n[build]\nreproducibility = \"tight\"\n");
        r = p.mcpp({"build"});
        expect(!e2e::succeeded(r) && e2e::contains(s::text(r), "expected \"strict\", \"default\" or \"relaxed\"")) << s::text(r);

        // Relaxed: of each target and profile, the directory of the last build.
        auto text = p.read("mcpp.toml");
        text.replace(text.find("tight"), 5, "relaxed");
        p.write("mcpp.toml", text);
        build_ok(p.mcpp({"build", "--release"}), "a relaxed release build");
        build_ok(p.mcpp({"build"}), "a relaxed build");
        expect(eq(configurations(p), std::size_t{2})) << "F: one for dev, one for release";
        p.write("mcpp.toml", text + "\n[profile.dev]\nopt = 1\ndebug = true\n");
        r = p.mcpp({"build"});
        build_ok(r, "a relaxed build of other knobs");
        expect(eq(configurations(p), std::size_t{2})) << "F: the configuration it replaced stayed\n" << s::text(r);
        expect(e2e::contains(s::text(r), "reproducibility = \"relaxed\"")) << s::text(r);
    };

    "a strict build gives the same bytes in two directories"_test[s::gcc][s::elf] = [] {
        // Compiled each time: the cache would answer the second with the objects of the first.
        const s::files files{
            {"mcpp.toml", kManifest},
            {"src/main.cpp", "import std;\nimport hello.part;\nint main() { std::println(\"{} {}\", part(), std::source_location::current().file_name()); }\n"},
            {"src/part.cppm", "export module hello.part;\nexport int part() { return 7; }\n"}};
        s::project one(s::case_dir() / "one", files), other(s::case_dir() / "another/place", files);
        for (const std::string profile : {"dev", "release"}) {
            for (const auto* p : {&one, &other}) build_ok(p->mcpp({"build", "--profile", profile, "--reproducibility", "strict", "--cache", "off"}), profile);
            expect(s::read_file(products(one, profile) / s::exe("hello")) == s::read_file(products(other, profile) / s::exe("hello")))
                << "F: the " << profile << " program depends on the directory or on the process that built it";
        }
    };

    "clean --keep-latest keeps the last build of each target and profile"_test = [] {
        s::project p{{"mcpp.toml", kManifest}, {"src/main.cpp", kMain}};
        build_ok(p.mcpp({"build"}), "build");
        build_ok(p.mcpp({"build", "--release"}), "build --release");
        p.write("mcpp.toml", std::string(kManifest) + "\n[profile.dev]\nopt = 1\ndebug = true\n");
        build_ok(p.mcpp({"build"}), "build with other knobs");
        expect(fatal(eq(configurations(p), std::size_t{3})));
        const auto dev = products(p, "dev") / s::exe("hello");
        const auto r = p.mcpp({"clean", "--keep-latest"});
        build_ok(r, "clean --keep-latest");
        expect(eq(configurations(p), std::size_t{2})) << s::text(r);
        expect(fs::exists(dev) && fs::exists(products(p, "release") / s::exe("hello"))) << "a product went";
        e2e::expect_diagnostic("--keep-latest states what is kept");
        expect(!e2e::succeeded(p.mcpp({"clean", "--keep-latest", "--stale"}))) << "two rules of what stays";
        build_ok(p.mcpp({"clean", "--stale", "--older-than", "0"}), "clean --stale");
        expect(fs::exists(dev)) << "a sweep of the engine's directories took a product";
    };

    "clean removes names that together are longer than one path"_test[s::elf] = [] {
        // The tests of a program may leave such a tree in target/; the system takes 4096 bytes for one path.
        s::project p{{"mcpp.toml", kManifest}, {"src/main.cpp", kMain}};
        build_ok(p.mcpp({"build"}), "build");
        const auto half = [&](std::string_view name) {
            auto deep = p.at("target") / name;
            for (int i = 0; i < 12; ++i) deep /= std::string(200, 'd');
            fs::create_directories(deep);
            return deep;
        };
        const auto first = half("first"), second = half("second");
        p.write((second.lexically_relative(p.dir()) / "file").generic_string(), "x");
        fs::rename(p.at("target/second"), first / "second");
        build_ok(p.mcpp({"clean"}), "clean");
        for (const auto& left : fs::directory_iterator(p.dir()))
            expect(!left.path().filename().string().starts_with("target")) << left.path() << " is left";
    };
}};

}  // namespace
