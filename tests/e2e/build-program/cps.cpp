// The modules of a package read by its CPS description (`mcpp::cps_package`, docs/14; design
// 2026-12-30). The description names a list of the package's module units (`cpp_module_metadata`,
// the format of P3286); each is compiled for this build's own compiler and flags, and its object is
// the library's. Criteria: a program, a dependency and a test import such a module on every system;
// one definition of what the interface defines is in the program; a changed unit is compiled again
// and an unchanged one is not; what a list says of one unit reaches that unit alone; a list that
// cannot be used is refused by its reason; CMake's own installation is read as it wrote it.
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

bool failed(const e2e::outcome& r) { return r.started && r.status != 0; }

void write_file(const fs::path& file, std::string_view text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

// A library whose interface holds code of its own: a counter over one state, a class with a vtable,
// a macro from a header of the package, an interface partition and an internal one.
s::project kit(const fs::path& dir) {
    return {dir, {
        {"mcpp.toml", "[package]\nname    = \"kit\"\nversion = \"0.4.0\"\n[build]\ninclude_dirs = [\"include\"]\n"
                      "[targets.kit]\nkind = \"lib\"\n[targets.kit-shared]\nkind = \"shared\"\n"},
        {"include/kit.h", "#pragma once\n#define KIT_SCALE 3\n"},
        {"src/kit.cppm", "module;\n#include <kit.h>\nexport module kit;\nexport import :shape;\nimport :detail;\n"
                         "int started = [] { return 7; }();\n"
                         "export namespace kit {\n"
                         "int counter() { static int n = started; return ++n; }\n"
                         "int scaled(int v) { return v * KIT_SCALE * hidden(); }\n"
                         "int far();\n}\n"},
        {"src/shape.cppm", "export module kit:shape;\nexport namespace kit {\n"
                           "struct Shape { virtual ~Shape() = default; virtual int sides() const { return 4; } };\n}\n"},
        {"src/detail.cppm", "module kit:detail;\nnamespace kit { inline int hidden() { return 2; } }\n"},
        {"src/far.cpp", "module kit;\nint kit::far() { Shape s; return counter() + s.sides(); }\n"}}};
}

// `mcpp pack <target>` of it as a directory: a prefix that holds its description.
fs::path packed(const s::project& lib, std::string_view target) {
    e2e::expect_diagnostic("is an implementation partition");
    const auto out = lib.dir().parent_path() / std::format("{}-package", target);
    auto r = lib.mcpp({"pack", std::string(target), "--pkg-format", "dir", "-o", out.string()});
    expect(fatal(e2e::succeeded(r))) << s::text(r);
    return out;
}

// A program that declares a package, by its default components or by the one named.
std::string declaring(std::string_view name, const fs::path& prefix, std::string_view component = {}) {
    return std::format("import mcpp;\nint main() {{\n    mcpp::cps_package pkg;\n    pkg.name = \"{}\";\n"
                       "    pkg.prefix(\"{}\");\n{}    pkg.submit();\n}}\n", name, prefix.generic_string(),
                       component.empty() ? "" : std::format("    pkg.component(\"{}\");\n", component));
}

constexpr std::string_view uses_kit = R"cpp(import std;
import kit;
int main() {
    const int first = kit::counter(), scaled = kit::scaled(5), far = kit::far();
    kit::Shape shape;
    std::println("KIT {} {} {} {}", first, scaled, far, shape.sides());
}
)cpp";

constexpr std::string_view app_toml = "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n";

E2E cps{"cps", s::home_fixture, [] {
    "the modules of a package are imported from its description"_test = [] {
        const auto tmp = s::case_dir();
        const auto prefix = packed(kit(tmp / "kit"), "kit");
        s::project app{tmp / "app", {{"mcpp.toml", app_toml}, {"build.mcpp", declaring("kit", prefix, "modules")},
                                     {"src/main.cpp", uses_kit},
                                     {"tests/imports.cpp", "import kit;\nint main() { return kit::scaled(1) == 6 ? 0 : 1; }\n"}}};
        // 8: the counter begins at what the interface's own initializer gave it; 13: the library's
        // function advances the same counter.
        auto r = app.mcpp({"run"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(s::has_line(s::text(r), "^KIT 8 30 13 4$")) << s::text(r);
        expect(s::lacks(s::text(r), "warning:")) << s::text(r);
        r = app.mcpp({"build"});
        expect(e2e::succeeded(r) && s::no_line(s::text(r), "^ *Compiling")) << "an unchanged build compiled\n" << s::text(r);
        r = app.mcpp({"test"});
        expect(e2e::succeeded(r)) << "a test does not import the module\n" << s::text(r);
        r = app.mcpp({"run", "--release"});
        expect(e2e::succeeded(r) && s::has_line(s::text(r), "^KIT 8 30 13 4$")) << s::text(r);
        // Installed again with another interface: the unit is compiled again, and so is its importer.
        write_file(prefix / "interface/detail.cppm", "module kit:detail;\nnamespace kit { inline int hidden() { return 5; } }\n");
        r = app.mcpp({"run"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(e2e::contains(s::text(r), " 13 4")) << s::text(r);
        // A package that has headers gives those by default: its modules are asked for.
        s::project plain{tmp / "plain", {{"mcpp.toml", "[package]\nname    = \"plain\"\nversion = \"0.1.0\"\nstandard = \"c++20\"\n"},
                                         {"build.mcpp", declaring("kit", prefix)},
                                         {"src/main.cpp", "#include <kit.h>\n#include <cstdio>\nint main() { std::printf(\"SCALE %d\\n\", KIT_SCALE); }\n"}}};
        r = plain.mcpp({"run"});
        expect(e2e::succeeded(r) && s::has_line(s::text(r), "^SCALE 3$")) << s::text(r);
        expect(s::lacks(s::text(r), "warning:")) << s::text(r);
        expect(s::find_files(plain.at("target"), R"(.*kit.*\.(gcm|pcm|ifc))").empty()) << "a unit nobody asked for was compiled";
    };

    "a program takes no object of a prebuilt interface"_test[s::gcc] = [] {
        // The library is left off the link: what the interface unit defines is then defined nowhere,
        // since this build's own object of the unit joins no image.
        const auto tmp = s::case_dir();
        const auto prefix = packed(kit(tmp / "kit"), "kit");
        const auto archive = s::find_files(prefix / "lib", R"(libkit\.a)");
        expect(fatal(archive.size() == 1u));
        const auto program = [&](std::string_view link) {
            std::string text = "import mcpp;\nint main() {\n";
            for (auto unit : {"kit.cppm", "shape.cppm", "detail.cppm"})
                text += std::format("    mcpp::prebuilt_interface(\"{}\");\n", (prefix / "interface" / unit).generic_string());
            text += std::format("    mcpp::source_cxxflag(\"{}\", \"-I{}\");\n    {}\n}}\n",
                                (prefix / "interface/kit.cppm").generic_string(), (prefix / "include").generic_string(), link);
            return text;
        };
        s::project app{tmp / "app", {{"mcpp.toml", app_toml}, {"build.mcpp", program("")}, {"src/main.cpp", uses_kit}}};
        e2e::expect_diagnostic("undefined reference");
        auto r = app.mcpp({"build"});
        expect(failed(r) && e2e::contains(s::text(r), "undefined reference")) << s::text(r);
        app.write("build.mcpp", program(std::format("mcpp::link_flag(\"{}\");", archive.front().generic_string())));
        r = app.mcpp({"run"});
        expect(e2e::succeeded(r) && s::has_line(s::text(r), "^KIT 8 30 13 4$")) << s::text(r);
        // The flag of one unit is that unit's: the program's own file does not find the header.
        app.write("src/main.cpp", "#if __has_include(<kit.h>)\n#error the flag reached another file\n#endif\n" + std::string(uses_kit));
        r = app.mcpp({"build"});
        expect(e2e::succeeded(r)) << s::text(r);
        // A unit that is not there, and a file that is no module.
        app.write("build.mcpp", "import mcpp;\nint main() { mcpp::prebuilt_interface(\"nowhere/kit.cppm\"); }\n");
        e2e::expect_diagnostic("no such file exists");
        r = app.mcpp({"build"});
        expect(failed(r) && e2e::contains(s::text(r), "named a prebuilt interface")) << s::text(r);
        app.write("plain.cpp", "int plain() { return 1; }\n");
        app.write("build.mcpp", "import mcpp;\nint main() { mcpp::prebuilt_interface(\"plain.cpp\"); }\n");
        e2e::expect_diagnostic("declares no module");
        r = app.mcpp({"build"});
        expect(failed(r) && e2e::contains(s::text(r), "it declares no module")) << s::text(r);
    };

    "a shared library's modules have the library's one state"_test[s::elf] = [] {
        const auto tmp = s::case_dir();
        const auto prefix = packed(kit(tmp / "kit"), "kit-shared");
        s::project app{tmp / "app", {{"mcpp.toml", app_toml}, {"build.mcpp", declaring("kit", prefix, "modules")}, {"src/main.cpp", uses_kit}}};
        auto r = app.mcpp({"run"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(s::has_line(s::text(r), "^KIT 8 30 13 4$")) << s::text(r);
    };

    "a dependency that reads a description gives its consumers the module"_test = [] {
        const auto tmp = s::case_dir();
        const auto prefix = packed(kit(tmp / "kit"), "kit");
        s::project wrap{tmp / "wrap", {
            {"mcpp.toml", "[package]\nname    = \"wrap\"\nversion = \"0.1.0\"\n[targets.wrap]\nkind = \"lib\"\n"},
            {"build.mcpp", declaring("kit", prefix, "modules")},
            {"src/wrap.cppm", "export module wrap;\nexport import kit;\nexport int wrapped() { return kit::scaled(2); }\n"}}};
        s::project app{tmp / "app", {
            {"mcpp.toml", std::string(app_toml) + "[dependencies]\nwrap = { path = \"../wrap\" }\n"},
            {"src/main.cpp", "import std;\nimport wrap;\nint main() { const int a = wrapped(), b = kit::counter(); "
                             "std::println(\"WRAP {} {}\", a, b + kit::far()); }\n"}}};
        auto r = app.mcpp({"run"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(s::has_line(s::text(r), "^WRAP 12 21$")) << s::text(r);
        // A package whose interface needs the module cannot carry it, which is said where it is packed.
        e2e::expect_diagnostic("the published interface imports kit, which no unit of the package provides");
        r = wrap.mcpp({"pack", "--pkg-format", "dir", "-o", (tmp / "wrap-package").string()});
        expect(failed(r) && e2e::contains(s::text(r), "imports kit, which no unit of the package provides")) << s::text(r);
        // One that uses it behind its interface can be packed, and publishes its own unit alone.
        wrap.write("src/wrap.cppm", "export module wrap;\nexport int wrapped();\n");
        wrap.write("src/wrap.cpp", "module wrap;\nimport kit;\nint wrapped() { return kit::scaled(2); }\n");
        r = wrap.mcpp({"pack", "--pkg-format", "dir", "-o", (tmp / "wrap-package").string()});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(s::find_files(tmp / "wrap-package/interface", R"(.*\.cppm)").size() == 1u) << s::text(r);
    };

    "what a list says of one unit is that unit's alone"_test = [] {
        // An `interface` component has no library, so the build holds the object. The units have
        // of its own; one is an internal partition with the extension of a source file; the
        // definitions, an undefined macro and the directories belong to the first; the entry of the
        // standard library's module, whose file is not there, is the toolchain's to answer.
        const auto tmp = s::case_dir();
        write_file(tmp / "prefix/detail/lone_detail.h", "#pragma once\n#define LONE_DETAIL 30\n");
        write_file(tmp / "prefix/system/lone_system.h", "#pragma once\n#define LONE_SYSTEM 200\n");
        write_file(tmp / "prefix/modules/lone.cppm",
                   "module;\n#include <lone_detail.h>\n#include <lone_system.h>\n#ifdef LONE_OFF\n#error LONE_OFF is defined\n#endif\n"
                   "export module lone;\nimport :part;\nexport int lone() { return LONE_SYSTEM + LONE_DETAIL + LONE_SIZE + LONE_ON + part(); }\n");
        write_file(tmp / "prefix/modules/part.cc", "module lone:part;\nint part() { return 1000; }\n");
        write_file(tmp / "prefix/modules.json", R"({"version": 1, "revision": 1, "modules": [
  {"logical-name": "std", "source-path": "nowhere/std.cppm", "is-std-library": true},
  {"logical-name": "lone", "source-path": "modules/lone.cppm", "local-arguments": {
     "include-directories": ["detail"], "system-include-directories": ["system"],
     "definitions": [{"name": "LONE_SIZE", "value": 6}, {"name": "LONE_ON"}, {"name": "LONE_OFF", "undef": true}]}},
  {"logical-name": "lone:part", "source-path": "modules/part.cc", "is-interface": false}]})");
        write_file(tmp / "prefix/cps/Lone.cps", R"({"cps_version": "0.15.0", "name": "Lone", "cps_path": "@prefix@/cps",
 "default_components": ["lone"], "components": {"lone": {"type": "interface", "compile_features": ["c++26"],
 "cpp_module_metadata": "@prefix@/modules.json"}}})");
        s::project app{tmp / "app", {
            {"mcpp.toml", std::string(app_toml) + "[build]\ncxxflags = [\"-DLONE_OFF=1\"]\n"},
            {"build.mcpp", declaring("Lone", tmp / "prefix")},
            {"src/main.cpp", "#ifdef LONE_SIZE\n#error LONE_SIZE reached another file\n#endif\n#ifndef LONE_OFF\n#error LONE_OFF is lost\n#endif\n"
                             "import std;\nimport lone;\nint main() { std::println(\"LONE {}\", lone()); }\n"}}};
        e2e::expect_diagnostic("asks for C\\+\\+26");
        auto r = app.mcpp({"run"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(s::has_line(s::text(r), "^LONE 1237$")) << s::text(r);
        // The standard a component asks for is above the package's.
        expect(e2e::contains(s::text(r), "the CPS component Lone:lone asks for C++26")) << s::text(r);
        expect(e2e::contains(s::text(r), "standard = \"c++26\"")) << s::text(r);
    };

    "a list of modules that cannot be used is refused by its reason"_test = [] {
        const auto tmp = s::case_dir();
        write_file(tmp / "prefix/cps/Bad.cps", R"({"cps_version": "0.15.0", "name": "Bad", "cps_path": "@prefix@/cps",
 "default_components": ["bad"], "components": {"bad": {"type": "interface", "cpp_module_metadata": "@prefix@/modules.json"}}})");
        write_file(tmp / "prefix/bad.cppm", "export module bad;\n");
        s::project app{tmp / "app", {{"mcpp.toml", app_toml}, {"build.mcpp", declaring("Bad", tmp / "prefix")},
                                     {"src/main.cpp", "int main() {}\n"}}};
        struct Refused { std::string_view list, says; };
        for (auto const& c : {Refused{"", "it cannot be read"},
                              Refused{"[]", "it is not a JSON object"},
                              Refused{R"({"modules": []})", "it states no `version`"},
                              Refused{R"({"version": 2, "modules": []})", "it is of version 2 of the format"},
                              Refused{R"({"version": 1, "modules": [{"source-path": "bad.cppm"}]})", "a module has no `logical-name`"},
                              Refused{R"({"version": 1, "modules": [{"logical-name": "bad", "source-path": "gone.cppm"}]})", "gone.cppm, is not there"},
                              Refused{R"({"version": 1, "modules": [{"logical-name": "bad", "source-path": "bad.cppm", "local-arguments": {"definitions": [{}]}}]})",
                                      "a definition has no `name`"}}) {
            if (c.list.empty()) fs::remove(tmp / "prefix/modules.json");
            else write_file(tmp / "prefix/modules.json", c.list);
            e2e::expect_diagnostic("\\[cps-description-invalid\\]");
            auto r = app.mcpp({"build"});
            expect(failed(r) && e2e::contains(s::text(r), c.says) && e2e::contains(s::text(r), "cps-description-invalid"))
                << c.says << ":\n" << s::text(r);
        }
        write_file(tmp / "prefix/modules.json", R"({"version": 1, "modules": [{"logical-name": "bad", "source-path": "bad.cppm"}]})");
        auto r = app.mcpp({"build"});
        expect(e2e::succeeded(r)) << "the list was corrected and not read again\n" << s::text(r);
    };

    "the modules of a library CMake installed are imported"_test[s::llvm][s::cmake] = [] {
        // CMake writes the description itself (`install(PACKAGE_INFO)` with CXX_MODULES_DIRECTORY): the
        // component in one file, its location and its list of modules in the file of its configuration.
        const auto tmp = s::case_dir();
        const auto llvm = s::payload_root("xim-x-llvm", s::llvm_version()) / "bin";
        const auto ninja = s::newest_payload("xim-x-ninja", "ninja");
        expect(fatal(ninja.has_value()));
        write_file(tmp / "vision/CMakeLists.txt", R"(cmake_minimum_required(VERSION 4.3)
project(vision VERSION 1.2.0 LANGUAGES CXX)
add_library(vision ${KIND} vision.cpp)
target_sources(vision PUBLIC FILE_SET CXX_MODULES BASE_DIRS modules FILES modules/vision.ixx modules/shape.ixx)
target_compile_features(vision PUBLIC cxx_std_23)
target_compile_definitions(vision PUBLIC VISION_LEVEL=3)
install(TARGETS vision EXPORT vision FILE_SET CXX_MODULES DESTINATION modules/vision)
install(PACKAGE_INFO Vision EXPORT vision CXX_MODULES_DIRECTORY modules)
)");
        write_file(tmp / "vision/modules/vision.ixx", "export module vision;\nexport import :shape;\nexport namespace vision {\n"
                                                      "int calls() { static int n = VISION_LEVEL * 10; return ++n; }\nint area(const Shape& s);\n}\n");
        write_file(tmp / "vision/modules/shape.ixx", "export module vision:shape;\nexport namespace vision { struct Shape { int w, h; "
                                                     "virtual ~Shape() = default; virtual int corners() const { return 4; } }; }\n");
        write_file(tmp / "vision/vision.cpp", "module vision;\nint vision::area(const Shape& s) { return s.w * s.h + calls(); }\n");
        for (const std::string kind : {"STATIC", "SHARED"}) {
            const auto prefix = tmp / ("prefix-" + kind), build = tmp / ("build-" + kind);
            const auto cmake = s::cmake_program()->string();
            for (const std::vector<std::string>& args : {
                     std::vector<std::string>{"-G", "Ninja", "-S", (tmp / "vision").string(), "-B", build.string(), "-DKIND=" + kind,
                                              "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_INSTALL_PREFIX=" + prefix.string(),
                                              "-DCMAKE_CXX_COMPILER=" + (llvm / "clang++").string(),
                                              "-DCMAKE_CXX_COMPILER_CLANG_SCAN_DEPS=" + (llvm / "clang-scan-deps").string(),
                                              "-DCMAKE_MAKE_PROGRAM=" + (s::payload_root("xim-x-ninja", *ninja) / "ninja").string()},
                     std::vector<std::string>{"--build", build.string()}, std::vector<std::string>{"--install", build.string()}}) {
                auto c = s::run(cmake, args);
                expect(fatal(c.status == 0)) << c.out << c.err;
            }
            s::project app{tmp / ("app-" + kind), {
                {"mcpp.toml", std::format("{}[toolchain]\ndefault = \"llvm@{}\"\n", app_toml, s::llvm_version())},
                {"build.mcpp", std::format("import mcpp;\nint main() {{ mcpp::cps_package v; v.name = \"Vision\"; "
                                           "v.prefix(\"{}\").component(\"vision\"); v.submit(); }}\n", prefix.generic_string())},
                {"src/main.cpp", "import std;\nimport vision;\nint main() { vision::Shape s; s.w = 3; s.h = 5; "
                                 "const int first = vision::calls(), area = vision::area(s); "
                                 "std::println(\"VISION {} {} {}\", first, area, s.corners()); }\n"}}};
            auto r = app.mcpp({"run"});
            expect(fatal(e2e::succeeded(r))) << kind << "\n" << s::text(r);
            expect(s::has_line(s::text(r), "^VISION 31 47 4$")) << kind << "\n" << s::text(r);
        }
    };
}};

}  // namespace
