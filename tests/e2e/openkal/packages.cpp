// Library packages on a platform that links with ld.lld itself (design 2026-12-25, M14 to M20):
// what a dependency states of its libraries reaches the image's link, and a package `mcpp pack`
// writes for such a target, static and shared, is linked and run as written.
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

#if defined(__x86_64__) || defined(_M_X64)
constexpr std::string_view host_arch = "x86_64";
#elif defined(__aarch64__) || defined(_M_ARM64)
constexpr std::string_view host_arch = "aarch64";
#else
constexpr std::string_view host_arch = "";
#endif

std::string openkal_target() {
    if (host_arch.empty()) skip("no ok-image row for this machine");
    return std::string(host_arch) + "-openkal";
}

// A target's first file under `root` matching `pattern` (`ls <pattern> | head -1`).
std::optional<fs::path> first(const fs::path& root, std::string_view pattern) {
    auto found = s::glob(root, pattern);
    if (found.empty()) return std::nullopt;
    return found.front();
}

// No C library, no C++ run-time, no compiler run-time: the image is its own.
constexpr std::string_view no_layers = "[target.'cfg(platform = \"openkal\")'.layers]\nc-abi            = false\n\"c++-abi\"        = false\ncompiler-runtime = false\n";

// An image with no C library that calls `add` of a library and writes what it returned.
constexpr std::string_view adder_main = R"(typedef unsigned long u;
struct kal_stream { u h; };
struct kal_stream kal_stdout(void);
long kal_stream_write(struct kal_stream, const void*, u);
unsigned long __stack_chk_guard;
__attribute__((noreturn)) void __stack_chk_fail(void) { __builtin_trap(); }
int add(int, int);
int alias_of_add(int, int);
int ok_main(void) {
    int ok = add(2, 3) == 5 && alias_of_add(4, 5) == 9;
    kal_stream_write(kal_stdout(), ok ? "linked: 5 9\n" : "linked: no \n", 12);
    return 0;
}
)";

// A library with a module interface, whose definitions use the C++ run-time.
void write_mathkit(const fs::path& dir) {
    s::project(dir, {{"mcpp.toml", "[package]\nname    = \"mathkit\"\nversion = \"0.1.0\"\n\n"
                                   "[targets.mathkit]\nkind = \"lib\"\n\n"
                                   "[targets.mathkit-shared]\nkind   = \"shared\"\nsoname = \"libmathkit.so.1\"\n"},
                     {"src/mathkit.cppm", "export module mathkit;\nexport namespace mk { int add(int a, int b); int length(const char* text); }\n"},
                     {"src/impl.cpp", "module mathkit;\nimport std;\nnamespace mk {\n"
                                      "int add(int a, int b) { return a + b; }\n"
                                      "int length(const char* text) { return static_cast<int>(std::string(text).size()); }\n}\n"}});
}

// A shared library of a C interface, one function annotated and one not.
void write_api(const fs::path& dir) {
    s::project(dir, {{"mcpp.toml", std::format("[package]\nname    = \"api\"\nversion = \"0.1.0\"\n\n[targets.api]\nkind = \"shared\"\n\n{}", no_layers)},
                     {"src/api.c", "__attribute__((visibility(\"default\"))) int api_answer(void) { return 42; }\n"
                                   "int api_inner(void) { return 7; }\n"}});
}

// An image with no C library that calls `api_answer` of a shared image and writes what it returned.
constexpr std::string_view api_main = R"(typedef unsigned long u;
struct kal_stream { u h; };
struct kal_stream kal_stdout(void);
long kal_stream_write(struct kal_stream, const void*, u);
unsigned long __stack_chk_guard;
__attribute__((noreturn)) void __stack_chk_fail(void) { __builtin_trap(); }
int api_answer(void);
int ok_main(void) {
    kal_stream_write(kal_stdout(), api_answer() == 42 ? "carried: 42\n" : "carried: no\n", 12);
    return 0;
}
)";

// A tool of the llvm payload of the home the tests build in.
fs::path llvm_tool(std::string_view name) {
    auto found = s::glob(s::shared_home() / "registry/data/xpkgs/xim-x-llvm", std::format("*/bin/{}", name));
    if (found.empty()) skip("no llvm payload");
    return found.back();
}

// The names a shared image defines for the loader.
std::string dynamic_symbols(const fs::path& image) {
    return s::run(llvm_tool("llvm-nm"), {"-D", "--defined-only", image.string()}).out;
}

// Whether an image still holds its symbol table, which stripping removes.
bool has_symbol_table(const fs::path& image) {
    return s::run(llvm_tool("llvm-readelf"), {"-S", image.string()}).out.contains(".symtab");
}

// The build-id of an image or of its debug file, as readelf prints it.
std::string build_id(const fs::path& image) {
    const auto notes = s::run(llvm_tool("llvm-readelf"), {"-n", image.string()}).out;
    const auto at = notes.find("Build ID: ");
    return at == notes.npos ? std::string{} : notes.substr(at + 10, notes.find('\n', at) - at - 10);
}

// The consumer of a packed mathkit at `package`, by its module.
s::project consumer(const fs::path& dir, const fs::path& package) {
    return s::project(dir, {{"mcpp.toml", std::format("[package]\nname    = \"use\"\nversion = \"0.1.0\"\n\n"
                                                      "[dependencies]\nmathkit = {{ path = \"{}\" }}\n", package.generic_string())},
                            {"src/main.cpp", "import std;\nimport mathkit;\nint main() {\n"
                                             "    std::println(\"mathkit: {} {}\", mk::add(2, 3), mk::length(\"openkal\"));\n}\n"}});
}

E2E packages{"packages", s::home_fixture, timeout{std::chrono::minutes{30}}, [] {
    "1200 a dependency's libraries reach a direct link"_test[s::llvm] = [] {
        // A package states its library as `link_library_dirs` and `libraries`, and an `ldflags`
        // word in the spelling a compiler driver takes; the image's platform links with ld.lld
        // itself. Both reach the link, and the image runs.
        const auto target = openkal_target();
        const auto tmp = s::case_dir();
        s::project lib(tmp / "add", {{"mcpp.toml", std::format("[package]\nname    = \"add\"\nversion = \"0.1.0\"\n\n[targets.add]\nkind = \"lib\"\n\n{}", no_layers)},
                                     {"src/add.c", "int add(int a, int b) { return a + b; }\n"}});
        auto r = lib.mcpp({"build", "--target", target});
        expect(fatal(e2e::succeeded(r))) << "the library did not build\n" << s::text(r);
        const auto archive = first(lib.at("target"), target + "/*/bin/libadd.a");
        expect(fatal(archive.has_value())) << "no libadd.a\n" << s::text(r);

        s::project dep(tmp / "adder", {{"mcpp.toml", "[package]\nname    = \"adder\"\nversion = \"0.1.0\"\n\n[targets.adder]\nkind = \"lib\"\n\n"
                                                     "[build]\nsources = []\nldflags = [\"-Wl,--defsym=alias_of_add=add\"]\n\n"
                                                     "[runtime]\nlink_library_dirs = [\"lib\"]\nlibraries         = [\"add\"]\n"}});
        fs::create_directories(dep.at("lib"));
        fs::copy_file(*archive, dep.at("lib/libadd.a"));

        s::project app(tmp / "app", {{"mcpp.toml", std::format("[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.c\"\n\n"
                                                               "[dependencies]\nadder = {{ path = \"../adder\" }}\n\n{}", no_layers)},
                                     {"src/main.c", adder_main}});
        r = app.mcpp({"run", "--target", target});
        expect(fatal(e2e::succeeded(r))) << "the image did not link or run\n" << s::text(r);
        expect(e2e::contains(s::text(r), "linked: 5 9")) << s::text(r);
        // A name that no package holds is a library of the system's, and an image has none: `-lm` was not found. This
        // program has no C library either, which would answer the names, so the build is refused before it links.
        app.write("mcpp.toml", s::read_file(app.at("mcpp.toml")) + "\n[runtime]\nlibraries = [\"m\"]\n");
        r = app.mcpp({"run", "--target", target});
        expect(fatal(r.started && r.status != 0)) << "a library of the system was asked of an image's link\n" << s::text(r);
        expect(e2e::contains(s::text(r), "`m` of `[runtime] libraries`, stated by app@0.1.0, has no source")) << s::text(r);

        // Over the platform's C library: the directory in each spelling of the option; the names that library answers
        // itself, of which nothing is said; and one that nothing holds.
        const auto held = dep.at("lib").generic_string();
        for (const auto& words : {std::format("\"-L{}\"", held), std::format("\"-L\", \"{}\"", held),
                                  std::format("\"-Wl,-L,{}\"", held), std::format("\"-Wl,--library-path={}\"", held)}) {
            s::project own(tmp / "own", {{"mcpp.toml", std::format("[package]\nname    = \"own\"\nversion = \"0.1.0\"\n\n[targets.own]\nkind = \"bin\"\nmain = \"src/main.c\"\n\n"
                                                                   "[build]\nldflags = [{}]\n\n[runtime]\nlibraries = [\"add\", \"m\", \"pthread\"]\n", words)},
                                         {"src/main.c", "int add(int, int);\nint main(void) { return add(2, 3) == 5 ? 0 : 1; }\n"}});
            r = own.mcpp({"run", "--target", target});
            expect(e2e::succeeded(r)) << words << "\n" << s::text(r);
            for (const std::string name : {"add", "m", "pthread"})
                expect(s::lacks(s::text(r), "`" + name + "` of `[runtime] libraries`")) << words << "\n" << s::text(r);
            own.write("mcpp.toml", s::read_file(own.at("mcpp.toml")) + "\n[target.'cfg(os = \"openkal\")'.runtime]\nlibraries = [\"vend\"]\n");
            r = own.mcpp({"run", "--target", target});
            expect(r.started && r.status != 0) << words << "\n" << s::text(r);
            expect(e2e::contains(s::text(r), "`vend` of `[runtime] libraries`, stated by own@0.1.0, has no source"))
                << words << "\n" << s::text(r);
        }
    };

    "1201 a packed library names no layer the platform supplies"_test[s::llvm] = [] {
        // The static package of a library built for the target names none of the packages the
        // platform added for the C library and the C++ run-time: its consumer's platform adds
        // its own, and the consumer builds and runs.
        const auto target = openkal_target();
        const auto tmp = s::case_dir();
        write_mathkit(tmp / "mathkit");
        auto r = s::mcpp({"pack", "mathkit", "--target", target, "--pkg-format", "dir", "-o", (tmp / "static").string()}, tmp / "mathkit");
        expect(fatal(e2e::succeeded(r))) << "pack failed\n" << s::text(r);
        const auto manifest = s::read_file(tmp / "static/mcpp.toml");
        expect(s::lacks(manifest, "openkal-musl")) << manifest;
        expect(s::lacks(manifest, "openkal-llvm-runtime")) << manifest;
        r = consumer(tmp / "use", tmp / "static").mcpp({"run", "--target", target});
        expect(fatal(e2e::succeeded(r))) << "the consumer of the static package did not build or run\n" << s::text(r);
        expect(e2e::contains(s::text(r), "mathkit: 5 7")) << s::text(r);
    };

    "1202 an ELF soname does not name an image"_test[s::llvm] = [] {
        // `soname = "libmathkit.so.1"` is a name of the ELF form `.so`; this platform names a
        // shared library `lib{name}.okso`. The image takes the platform's name, and the build
        // says which key was not used.
        const auto target = openkal_target();
        const auto tmp = s::case_dir();
        write_mathkit(tmp / "mathkit");
        auto r = s::mcpp({"build", "--target", target}, tmp / "mathkit");
        expect(fatal(e2e::succeeded(r))) << "the library did not build\n" << s::text(r);
        expect(e2e::contains(s::text(r), "[targets.mathkit-shared] soname = \"libmathkit.so.1\"")) << s::text(r);
        const auto image = first(tmp / "mathkit/target", target + "/*/bin/libmathkit-shared.okso");
        expect(fatal(image.has_value())) << "no libmathkit-shared.okso\n" << s::text(r);
        const auto dynamic = s::run(llvm_tool("llvm-readelf"), {"-d", image->string()}).out;
        expect(e2e::contains(dynamic, "[libmathkit-shared.okso]")) << dynamic;
    };

    "1203 a packed program is stripped before it is sealed"_test[s::llvm] = [] {
        // A sealed image cannot be stripped. The package strips the link's own output and seals
        // what is left, and its program runs; `--no-strip` packs the image as built. Either way the
        // image has the build-id the build gave it, and so has the debug file set apart: the link's
        // own is over the symbol table, which two hosts write in two orders (mcpp 2026.12.27.2).
        const auto target = openkal_target();
        const auto tmp = s::case_dir();
        s::project app(tmp / "app", {{"mcpp.toml", std::format("[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.c\"\n\n{}", no_layers)},
                                     {"src/main.c", "typedef unsigned long u;\nstruct kal_stream { u h; };\nstruct kal_stream kal_stdout(void);\n"
                                                    "long kal_stream_write(struct kal_stream, const void*, u);\nunsigned long __stack_chk_guard;\n"
                                                    "__attribute__((noreturn)) void __stack_chk_fail(void) { __builtin_trap(); }\n"
                                                    "int ok_main(void) { kal_stream_write(kal_stdout(), \"stripped\\n\", 9); return 0; }\n"}});
        auto r = app.mcpp({"pack", "--target", target, "--mode", "vendored", "--pkg-format", "dir", "--debug-symbols", (tmp / "debug").string(), "-o", (tmp / "stripped").string()});
        expect(fatal(e2e::succeeded(r))) << "pack failed\n" << s::text(r);
        const auto image = tmp / "stripped/lib" / host_arch / "app.oke";
        expect(fatal(fs::exists(image))) << "no packed image\n" << s::text(r);
        expect(!has_symbol_table(image)) << "the packed image was not stripped";
        const auto built = s::glob(app.at("target"), target + "/*/bin/app.oke");
        expect(fatal(eq(built.size(), 1uz)));
        expect(!build_id(image).empty() && eq(build_id(image), build_id(built.front()))) << "the package has another build-id than the build";
        expect(eq(build_id(tmp / "debug/app.oke.debug"), build_id(image))) << "the debug file is of another build-id";
        r = app.mcpp({"self", "env", "--target", target, "--format", "json"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        const auto okrun = s::json(r.out)["data"]["tools"]["okrun"].get<std::string>();
        const auto ran = s::run(okrun, {image.string()});
        expect(e2e::succeeded(ran) && e2e::contains(ran.out, "stripped")) << "the packed image did not run: " << s::text(ran);
        r = app.mcpp({"pack", "--target", target, "--mode", "vendored", "--no-strip", "--pkg-format", "dir", "-o", (tmp / "kept").string()});
        expect(fatal(e2e::succeeded(r))) << "pack --no-strip failed\n" << s::text(r);
        expect(has_symbol_table(tmp / "kept/lib" / host_arch / "app.oke")) << "--no-strip stripped the image";
    };

    "1204 a carried shared image is sealed against and placed beside the program"_test[s::llvm] = [] {
        // A package carries a shared image as a file its link statement names. The image's seal
        // is given it, and the program finds it beside itself: an image has no run path.
        const auto target = openkal_target();
        const auto tmp = s::case_dir();
        write_api(tmp / "api");
        auto r = s::mcpp({"build", "--target", target}, tmp / "api");
        expect(fatal(e2e::succeeded(r))) << "the shared library did not build\n" << s::text(r);
        const auto image = first(tmp / "api/target", target + "/*/bin/libapi.okso");
        expect(fatal(image.has_value())) << "no libapi.okso\n" << s::text(r);

        s::project carrier(tmp / "carrier", {{"mcpp.toml", "[package]\nname    = \"carrier\"\nversion = \"0.1.0\"\n\n[targets.carrier]\nkind = \"lib\"\n\n"
                                                           "[build]\nsources = []\n\n[runtime]\nlibraries = [\"lib/libapi.okso\"]\n"}});
        fs::create_directories(carrier.at("lib"));
        fs::copy_file(*image, carrier.at("lib/libapi.okso"));
        s::project app(tmp / "app", {{"mcpp.toml", std::format("[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.c\"\n\n"
                                                               "[dependencies]\ncarrier = {{ path = \"../carrier\" }}\n\n{}", no_layers)},
                                     {"src/main.c", api_main}});
        r = app.mcpp({"run", "--target", target});
        expect(fatal(e2e::succeeded(r))) << "the image did not link, seal or run\n" << s::text(r);
        expect(e2e::contains(s::text(r), "carried: 42")) << s::text(r);
        expect(first(app.at("target"), target + "/*/bin/libapi.okso").has_value()) << "the image was not placed beside the program";
    };

    "1205 a shared image exports the library's own functions"_test[s::llvm] = [] {
        // The platform compiles with `-fvisibility=hidden`. A library with no annotation exports
        // its definitions and its module's initialiser, without the C++ run-time's names; an
        // annotated one exports what it annotates.
        const auto target = openkal_target();
        const auto tmp = s::case_dir();
        write_mathkit(tmp / "mathkit");
        auto r = s::mcpp({"build", "--target", target}, tmp / "mathkit");
        expect(fatal(e2e::succeeded(r))) << "the library did not build\n" << s::text(r);
        const auto mathkit = first(tmp / "mathkit/target", target + "/*/bin/libmathkit-shared.okso");
        expect(fatal(mathkit.has_value())) << s::text(r);
        auto names = dynamic_symbols(*mathkit);
        expect(e2e::contains(names, "_ZN2mkW7mathkit3addEii")) << names;
        expect(e2e::contains(names, "_ZGIW7mathkit")) << names;
        expect(s::lacks(names, "_Unwind_")) << names;
        expect(s::lacks(names, " _Znwm")) << names;

        write_api(tmp / "api");
        r = s::mcpp({"build", "--target", target}, tmp / "api");
        expect(fatal(e2e::succeeded(r))) << "the annotated library did not build\n" << s::text(r);
        const auto api = first(tmp / "api/target", target + "/*/bin/libapi.okso");
        expect(fatal(api.has_value())) << s::text(r);
        names = dynamic_symbols(*api);
        expect(e2e::contains(names, "api_answer")) << names;
        expect(s::lacks(names, "api_inner")) << names;

        // A library that states its own version script, in its manifest or by its build program,
        // keeps it: the engine adds no script and makes no copies of its objects.
        const auto ver = (tmp / "scripted/names.ver").generic_string();
        const auto manifest = [&](std::string_view build) {
            return std::format("[package]\nname    = \"api\"\nversion = \"0.1.0\"\n\n[targets.api]\nkind = \"shared\"\n\n{}{}", build, no_layers);
        };
        constexpr std::string_view source = "__attribute__((visibility(\"default\"))) int api_answer(void) { return 42; }\n"
                                            "__attribute__((visibility(\"default\"))) int api_later(void) { return 43; }\n";
        constexpr std::string_view nodes = "LIBAPI_1.0 { global: api_answer; local: *; };\n"
                                           "LIBAPI_1.1 { global: api_later; } LIBAPI_1.0;\n";
        const s::project scripted(tmp / "scripted",
                                  {{"mcpp.toml", manifest(std::format("[build]\nldflags = [\"--version-script={}\"]\n\n", ver))},
                                   {"src/api.c", source},
                                   {"names.ver", nodes}});
        const s::project programmed(tmp / "programmed",
                                    {{"mcpp.toml", manifest("")},
                                     {"src/api.c", source},
                                     {"names.ver", nodes},
                                     {"build.mcpp", "import mcpp;\nimport std;\nint main() {\n"
                                                    "    mcpp::link_flag((std::string(\"--version-script=\") + std::string(mcpp::manifest_dir()) + \"/names.ver\").c_str());\n}\n"}});
        for (const auto& library : {scripted.dir(), programmed.dir()}) {
            r = s::mcpp({"build", "--target", target}, library);
            expect(fatal(e2e::succeeded(r))) << "a library with its own version script did not build\n" << s::text(r);
            const auto image = first(library / "target", target + "/*/bin/libapi.okso");
            expect(fatal(image.has_value())) << s::text(r);
            names = dynamic_symbols(*image);
            expect(e2e::contains(names, "api_answer@@LIBAPI_1.0")) << names;
            expect(e2e::contains(names, "api_later@@LIBAPI_1.1")) << names;
            expect(s::glob(library / "target", target + "/*/obj/exports/*").empty()) << "an export list was made as well";
        }
    };

    "1206 a packed shared library is linked and run as written"_test[s::llvm] = [] {
        // The shared package names its image by file, its consumer's program is given the image,
        // and nothing in the package is edited.
        const auto target = openkal_target();
        const auto tmp = s::case_dir();
        write_mathkit(tmp / "mathkit");
        auto r = s::mcpp({"pack", "mathkit-shared", "--target", target, "--pkg-format", "dir", "-o", (tmp / "shared").string()}, tmp / "mathkit");
        expect(fatal(e2e::succeeded(r))) << "pack failed\n" << s::text(r);
        const auto manifest = s::read_file(tmp / "shared/mcpp.toml");
        expect(e2e::contains(manifest, "libmathkit-shared.okso")) << manifest;
        const auto packed = tmp / "shared/lib" / (target) / "libmathkit-shared.okso";
        expect(fatal(fs::exists(packed))) << manifest;
        expect(!has_symbol_table(packed)) << "the packed image was not stripped";
        const auto built = s::glob(tmp / "mathkit/target", target + "/*/bin/libmathkit-shared.okso");
        expect(fatal(eq(built.size(), 1uz)));
        expect(eq(build_id(packed), build_id(built.front()))) << "the package has another build-id than the build";
        r = consumer(tmp / "use", tmp / "shared").mcpp({"run", "--target", target});
        expect(fatal(e2e::succeeded(r))) << "the consumer of the shared package did not build or run\n" << s::text(r);
        expect(e2e::contains(s::text(r), "mathkit: 5 7")) << s::text(r);
    };

    "1207 a shared library over another one of the build is linked by its file"_test[s::llvm] = [] {
        // The program needs `front`, which needs `api`, all three built here. The linker is not
        // asked for `-l<name>`, whose files are the names of ELF systems, nor given a run path.
        const auto target = openkal_target();
        const auto tmp = s::case_dir();
        write_api(tmp / "api");
        s::project(tmp / "front", {{"mcpp.toml", std::format("[package]\nname    = \"front\"\nversion = \"0.1.0\"\n\n[targets.front]\nkind = \"shared\"\n\n"
                                                             "[dependencies]\napi = {{ path = \"../api\" }}\n\n{}", no_layers)},
                                   {"src/front.c", "int api_answer(void);\n__attribute__((visibility(\"default\"))) int front_answer(void) { return api_answer() + 1; }\n"}});
        std::string main(api_main);
        main.replace(main.find("int api_answer(void);"), 21, "int front_answer(void);");
        main.replace(main.find("api_answer() == 42"), 18, "front_answer() == 43");
        s::project app(tmp / "app", {{"mcpp.toml", std::format("[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.c\"\n\n"
                                                               "[dependencies]\nfront = {{ path = \"../front\" }}\n\n{}", no_layers)},
                                     {"src/main.c", main}});
        const auto r = app.mcpp({"run", "--target", target});
        expect(fatal(e2e::succeeded(r))) << "the images did not link, seal or run\n" << s::text(r);
        expect(e2e::contains(s::text(r), "carried: 42")) << s::text(r);
        for (const auto* name : {"libfront.okso", "libapi.okso"})
            expect(first(app.at("target"), std::format("{}/*/bin/{}", target, name)).has_value()) << name;
    };
    "1229 a library named for an image has a source or is refused before the link"_test[s::llvm] = [] {
        // SPEC-013 §9.2 v1.24 (design 2027-01-01 §7.5, V7). A a dependency's build program names the C library's own
        // parts (`m`, `pthread`, `dl`): satisfied, no word reaches the linker, and the image runs; B a package that
        // states `[c-abi-link]` without providing the C library is refused; C a library with no source is refused
        // before the link, naming the package that states it, the target and the two ways out; D stating it only for
        // another system, or depending on the package that holds it, builds.
        const auto target = openkal_target();
        const auto tmp = s::case_dir();
        const auto dep = [&](std::string_view program) {
            return s::project(tmp / "wants", {{"mcpp.toml", "[package]\nname    = \"wants\"\nversion = \"0.2.0\"\n\n[targets.wants]\nkind = \"lib\"\n"},
                                              {"src/wants.c", "int wants_one(void) { return 1; }\n"},
                                              {"build.mcpp", std::format("import mcpp;\nint main() {{ {} }}\n", program)}});
        };
        s::project app(tmp / "app", {{"mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.c\"\n\n[dependencies]\nwants = { path = \"../wants\" }\n"},
                                     {"src/main.c", "int wants_one(void);\nint main(void) { return wants_one() == 1 ? 0 : 1; }\n"}});

        // A
        dep("mcpp::link_lib(\"m\"); mcpp::link_lib(\"pthread\"); mcpp::link_lib(\"dl\");");
        auto r = app.mcpp({"run", "--target", target});
        expect(fatal(e2e::succeeded(r))) << "A: the C library's names were not satisfied\n" << s::text(r);
        const auto graphs = s::glob(app.at("target"), ".build/*/build.ninja");
        expect(fatal(!graphs.empty())) << "A: no build.ninja";
        const auto words = s::read_file(graphs.front());
        expect(!s::has_line(words, R"( -l(m|pthread|dl)( |$))")) << "A: a satisfied name reached the linker";

        // B
        s::project(tmp / "claims", {{"mcpp.toml", "[package]\nname    = \"claims\"\nversion = \"0.1.0\"\n\n[c-abi-link]\nnames = [\"vend\"]\n"},
                                    {"src/x.c", "int x(void) { return 0; }\n"}});
        r = s::mcpp({"build"}, tmp / "claims");
        expect(r.started && r.status != 0 && e2e::contains(s::text(r), "[c-abi-link] is declared"))
            << "B: the table was taken from a package that provides no C library\n" << s::text(r);

        // C
        dep("mcpp::link_lib(\"X11\");");
        app.remove("target");
        r = app.mcpp({"build", "--target", target});
        expect(fatal(r.started && r.status != 0)) << "C: a library with no source was not refused\n" << s::text(r);
        expect(e2e::contains(s::text(r), "`-lX11`, stated by wants@0.2.0, has no source in the link of " + target)) << s::text(r);
        expect(e2e::contains(s::text(r), "Depend on a package that provides it")) << s::text(r);
        expect(e2e::contains(s::text(r), "[target.'cfg(not(os = \"openkal\"))'.build]")) << s::text(r);
        expect(s::lacks(s::text(r), "unable to find library")) << "C: the linker was reached\n" << s::text(r);

        // D
        app.write("../wants/build.mcpp", "import mcpp;\nimport std;\nint main() { if (!std::string_view(mcpp::target()).ends_with(\"-openkal\")) mcpp::link_lib(\"X11\"); }\n");
        r = app.mcpp({"run", "--target", target});
        expect(e2e::succeeded(r)) << "D: a name stated only elsewhere was refused\n" << s::text(r);
        s::project(tmp / "x11", {{"mcpp.toml", "[package]\nname    = \"x11\"\nversion = \"0.1.0\"\n\n[targets.X11]\nkind = \"lib\"\n"},
                                 {"src/x11.c", "int x11_open(void) { return 0; }\n"}});
        dep("mcpp::link_lib(\"X11\");");
        app.write("mcpp.toml", app.read("mcpp.toml") + "x11 = { path = \"../x11\" }\n");
        app.remove("target");
        r = app.mcpp({"run", "--target", target});
        expect(e2e::succeeded(r)) << "D: the graph's library did not satisfy the name\n" << s::text(r);
    };
}};

}  // namespace
