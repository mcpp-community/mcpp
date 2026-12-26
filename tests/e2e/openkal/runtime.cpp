// The run-time that a target's base package supplies built (SPEC-002 §2.5; design 2026-12-25,
// section 8, K7 to K11): `sysroot` names a package that is read as any supplier of the graph, its
// `[[runtime.artifacts]]` state the static and the shared form, and the contract of an image's role
// chooses between them. The run-time here is a small one of the test's own: `tiny_next` counts the
// calls a process made of it, so a program and a library that share it count together, and two
// images that each hold it count apart.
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

std::optional<fs::path> first(const fs::path& root, std::string_view pattern) {
    auto found = s::glob(root, pattern);
    if (found.empty()) return std::nullopt;
    return found.front();
}

std::string why_reason(const s::project& p, std::string_view target) {
    const auto r = p.mcpp({"why", "toolchain", "--target", std::string(target), "--format", "json"});
    const auto doc = s::json(r.out);
    if (!doc.is_object() || !doc.contains("data") || !doc["data"].is_object()) return {};
    const auto& data = doc["data"];
    return data.contains("reason") && data["reason"].is_string() ? data["reason"].get<std::string>() : std::string();
}

// The base supplies the C library alone; no package is to supply the others.
constexpr std::string_view other_layers = "[target.'cfg(platform = \"openkal\")'.layers]\n\"c++-abi\"        = false\ncompiler-runtime = false\n";

// The base package at `dir`: its two forms, built here as an archive and a shared library of one
// source, and the part each image holds itself (`tiny_image`). `more` is added to the source, and
// `shared_only` to the shared form's alone. The archive's definitions are hidden, as a run-time's are
// so that no image holding it exports them.
void write_base(const fs::path& dir, std::string_view target, bool shared, std::string_view more = {},
                std::string_view shared_only = {}) {
    constexpr std::string_view none = "[target.'cfg(platform = \"openkal\")'.layers]\nc-abi            = false\n\"c++-abi\"        = false\ncompiler-runtime = false\n";
    const auto runtime = std::string("static int calls;\n__attribute__((visibility(\"default\"))) int tiny_next(void) { return ++calls; }\n"
                                     "__attribute__((visibility(\"default\"))) int tiny_unused(void) { return 9; }\n") + std::string(more);
    const auto build = [&](const fs::path& at, std::string_view name, std::string_view kind, std::string_view source,
                           std::string_view product) {
        s::project p(at, {{"mcpp.toml", std::format("[package]\nname    = \"{0}\"\nversion = \"0.1.0\"\n\n[targets.{0}]\nkind = \"{1}\"\n\n{2}", name, kind, none)},
                          {std::format("src/{}.c", name), std::string(source)}});
        const auto r = p.mcpp({"build", "--target", std::string(target)});
        if (e2e::contains(s::text(r), "which is neither a name openkal declares"))
            skip("the platform's okld does not take the loader's `oki_` names yet");
        expect(fatal(e2e::succeeded(r))) << name << " did not build\n" << s::text(r);
        const auto file = first(p.at("target"), std::format("{}/*/bin/{}", target, product));
        expect(fatal(file.has_value())) << "no " << product << "\n" << s::text(r);
        fs::create_directories(dir / "lib");
        fs::copy_file(*file, dir / "lib" / product, fs::copy_options::overwrite_existing);
    };
    const auto from = dir.parent_path() / (dir.filename().string() + "-from");
    build(from / "static", "tiny", "lib", std::regex_replace(runtime, std::regex("\"default\""), "\"hidden\""), "libtiny.a");
    build(from / "image", "tiny_image", "lib", "int tiny_image(void) { return 7; }\n", "libtiny_image.a");
    if (shared) build(from / "shared", "tiny-1", "shared", runtime + std::string(shared_only), "libtiny-1.okso");
    const auto artifact = [&](std::string_view role, std::string_view file) {
        return std::format("  {{ abi = \"{}\", role = \"{}\", path = \"lib/{}\", provenance = \"tinyrt\" }},\n", target, role, file);
    };
    s::project(dir, {{"mcpp.toml", std::format("[package]\nname     = \"tinyrt-dev\"\nversion  = \"1.0.0\"\nprovides = [\"mcpp:c-abi=tiny\"]\n\n"
                                               "[build]\nsources      = []\ninclude_dirs = [\"include\"]\n\n[runtime]\nartifacts = [\n{}{}]\n",
                                               artifact("static-library", "libtiny.a"),
                                               shared ? artifact("shared-library", "libtiny-1.okso") + artifact("nonshared-library", "libtiny_image.a") : std::string())},
                     {"include/tiny.h", "int tiny_next(void);\nint tiny_image(void);\n"}});
}

// Counts once itself, then asks the library, and writes both: "1 2" where the two share the
// run-time, "1 1" where each holds its own.
constexpr std::string_view counting_main = R"(#include <tiny.h>
typedef unsigned long u;
struct kal_stream { u h; };
struct kal_stream kal_stdout(void);
long kal_stream_write(struct kal_stream, const void*, u);
unsigned long __stack_chk_guard;
__attribute__((noreturn)) void __stack_chk_fail(void) { __builtin_trap(); }
int library_next(void);
int ok_main(void) {
    char line[] = "counted: 0 0\n";
    line[9]  += tiny_next();
    line[11] += library_next();
    kal_stream_write(kal_stdout(), line, 13);
    return 0;
}
)";

s::project library(const fs::path& dir) {
    return s::project(dir, {{"mcpp.toml", std::format("[package]\nname    = \"counter\"\nversion = \"0.1.0\"\n\n[targets.counter]\nkind = \"shared\"\n\n{}", other_layers)},
                            {"src/counter.c", "#include <tiny.h>\n__attribute__((visibility(\"default\"))) int library_next(void) { return tiny_next(); }\n"}});
}

// The platform of the target as a package of the test's own at `dir`: a copy of the one this engine uses.
s::project copy_platform(const fs::path& dir, const s::project& asked, std::string_view target) {
    const auto env = asked.mcpp({"self", "env", "--target", std::string(target), "--format", "json"});
    expect(fatal(e2e::succeeded(env))) << s::text(env);
    const auto version = s::json(env.out)["data"]["platform"]["version"].get<std::string>();
    const auto found = s::glob(s::shared_home() / "xpkgs/mcpplibs-x-openkal-platform" / version, "*/mcpp.toml");
    expect(fatal(found.size() == 1)) << "the platform " << version << " is not in the home";
    fs::copy(found.front().parent_path(), dir, fs::copy_options::recursive);
    return s::project(dir, {});
}

// The same, which states the test's program as the maker of a library's interface.
void write_platform(const fs::path& dir, const s::project& asked, std::string_view target) {
    const auto platform = copy_platform(dir, asked, target);
    auto manifest = std::regex_replace(platform.read("mcpp.toml"), std::regex("\ninterface +=[^\n]*"), "");
    const auto add = [&](std::string_view table, std::string_view line) {
        const auto at = manifest.find(table);
        expect(fatal(at != std::string::npos)) << "the platform has no " << table;
        manifest.insert(at + table.size(), line);
    };
    add("\n[platform]\n", "interface = [\"interface-maker\", \"{request}\"]\n");
    add("\n[platform.tools]\n", "interface-maker = { path = \"../interface-maker\" }\n");
    platform.write("mcpp.toml", manifest);
}

std::string app_manifest(std::string_view base, std::string_view more) {
    return std::format("[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.c\"\n\n"
                       "[target.'cfg(os = \"openkal\")']\nsysroot = {}\n\n{}{}", base, more, other_layers);
}

constexpr std::string_view counter_edge = "[dependencies]\ncounter = { path = \"../counter\" }\n\n";

// The program a platform names to make a library's interface (SPEC-014 §6.1), in small: what a program of a
// system compiles asks the library that loads images (`carrier`) which of them it was given, and the library's
// side at the boundary is one function over the library's own.
constexpr std::string_view interface_maker = R"x(#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
namespace fs = std::filesystem;
static std::string stated(const std::string& request, const std::string& key) {
    const auto at = request.find('"', request.find(':', request.find('"' + key + '"'))) + 1;
    return request.substr(at, request.find('"', at) - at);
}
static void write(const fs::path& file, const std::string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file) << text;
}
int main(int, char** argv) {
    std::ifstream in(argv[1]);
    const std::string request{std::istreambuf_iterator<char>(in), {}};
    const fs::path out = stated(request, "out");
    write(out / "counter.h", "int library_images(void);\n");
    write(out / "src/counter.c", "#include \"counter.h\"\n#include <carrier.h>\nint library_images(void) {\n"
                                 "    return 100 * carrier_has(\"libcounter-c.okso\") + 10 * carrier_has(\"libcounter.okso\") + carrier_has(\"libtiny-1.okso\");\n}\n");
    write(out / "library/side.c", "#include <counter.h>\n__attribute__((visibility(\"default\"))) int side_next(void) { return library_next(); }\n");
    write(stated(request, "result"), R"({"kind": "mcpp.interface-result", "version": 1, "include_dirs": ["."], "sources": ["src/counter.c"],
  "carrier": {"name": "carrier", "version": "^1.0.0", "features": ["carried"]}, "library": {"name": "counter-c", "sources": ["library/side.c"]},
  "systems": ["linux", "macos", "windows"], "missing": [{"name": "library_file", "at": "counter.h:9", "why": "a file", "systems": ["windows"]}]})");
}
)x";
constexpr std::string_view carrier = R"(#include "carrier.h"
#include <string.h>
extern const unsigned char mcpp_carried_files[];
int carrier_has(const char* name) {
    unsigned count;
    unsigned long long at;
    memcpy(&count, mcpp_carried_files + 4, 4);
    for (unsigned i = 0; i < count; ++i) {
        memcpy(&at, mcpp_carried_files + 8 + 24 * i, 8);
        if (strcmp((const char*)mcpp_carried_files + at, name) == 0) return 1;
    }
    return 0;
}
)";

// Sixteen cases that build over the platform: nine took 20 minutes of a four-processor runner whose cache held nothing
// of the platform (2026-12-26). Once their times are known the group is run in parts.
E2E runtimes{"runtimes", s::home_fixture, timeout{std::chrono::minutes{50}}, [] {
    "1208 an image takes the form of the run-time its contract names"_test[s::llvm] = [] {
        const auto target = openkal_target();
        const auto tmp = s::case_dir();
        write_base(tmp / "tinyrt", target, true);
        library(tmp / "counter");
        s::project app(tmp / "app", {{"src/main.c", counting_main}});
        const auto image = [&](std::string_view name) { return first(app.at("target"), std::format("{}/*/bin/{}", target, name)); };

        // A program that loads no shared library holds the run-time itself.
        s::project alone(tmp / "alone", {{"mcpp.toml", app_manifest("{ path = \"../tinyrt\" }", "")},
                                         {"src/main.c", std::string(counting_main).replace(counting_main.find("int library_next(void);"), 23,
                                                                                           "static int library_next(void) { return tiny_next(); }")}});
        auto r = alone.mcpp({"run", "--target", target});
        expect(fatal(e2e::succeeded(r))) << "the program over the static form did not build or run\n" << s::text(r);
        expect(e2e::contains(s::text(r), "counted: 1 2")) << s::text(r);
        expect(e2e::contains(s::text(r), "tinyrt-dev@1.0.0")) << "the report does not name the supplier\n" << s::text(r);
        const auto held = first(alone.at("target"), target + "/*/bin/app.oke");
        expect(fatal(held.has_value())) << s::text(r);
        expect(s::read_header(*held).needed.empty()) << "the self-contained program needs an image";

        // One that loads a shared library uses the process's, as the library does, and the
        // run-time is placed beside them.
        app.write("mcpp.toml", app_manifest("{ path = \"../tinyrt\" }", counter_edge));
        r = app.mcpp({"run", "--target", target});
        expect(fatal(e2e::succeeded(r))) << "the program over the shared form did not build or run\n" << s::text(r);
        expect(e2e::contains(s::text(r), "counted: 1 2")) << "the program and the library do not share the run-time\n" << s::text(r);
        for (const auto* name : {"app.oke", "libcounter.okso"}) {
            const auto file = image(name);
            expect(fatal(file.has_value())) << name << "\n" << s::text(r);
            expect(std::ranges::contains(s::read_header(*file).needed, "libtiny-1.okso")) << name << " does not name the run-time";
        }
        expect(image("libtiny-1.okso").has_value()) << "the run-time was not placed beside the program";

        // Stated self-contained over a library that shares the process's: two run-times, refused.
        app.write("mcpp.toml", app_manifest("{ path = \"../tinyrt\" }", std::format("[build]\ncxx_runtime = {{ default = \"self-contained\", shared = \"toolchain-coupled\" }}\n\n{}", counter_edge)));
        r = app.mcpp({"build", "--target", target});
        expect(fatal(!r)) << "a program with a run-time of its own over a library that shares one was not refused\n" << s::text(r);
        expect(why_reason(app, target) == "program-cxx-runtime-split") << s::text(r);

        // The private copy of each is a statement, and then they count apart.
        app.write("mcpp.toml", app_manifest("{ path = \"../tinyrt\" }", std::format("[build]\ncxx_runtime = {{ shared = \"self-contained\" }}\n\n{}", counter_edge)));
        r = app.mcpp({"run", "--target", target});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(e2e::contains(s::text(r), "counted: 1 1")) << "the stated private copies are one\n" << s::text(r);
    };

    "1213 a package carries the run-time reduced to the names its images import"_test[s::llvm] = [] {
        // SPEC-014 §1.2: `system` carries none; `vendored` and `self-contained` carry one, linked
        // again from the static form with the imported names. §4.5: the package states the runner its
        // images need, and the run-time it leaves to the machine is asked as well.
        const auto target = openkal_target();
        const auto tmp = s::case_dir();
        // A name of openkal 0.27 that nothing of the program uses.
        write_base(tmp / "tinyrt", target, true, "int kal_close(unsigned long);\n__attribute__((visibility(\"default\"))) int tiny_close(void) { return kal_close(99); }\n");
        library(tmp / "counter");
        s::project app(tmp / "app", {{"src/main.c", counting_main}});
        app.write("mcpp.toml", app_manifest("{ path = \"../tinyrt\" }", counter_edge));
        const auto pack = [&](std::string_view mode, std::string_view out) {
            const auto r = app.mcpp({"pack", "--target", target, "--mode", std::string(mode), "--pkg-format", "dir", "-o", std::string(out)});
            expect(fatal(e2e::succeeded(r))) << "pack --mode " << mode << "\n" << s::text(r);
            return app.at(std::format("target/dist/{}/lib/{}", out, host_arch));
        };
        const auto runner = [&](std::string_view out) {
            const auto launch = s::json(app.read(std::format("target/dist/{}/mcpp-package.json", out)))["launch"];
            return launch.contains("needs") ? launch["needs"].get<std::string>() : std::string();
        };
        const auto none = pack("system", "system");
        expect(fatal(fs::is_regular_file(none / "app.oke"))) << none.string();
        expect(!fs::exists(none / "libtiny-1.okso")) << "`--mode system` carries the run-time";
        const auto names = [](const fs::path& dir) { return s::elf_symbols(dir / "libtiny-1.okso", ".dynsym", true); };
        const auto reduced = pack("vendored", "vendored");
        expect(std::ranges::contains(names(reduced), std::string("tiny_next"))) << "the imported name is absent";
        expect(!std::ranges::contains(names(reduced), std::string("tiny_unused"))) << "a name nothing imports is carried";
        expect(runner("system").starts_with("xim:okrun@>=")) << runner("system");
        expect(ne(runner("system"), runner("vendored"))) << "the machine's run-time was not asked which runner it needs";
        pack("self-contained", "carried");
        const auto ran = s::run(app.at("target/dist/carried/bin/app"), {});
        expect(fatal(e2e::succeeded(ran))) << "the package did not run\n" << s::text(ran);
        expect(e2e::contains(s::text(ran), "counted: 1 2")) << s::text(ran);
    };
    "1216 a package whose image opens another carries the whole run-time"_test[s::llvm] = [] {
        // SPEC-014 §1.2: what an opened image needs is not known when the package is made.
        const auto target = openkal_target();
        const auto tmp = s::case_dir();
        write_base(tmp / "tinyrt", target, true);
        auto counter = library(tmp / "counter");
        counter.write("src/counter.c", "#include <tiny.h>\nlong oki_open(const char*, int);\n"
                                       "__attribute__((visibility(\"default\"))) void* library_open(void) { return (void*)oki_open; }\n"
                                       "__attribute__((visibility(\"default\"))) int library_next(void) { return tiny_next(); }\n");
        s::project app(tmp / "app", {{"src/main.c", counting_main}});
        app.write("mcpp.toml", app_manifest("{ path = \"../tinyrt\" }", counter_edge));
        const auto r = app.mcpp({"pack", "--target", target, "--mode", "vendored", "--pkg-format", "dir", "-o", "opening"});
        if (e2e::contains(s::text(r), "imports 'oki_open', which is neither a name openkal declares"))
            skip("the platform's okld does not take the loader's `oki_` names yet");
        expect(fatal(e2e::succeeded(r))) << "pack\n" << s::text(r);
        const auto names = s::elf_symbols(app.at(std::format("target/dist/opening/lib/{}/libtiny-1.okso", host_arch)), ".dynsym", true);
        expect(std::ranges::contains(names, std::string("tiny_unused"))) << "a package that opens images carries part of the run-time";
    };
    "1217 a program that opens images through its run-time carries the whole one"_test[s::llvm] = [] {
        // A C program opens a plugin with `dlopen`, and it is the run-time that asks the loader: the
        // reduced image itself then imports the loader's name, where something the program uses can.
        const auto target = openkal_target();
        const auto tmp = s::case_dir();
        write_base(tmp / "tinyrt", target, true,
                   "long oki_open(const char*, int);\n"
                   "__attribute__((visibility(\"default\"))) long tiny_load(const char* n) { return oki_open(n, 0); }\n");
        const auto carried = [&](std::string_view name, std::string_view library) {
            auto counter = ::library(tmp / name / "counter");
            counter.write("src/counter.c", library);
            s::project app(tmp / name / "app", {{"src/main.c", counting_main}});
            app.write("mcpp.toml", app_manifest("{ path = \"../../tinyrt\" }", counter_edge));
            const auto r = app.mcpp({"pack", "--target", target, "--mode", "vendored", "--pkg-format", "dir", "-o", "out"});
            expect(fatal(e2e::succeeded(r))) << "pack\n" << s::text(r);
            return s::elf_symbols(app.at(std::format("target/dist/out/lib/{}/libtiny-1.okso", host_arch)), ".dynsym", true);
        };
        const auto opening = carried("opening", "#include <tiny.h>\nlong tiny_load(const char*);\n"
            "__attribute__((visibility(\"default\"))) long library_open(const char* n) { return tiny_load(n); }\n"
            "__attribute__((visibility(\"default\"))) int library_next(void) { return tiny_next(); }\n");
        expect(std::ranges::contains(opening, std::string("tiny_unused"))) << "a program that can open images carries part of the run-time";
        const auto plain = carried("plain", "#include <tiny.h>\n__attribute__((visibility(\"default\"))) int library_next(void) { return tiny_next(); }\n");
        expect(!std::ranges::contains(plain, std::string("tiny_unused"))) << "a program that opens nothing carries the whole run-time";
    };
    "1218 a name the program replaces stays the program's in the reduced run-time"_test[s::llvm] = [] {
        // The run-time exports a name it calls itself, as it does its allocation functions; a program
        // that defines it replaces it, also in the run-time that is linked again for the package.
        const auto target = openkal_target();
        const auto tmp = s::case_dir();
        write_base(tmp / "tinyrt", target, true,
                   "__attribute__((weak, noinline, visibility(\"default\"))) int tiny_value(void) { return 1; }\n"
                   "__attribute__((visibility(\"default\"))) int tiny_ask(void) { return tiny_value(); }\n");
        library(tmp / "counter");
        auto main = std::string(counting_main);
        main.replace(main.find("    line[9]  += tiny_next();\n    line[11] += library_next();\n"), 61,
                     "    library_next();\n    line[9]  += tiny_ask();\n    line[11] += tiny_value();\n");
        main.insert(main.find("int library_next(void);"),
                    "int tiny_ask(void);\n__attribute__((visibility(\"default\"))) int tiny_value(void) { return 2; }\n");
        s::project app(tmp / "app", {{"src/main.c", main}});
        app.write("mcpp.toml", app_manifest("{ path = \"../tinyrt\" }", counter_edge));
        // The built run-time first: a loader that lets no program replace a name of an image shows it
        // here, and there is nothing for the package to keep.
        const auto built = app.mcpp({"run", "--target", target});
        expect(fatal(e2e::succeeded(built))) << "run\n" << s::text(built);
        if (e2e::contains(s::text(built), "counted: 1 2")) skip("the platform's loader does not let a program replace a name of an image");
        expect(fatal(e2e::contains(s::text(built), "counted: 2 2"))) << s::text(built);
        const auto r = app.mcpp({"pack", "--target", target, "--mode", "self-contained", "--pkg-format", "dir", "-o", "out"});
        expect(fatal(e2e::succeeded(r))) << "pack\n" << s::text(r);
        const auto ran = s::run(app.at("target/dist/out/bin/app"), {});
        expect(fatal(e2e::succeeded(ran))) << "the package did not run\n" << s::text(ran);
        expect(e2e::contains(s::text(ran), "counted: 2 2")) << "the run-time called its own, not the program's\n" << s::text(ran);
    };
    "1219 a run-time whose static form cannot give a name is carried whole, and pack says so"_test[s::llvm] = [] {
        const auto target = openkal_target();
        const auto tmp = s::case_dir();
        write_base(tmp / "tinyrt", target, true, {},
                   "__attribute__((visibility(\"default\"))) int tiny_only(void) { return 3; }\n");
        library(tmp / "counter");
        auto main = std::string(counting_main);
        main.insert(main.find("int library_next(void);"), "int tiny_only(void);\n");
        main.insert(main.find("    kal_stream_write(kal_stdout()"), "    tiny_only();\n");
        s::project app(tmp / "app", {{"src/main.c", main}});
        app.write("mcpp.toml", app_manifest("{ path = \"../tinyrt\" }", counter_edge));
        const auto r = app.mcpp({"pack", "--target", target, "--mode", "vendored", "--pkg-format", "dir", "-o", "out"});
        expect(fatal(e2e::succeeded(r))) << "pack\n" << s::text(r);
        expect(e2e::contains(s::text(r), "is carried whole")) << s::text(r);
        const auto names = s::elf_symbols(app.at(std::format("target/dist/out/lib/{}/libtiny-1.okso", host_arch)), ".dynsym", true);
        expect(std::ranges::contains(names, std::string("tiny_unused"))) << "the run-time carried is not the built one";
    };
    "1220 a library package's range on the run-time is read by the name its shared form has"_test[s::llvm] = [] {
        // SPEC-014 §4.9: the name of the range is the stem of the file the base package states, whatever
        // that package is, and the version the package's.
        const auto target = openkal_target();
        const auto tmp = s::case_dir();
        write_base(tmp / "tinyrt", target, true);
        auto counter = library(tmp / "counter");
        counter.write("mcpp.toml", counter.read("mcpp.toml") + "\n[target.'cfg(os = \"openkal\")']\nsysroot = { path = \"../tinyrt\" }\n");
        const auto packed = counter.mcpp({"pack", "--target", target, "--pkg-format", "dir", "-o", (tmp / "counter-pkg").string()});
        expect(fatal(e2e::succeeded(packed))) << "pack\n" << s::text(packed);
        const s::project package(tmp / "counter-pkg", {});
        const auto written = package.read("mcpp.toml");
        const auto restated = [&](std::string_view range) {
            auto text = std::regex_replace(written, std::regex("\nrequires *=[^\n]*"), "");
            const auto leg = text.find("[distribution.legs.");
            expect(fatal(leg != std::string::npos)) << text;
            text.insert(text.find('\n', leg) + 1, std::format("requires = [\"{}\"]\n", range));
            package.write("mcpp.toml", text);
        };
        s::project app(tmp / "app", {{"src/main.c", counting_main}});
        app.write("mcpp.toml", app_manifest("{ path = \"../tinyrt\" }", "[dependencies]\ncounter = { path = \"../counter-pkg\" }\n\n"));
        restated("libtiny-1 >=1.0");
        auto r = app.mcpp({"run", "--target", target});
        expect(fatal(e2e::succeeded(r))) << "a range the run-time meets was refused\n" << s::text(r);
        restated("libtiny-1 >=99");
        app.remove("target");
        r = app.mcpp({"build", "--target", target});
        expect(!e2e::succeeded(r) && e2e::contains(s::text(r), "needs >=99, this build has 1.0.0")) << s::text(r);
    };
    "1209 a form the run-time does not have is refused where it is stated"_test[s::llvm] = [] {
        // The base states the static form alone. A program of its own needs no more; a statement
        // that asks for the shared form, and a dependency's shared library beside a program,
        // cannot be met by two copies, and are refused before compiling.
        const auto target = openkal_target();
        const auto tmp = s::case_dir();
        write_base(tmp / "tinyrt", target, false);
        library(tmp / "counter");
        s::project app(tmp / "app", {{"src/main.c", counting_main}});

        app.write("mcpp.toml", app_manifest("{ path = \"../tinyrt\" }", "[build]\ncxx_runtime = \"toolchain-coupled\"\n\n"));
        auto r = app.mcpp({"build", "--target", target});
        expect(fatal(!r)) << "a form the run-time does not have was not refused\n" << s::text(r);
        expect(e2e::contains(s::text(r), "'tinyrt-dev@1.0.0' states no shared library for this target")) << s::text(r);
        expect(why_reason(app, target) == "runtime-form-absent") << why_reason(app, target);

        app.write("mcpp.toml", app_manifest("{ path = \"../tinyrt\" }", counter_edge));
        r = app.mcpp({"build", "--target", target});
        expect(fatal(!r)) << "two run-times in one process were not refused\n" << s::text(r);
        expect(e2e::contains(s::text(r), "'tinyrt-dev@1.0.0' has the run-time of")) << s::text(r);
        expect(e2e::contains(s::text(r), "cxx_runtime = { shared = \"self-contained\" }")) << s::text(r);
        expect(why_reason(app, target) == "shared-library-cxx-runtime") << why_reason(app, target);

        app.write("mcpp.toml", app_manifest("{ path = \"../tinyrt\" }", std::format("[build]\ncxx_runtime = {{ shared = \"self-contained\" }}\n\n{}", counter_edge)));
        r = app.mcpp({"run", "--target", target});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(e2e::contains(s::text(r), "counted: 1 1")) << s::text(r);
    };

    "1210 a layer has one supplier beside a base package"_test[s::llvm] = [] {
        // `sysroot = "source"` takes no base, and the layers are the platform's or the project's.
        // A base the project names and a layer the project states otherwise are two suppliers of
        // it, and are refused by both names.
        const auto target = openkal_target();
        const auto tmp = s::case_dir();
        write_base(tmp / "tinyrt", target, true);
        constexpr std::string_view no_c_library = "[target.'cfg(platform = \"openkal\")'.layers]\nc-abi            = false\n\"c++-abi\"        = false\ncompiler-runtime = false\n";
        s::project app(tmp / "app", {{"src/main.c", "int ok_main(void) { return 0; }\nunsigned long __stack_chk_guard;\n__attribute__((noreturn)) void __stack_chk_fail(void) { __builtin_trap(); }\n"}});
        const auto stated = [&](std::string_view base) {
            app.write("mcpp.toml", std::format("[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.c\"\n\n"
                                               "[target.'cfg(os = \"openkal\")']\nsysroot = {}\n\n{}", base, no_c_library));
            return app.mcpp({"build", "--target", target});
        };
        auto r = stated("\"source\"");
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(s::lacks(s::text(r), "tinyrt-dev")) << s::text(r);
        r = stated("{ path = \"../tinyrt\" }");
        expect(fatal(!r)) << "two suppliers of the C library were not refused\n" << s::text(r);
        expect(e2e::contains(s::text(r), "c-abi is supplied twice: by 'tinyrt-dev@1.0.0'")) << s::text(r);
        expect(why_reason(app, target) == "target-base") << why_reason(app, target);
        // The command line's statement is the first of the four tiers.
        app.write("mcpp.toml", app_manifest("\"source\"", ""));
        app.write("src/main.c", std::string(counting_main).replace(counting_main.find("int library_next(void);"), 23,
                                                                   "static int library_next(void) { return tiny_next(); }"));
        r = app.mcpp({"run", "--target", target, "--sysroot", "path:" + (tmp / "tinyrt").generic_string()});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(e2e::contains(s::text(r), "counted: 1 2")) << s::text(r);
    };

    "1211 a test of a subdirectory finds the images it needs beside it"_test[s::llvm] = [] {
        // A test of `tests/deep/` is written to `bin/deep/`. An image has no run path, so the
        // library of the build and the run-time are placed there too.
        const auto target = openkal_target();
        const auto tmp = s::case_dir();
        write_base(tmp / "tinyrt", target, true);
        library(tmp / "counter");
        std::string test(counting_main);
        test.replace(test.find("    return 0;"), 13, "    return line[9] == '1' && line[11] == '2' ? 0 : 1;");
        s::project app(tmp / "app", {{"mcpp.toml", app_manifest("{ path = \"../tinyrt\" }", std::format("[test]\ndiscover = [\"tests/**/*.c\"]\n\n{}", counter_edge))},
                                     {"src/main.c", counting_main},
                                     {"tests/deep/counts.c", test}});
        const auto r = app.mcpp({"test", "--target", target});
        expect(fatal(e2e::succeeded(r))) << "the test did not find its images\n" << s::text(r);
        for (const auto* name : {"libcounter.okso", "libtiny-1.okso"})
            expect(!s::glob(app.at("target"), std::format("{}/*/bin/deep/{}", target, name)).empty()) << name;
    };

    "1212 a program carried from a dependency is given the target's layers"_test[s::llvm] = [] {
        // `artifacts` takes the program of a dependency whose manifest names no C library: the
        // platform supplies it to the project. The program is linked with it as the project's is.
        const auto target = openkal_target();
        const auto tmp = s::case_dir();
        write_base(tmp / "tinyrt", target, true);
        const std::string tool_main = std::string(counting_main).replace(counting_main.find("int library_next(void);"), 23,
                                                                         "static int library_next(void) { return tiny_next(); }");
        s::project(tmp / "tool", {{"mcpp.toml", "[package]\nname    = \"tool\"\nversion = \"0.1.0\"\n\n[targets.counts]\nkind = \"bin\"\nmain = \"src/main.c\"\n"},
                                  {"src/main.c", tool_main}});
        s::project app(tmp / "app", {{"mcpp.toml", app_manifest("{ path = \"../tinyrt\" }", "[dependencies]\ntool = { path = \"../tool\", artifacts = [\"counts\"] }\n\n")},
                                     {"src/main.c", tool_main}});
        auto r = app.mcpp({"build", "--target", target});
        expect(fatal(e2e::succeeded(r))) << "the carried program did not link\n" << s::text(r);
        const auto tool = first(app.at("target"), target + "/*/bin/counts.oke");
        expect(fatal(tool.has_value())) << s::text(r);
        r = app.mcpp({"self", "env", "--target", target, "--format", "json"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        const auto ran = s::run(s::json(r.out)["data"]["tools"]["okrun"].get<std::string>(), {tool->string()});
        expect(e2e::succeeded(ran) && e2e::contains(ran.out, "counted: 1 2")) << "the carried program did not run: " << s::text(ran);
    };

    "1214 a library packed for images carries the interface its platform makes, and a program of this system uses it"_test[s::llvm] = [] {
        // The program that makes the interface is built when a library is packed, and for no other build. The
        // package has both forms without asking for them, the library's side at the boundary beside the shared
        // one, and a program of this system that depends on it carries the three images.
        const auto target = openkal_target();
        const auto tmp = s::case_dir();
        write_base(tmp / "tinyrt", target, true);
        s::project(tmp / "interface-maker", {{"mcpp.toml", "[package]\nname    = \"interface-maker\"\nversion = \"0.1.0\"\n\n[targets.interface-maker]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"},
                                             {"src/main.cpp", interface_maker}});
        constexpr std::string_view base = "[target.'cfg(os = \"openkal\")']\nsysroot = { path = \"../tinyrt\" }\n";
        write_platform(tmp / "platform", s::project(tmp / "tinyrt-from/image", {}), target);
        s::project lib(tmp / "counter", {{"mcpp.toml", std::format("[package]\nname    = \"counter\"\nversion = \"1.0.0\"\n\n[build]\ninclude_dirs = [\"include\"]\n\n[targets.counter]\nkind = \"lib\"\n\n"
                                                                   "{}platform = {{ path = \"../platform\" }}\n\n{}", base, other_layers)},
                                         {"include/counter.h", "int library_next(void);\n"},
                                         {"src/counter.c", "#include <counter.h>\n#include <tiny.h>\n__attribute__((visibility(\"default\"))) int library_next(void) { return tiny_next(); }\n"}});
        auto r = lib.mcpp({"build", "--target", target});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(s::lacks(s::text(r), "interface-maker")) << "a build that packs no library built the program of the interface\n" << s::text(r);

        r = lib.mcpp({"pack", "counter", "--target", target, "--pkg-format", "dir", "-o", (tmp / "package").string()});
        expect(fatal(e2e::succeeded(r))) << "the pack failed\n" << s::text(r);
        expect(e2e::contains(s::text(r), "not used on windows: it lacks library_file: a file")) << s::text(r);
        const auto leg = tmp / "package/lib" / target;
        expect(fs::is_regular_file(leg / "libcounter.a")) << s::text(r);
        for (const auto* image : {"libcounter.okso", "libcounter-c.okso"}) expect(fatal(fs::is_regular_file(leg / "shared" / image))) << image << "\n" << s::text(r);
        expect(std::ranges::contains(s::read_header(leg / "shared/libcounter-c.okso").needed, "libcounter.okso")) << "the library's side does not use the library";
        const auto manifest = s::project(tmp / "package", {}).read("mcpp.toml");
        for (const auto* stated : {"images       = [\"shared/libcounter-c.okso\", \"shared/libcounter.okso\"]", "complete_on  = [\"linux\", \"macos\"]", "sources      = [\"interface-c/src/counter.c\"]"})
            expect(e2e::contains(manifest, stated)) << stated << "\n" << manifest;
        expect(!fs::exists(tmp / "package/interface-c/library")) << "the source of the library's side was published";

        s::project(tmp / "carrier", {{"mcpp.toml", "[package]\nname    = \"carrier\"\nversion = \"1.0.0\"\n\n[build]\ninclude_dirs = [\"include\"]\n\n[features]\ncarried = {}\n"},
                                     {"include/carrier.h", "int carrier_has(const char* name);\n"},
                                     {"src/carrier.c", carrier}});
        s::project app(tmp / "app", {{"mcpp.toml", std::format("[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.c\"\n\n[dependencies]\ncounter = {{ path = \"../package\" }}\ncarrier = {{ path = \"../carrier\", override = true }}\n\n{}", base)},
                                     {"src/main.c", "#include <counter.h>\n#include <stdio.h>\nint main(void) { return printf(\"images: %d\\n\", library_images()) < 0; }\n"}});
        r = app.mcpp({"run"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(e2e::contains(r.out, "images: 111")) << s::text(r);
    };

    "1221 a packed library takes the libraries its package names as such, and one the project states shared holds all"_test[s::llvm] = [] {
        // SPEC-014 §1.4. A process holds one of each library whose package a consumer's graph has; a dependency that
        // the package cannot name is in the library, and all of them are in a library used outside a graph.
        const auto target = openkal_target();
        const auto tmp = s::case_dir();
        write_base(tmp / "tinyrt", target, true);
        s::project(tmp / "interface-maker", {{"mcpp.toml", "[package]\nname    = \"interface-maker\"\nversion = \"0.1.0\"\n\n[targets.interface-maker]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"},
                                             {"src/main.cpp", "int main() { return 1; }\n"}});
        write_platform(tmp / "platform", s::project(tmp / "tinyrt-from/image", {}), target);
        for (const std::string name : {"named", "held"})
            s::project(tmp / name, {{"mcpp.toml", std::format("[package]\nname    = \"{0}\"\nversion = \"1.0.0\"\n\n[targets.{0}]\nkind = \"lib\"\n", name)},
                                    {"src/" + name + ".c", std::format("int {}_next(void) {{ return 1; }}\n", name)}});
        const auto packed = [&](std::string_view name, std::string_view kind, std::string_view held) {
            const s::project lib(tmp / name, {{"mcpp.toml", std::format("[package]\nname    = \"{0}\"\nversion = \"1.0.0\"\n\n[targets.{0}]\nkind = \"{1}\"\n\n"
                                                                        "[dependencies]\nnamed = {{ path = \"../named\", version = \"1.0.0\" }}\nheld  = {2}\n\n"
                                                                        "[target.'cfg(os = \"openkal\")']\nsysroot = {{ path = \"../tinyrt\" }}\nplatform = {{ path = \"../platform\" }}\n\n{3}",
                                                                        name, kind, held, other_layers)},
                                              {std::format("src/{}.c", name), "#include <tiny.h>\nint named_next(void);\nint held_next(void);\n"
                                                                             "__attribute__((visibility(\"default\"))) int sum_next(void) { return tiny_next() + named_next() + held_next(); }\n"}});
            const auto r = lib.mcpp({"pack", std::string(name), "--target", target, "--linkage", "shared", "--pkg-format", "dir", "-o", (tmp / name / "out").string()});
            expect(fatal(e2e::succeeded(r))) << name << " was not packed\n" << s::text(r);
            const auto image = first(tmp / name / "out/lib" / target, "*.okso");
            expect(fatal(image.has_value())) << s::text(r);
            return std::pair{ s::read_header(*image).needed, s::text(r) };
        };
        auto [needed, said] = packed("counter", "lib", "{ path = \"../held\" }");
        expect(std::ranges::contains(needed, "libnamed.okso")) << "a library the package names is not one of its own\n" << said;
        expect(!std::ranges::contains(needed, "libheld.okso")) << "the package cannot name a library that its own needs\n" << said;
        expect(s::lacks(said, "does not name held")) << said;
        std::tie(needed, said) = packed("sealed", "shared", "{ path = \"../held\" }");
        expect(needed == std::vector<std::string>{"libtiny-1.okso"}) << "a library used outside a graph needs more than the run-time\n" << said;
        std::tie(needed, said) = packed("apart", "shared", "{ path = \"../held\", linkage = \"shared\" }");
        expect(std::ranges::contains(needed, "libheld.okso")) << said;
        expect(e2e::contains(said, "the package does not name held") && e2e::contains(said, "lacks its code")) << said;
    };
    "1222 a package of an index is packed as the index describes it for the leg's target"_test[s::llvm] = [] {
        // SPEC-014 §2.1: a descriptor states a build for each system (`linux`, `openkal`). `--from` read this
        // machine's block for every leg.
        const auto target = openkal_target();
        const auto tmp = s::case_dir();
        s::project index(tmp / "index", {{"pkgs/c/compat.described.lua", R"(package = {
    spec = "1", namespace = "compat", name = "compat.described", description = "a package of the local index",
    licenses = {"MIT"}, type = "package",
    xpm = { linux = { ["1.0.0"] = { url = "https://example.invalid/d.tar.gz", sha256 = ")" + std::string(64, 'a') + R"(" } },
            macosx = { ref = "linux" }, windows = { ref = "linux" } },
    mcpp = { import_std = false, sources = { "src/*.c" }, include_dirs = { "include" },
             linux   = { cflags = { "-DFOR_A_SYSTEM" } },
             macosx  = { cflags = { "-DFOR_A_SYSTEM" } },
             windows = { cflags = { "-DFOR_A_SYSTEM" } },
             openkal = { cflags = { "-DFOR_AN_IMAGE" } },
             targets = { ["described"] = { kind = "lib" } }, deps = {} },
}
)"}});
        s::project here{tmp / "here", {{"mcpp.toml", "[package]\nname    = \"here\"\nversion = \"0.1.0\"\n\n"
                                                     "[indices]\ncompat = { path = \"../index\" }\n"}}};
        const std::string at = ".mcpp/.xlings/data/xpkgs/compat.described/1.0.0/";
        here.write(at + "include/described.h", "const char* described(void);\n");
        here.write(at + "src/described.c", "#include \"described.h\"\nconst char* described(void) {\n#if defined(FOR_AN_IMAGE)\n"
                                           "    return \"described for an image\";\n#else\n    return \"described for a system\";\n#endif\n}\n");
        const auto r = here.mcpp({"pack", "--from", "compat.described@1.0.0", "--target", target, "--linkage", "static",
                                  "--pkg-format", "dir", "-o", (tmp / "out").string()});
        expect(fatal(e2e::succeeded(r))) << "pack\n" << s::text(r);
        const auto library = s::find_file(tmp / "out/lib", "libdescribed.a");
        expect(fatal(library.has_value())) << s::text(r);
        const auto bytes = s::read_file(*library);
        expect(bytes.contains("described for an image")) << s::text(r);
    };
    "1224 a program over a platform's git revision is packed with that platform's runner"_test[s::llvm][s::git] = [] {
        // SPEC-014 §4.2. The runner a self-contained package holds is a program built over the target's platform, in a
        // build of its own. Where the project names the platform by a git revision, that build reads the directory the
        // revision was read to: it asked the index for the version the revision states, which no index has before the
        // platform is released. The version here is one that no index has.
        const auto target = openkal_target();
        const auto tmp = s::case_dir();
        const s::project app(tmp / "app", {{"mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.c\"\n"},
                                           {"src/main.c", "#include <stdio.h>\nint main(void) { puts(\"packed\"); return 0; }\n"}});
        const auto platform = copy_platform(tmp / "platform", app, target);
        platform.write("mcpp.toml", std::regex_replace(platform.read("mcpp.toml"), std::regex("\nversion( *)= *\"[^\"]*\""),
                                                       "\nversion$1= \"99.0.0\"", std::regex_constants::format_first_only));
        const auto git = [&](std::vector<std::string> args) {
            const auto program = s::on_path("git");
            expect(fatal(program.has_value())) << "no git";
            args.insert(args.begin(), {"-c", "user.name=t", "-c", "user.email=t@t.invalid", "-c", "core.autocrlf=false"});
            const auto r = s::run(*program, args, tmp / "platform");
            expect(fatal(e2e::succeeded(r))) << "git: " << s::text(r);
            return r.out;
        };
        git({"init", "-q", "-b", "main", "."});
        git({"add", "-A"});
        git({"commit", "-qm", "a platform"});
        auto rev = git({"rev-parse", "HEAD"});
        while (!rev.empty() && std::isspace(static_cast<unsigned char>(rev.back()))) rev.pop_back();
        app.write("mcpp.toml", std::format("{}\n[target.{}]\nplatform = {{ name = \"openkal-platform\", git = '{}', rev = \"{}\" }}\n",
                                           app.read("mcpp.toml"), target, (tmp / "platform").generic_string(), rev));
        const auto r = app.mcpp({"pack", "--target", target, "--mode", "self-contained", "--pkg-format", "dir", "-o", "out"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(e2e::contains(s::text(r), "openkal-platform 99.0.0")) << s::text(r);
        const auto ran = s::run(app.at("target/dist/out/bin/app"), {});
        expect(e2e::contains(s::text(ran), "packed")) << s::text(ran);
    };

    "1215 a base package gives way whole where a package of the graph supplies one of its layers"_test[s::llvm] = [] {
        // The base is this machine's default. A program over it uses it; one whose dependency is the C library has
        // that one alone, the reports say so, and what asks only for the environment is answered as a build is.
        s::own_home(s::home::registry);
        const auto target = openkal_target();
        const auto tmp = s::case_dir();
        write_base(tmp / "tinyrt", target, true);
        const auto config = s::case_home(s::home::registry) / "config.toml";
        const auto before = s::read_file(config);
        std::ofstream(config, std::ios::binary) << before << std::format("\n[target.{}]\nsysroot = {{ path = \"{}\" }}\n", target, (tmp / "tinyrt").generic_string());
        s::project(tmp / "own", {{"mcpp.toml", "[package]\nname     = \"own\"\nversion  = \"0.1.0\"\nprovides = [\"mcpp:c-abi=own\"]\n\n[build]\ninclude_dirs = [\"include\"]\n"},
                                 {"include/tiny.h", "int tiny_next(void);\n"},
                                 {"src/own.c", "#include <tiny.h>\nint tiny_next(void) { return 5; }\n"}});
        const std::string main = std::string(counting_main).replace(counting_main.find("int library_next(void);"), 23, "static int library_next(void) { return tiny_next(); }");
        const auto manifest = [&](std::string_view dependencies) {
            return std::format("[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.c\"\n\n{}{}", dependencies, other_layers);
        };
        s::project app(tmp / "app", {{"mcpp.toml", manifest("")}, {"src/main.c", main}});
        auto r = app.mcpp({"run", "--target", target});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(e2e::contains(s::text(r), "counted: 1 2")) << "the machine's base was not used\n" << s::text(r);

        app.write("mcpp.toml", manifest("[dependencies]\nown = { path = \"../own\" }\n\n"));
        r = app.mcpp({"run", "--target", target});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(e2e::contains(s::text(r), "counted: 5 5")) << "the C library is not the one of the graph\n" << s::text(r);
        r = app.mcpp({"why", "sysroot", "--target", target});
        expect(e2e::contains(s::text(r), "not taken: c-abi is 'own")) << s::text(r);
        r = app.mcpp({"self", "env", "--target", target, "--format", "json"});
        expect(e2e::succeeded(r)) << "the environment was not answered\n" << s::text(r);
    };
}};

}  // namespace
