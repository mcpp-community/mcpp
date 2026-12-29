// What a library package tells other build systems of its modules (docs/14; design 2026-12-30).
// Criteria: a package that publishes a module interface carries, for each leg, a CPS description that
// names a list of its module units in the format of P3286, and a library that holds the object of
// every unit; CMake 4.3 and later imports the modules from it, static and shared, with what the
// interface includes, its partitions, code of its own and a module of another package; the modules
// are a component of their own, so a program that uses the headers alone compiles none of them.
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

fs::path packed(const s::project& lib, std::string_view target) {
    const auto out = lib.dir().parent_path() / std::format("{}-package", target);
    auto r = lib.mcpp({"pack", std::string(target), "--pkg-format", "dir", "-o", out.string()});
    expect(fatal(e2e::succeeded(r))) << s::text(r);
    return out;
}

nlohmann::json read_json(const fs::path& file) { return nlohmann::json::parse(s::read_file(file), nullptr, false); }

// The prefix CMake searches for a leg: `lib/<leg>` of the package.
fs::path leg_of(const fs::path& package) {
    const auto found = s::find_files(package / "lib", R"(.*\.cps)");
    expect(fatal(found.size() == 1u)) << package;
    return found.front().parent_path().parent_path().parent_path();
}

// `lengths`, a package of a module alone, and `geo`, whose interface imports it and holds code: a
// function, a counter, a vtable, an interface partition, an internal one and a header of the package.
s::project lengths(const fs::path& dir, std::string_view toolchain, std::string_view package = "name = \"lengths\"") {
    return {dir, {{"mcpp.toml", std::format("[package]\n{}\nversion = \"0.3.0\"\n{}[targets.lengths]\nkind = \"lib\"\n", package, toolchain)},
                  {"src/lengths.cppm", "export module lengths;\nexport namespace lengths { struct Unit { int scale = 2; }; "
                                       "int twice(int v) { return v * Unit{}.scale; } }\n"}}};
}

// A package of the default namespace, which its dependents name without it.
constexpr std::string_view in_default_namespace = "namespace = \"mcpplibs\"\nname = \"lengths\"";

s::project geo(const fs::path& dir, std::string_view toolchain) {
    return {dir, {
        {"mcpp.toml", std::format("[package]\nname = \"geo\"\nversion = \"0.2.0\"\n{}[build]\ninclude_dirs = [\"include\"]\n"
                                  "[dependencies]\nlengths = {{ path = \"../lengths\", version = \"0.3.0\" }}\n"
                                  "[targets.geo]\nkind = \"lib\"\n[targets.geo-shared]\nkind = \"shared\"\n", toolchain)},
        {"include/geo.h", "#pragma once\n#define GEO_UNIT 3\n#ifdef __cplusplus\nextern \"C\"\n#endif\nint geo_far(void);\n"},
        {"src/geo.cppm", "module;\n#include <geo.h>\nexport module geo;\nexport import :shape;\nimport :detail;\nimport lengths;\n"
                         "export namespace geo {\nint area() { return lengths::twice(GEO_UNIT) * hidden(); }\n"
                         "int calls() { static int n = 0; return ++n; }\nint far();\n}\n"},
        {"src/shape.cppm", "export module geo:shape;\nexport namespace geo { struct Shape { virtual ~Shape() = default; "
                           "virtual int sides() const { return 4; } }; }\n"},
        {"src/detail.cppm", "module geo:detail;\nnamespace geo { inline int hidden() { return 7; } }\n"},
        {"src/far.cpp", "module;\n#include <geo.h>\nmodule geo;\nint geo::far() { Shape s; return area() + s.sides() + calls(); }\n"
                        "extern \"C\" int geo_far(void) { return geo::far(); }\n"}}};
}

E2E cps{"cps", s::home_fixture, [] {
    "a package describes its modules beside its library"_test = [] {
        const auto tmp = s::case_dir();
        const auto base = lengths(tmp / "lengths", "");
        auto r = base.mcpp({"pack", "--pkg-format", "dir", "-o", (tmp / "lengths-package").string()});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        // A package of modules alone: pkg-config has no word for them, CPS has.
        expect(e2e::contains(s::text(r), "lengths publishes a module interface and no header interface: no .pc is written, "
                                         "and its .cps names the modules")) << s::text(r);
        const auto leg = leg_of(tmp / "lengths-package");
        expect(!fs::exists(leg / "pkgconfig")) << s::text(r);
        const auto description = read_json(leg / "cps/lengths/lengths.cps");
        expect(fatal(description.is_object()));
        // The modules are a component of their own, the one a package without headers has by default.
        expect(eq(description["default_components"].dump(), std::string(R"(["modules"])"))) << description.dump(2);
        expect(description["components"]["lengths"]["type"] == "archive" && !description["components"]["lengths"].contains("compile_features"));
        const auto& component = description["components"]["modules"];
        expect(component["type"] == "interface" && component["requires"].dump() == R"([":lengths"])") << component.dump(2);
        expect(eq(component["compile_features"].dump(), std::string(R"(["c++23"])"))) << component.dump(2);
        expect(eq(description["configurations"].dump(), std::string(R"(["Release"])"))) << description.dump(2);
        const auto named = component["configurations"]["Release"]["cpp_module_metadata"].get<std::string>();
        expect(eq(named, std::string("@prefix@/interface/lengths.modules.json")));
        const auto units = read_json(tmp / "lengths-package/interface/lengths.modules.json");
        expect(fatal(units.is_object() && units["version"] == 1 && units["modules"].size() == 1u)) << units.dump(2);
        const auto& unit = units["modules"][0];
        expect(unit["logical-name"] == "lengths" && unit["is-interface"] == true && unit["is-std-library"] == false) << unit.dump(2);
        // Beside the list, so a format that installs the interface elsewhere moves both.
        expect(unit["source-path"] == "lengths.cppm" && fs::is_regular_file(tmp / "lengths-package/interface/lengths.cppm")) << unit.dump(2);
        // The library is whole: what the interface unit defines is in it.
        const auto library = s::find_files(leg, R"((lib)?lengths\.(a|lib))");
        expect(fatal(library.size() == 1u));
        const auto members = s::archive_members(library.front());
        expect(std::ranges::any_of(members, [](const std::string& m) { return m.starts_with("lengths.m."); })) << members;
        // `[pack] descriptions` without CPS writes neither file.
        base.write("mcpp.toml", base.read("mcpp.toml") + "[pack]\ndescriptions = [\"pkg-config\"]\n");
        r = base.mcpp({"pack", "--pkg-format", "dir", "-o", (tmp / "without").string()});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(s::find_files(tmp / "without/lib", R"(.*\.(cps|pc))").empty()) << s::text(r);
        expect(s::find_files(tmp / "without/interface", R"(.*)").size() == 1u) << s::text(r);
    };

    "an internal partition is listed as one"_test = [] {
        const auto tmp = s::case_dir();
        lengths(tmp / "lengths", "", in_default_namespace);
        e2e::expect_diagnostic("is an implementation partition");
        const auto package = packed(geo(tmp / "geo", ""), "geo");
        const auto leg = leg_of(package);
        const auto units = read_json(package / "interface/geo.modules.json");
        std::map<std::string, bool> listed;
        for (auto const& u : units["modules"]) listed[u["logical-name"].get<std::string>()] = u["is-interface"].get<bool>();
        expect(eq(listed, std::map<std::string, bool>{{"geo", true}, {"geo:detail", false}, {"geo:shape", true}}));
        // A package with a header interface has both descriptions, and the module of another package is a
        // requirement, under the name that package's own description has.
        expect(e2e::contains(s::read_file(leg / "pkgconfig/geo.pc"), "Requires.private: mcpplibs.lengths\n"));
        const auto description = read_json(leg / "cps/geo/geo.cps");
        expect(eq(description["default_components"].dump(), std::string(R"(["geo"])"))) << description.dump(2);
        expect(eq(description["components"]["geo"]["requires"].dump(), std::string(R"(["mcpplibs.lengths:lengths"])"))) << description.dump(2);
        expect(eq(description["components"]["modules"]["requires"].dump(), std::string(R"([":geo","mcpplibs.lengths:modules"])"))) << description.dump(2);
        // The list is a file of the interface: the package states it so, and its digest covers it.
        const auto stated = read_json(package / "mcpp-package.json");
        expect(std::ranges::any_of(stated["files"], [](auto const& f) {
            return f["path"] == "interface/geo.modules.json" && f["role"] == "interface"; })) << stated["files"].dump(2);
    };

    "CMake imports the modules of a library package"_test[s::llvm][s::cmake] = [] {
        const auto tmp = s::case_dir();
        const auto toolchain = std::format("[toolchain]\ndefault = \"llvm@{}\"\n", s::llvm_version());
        const auto base = packed(lengths(tmp / "lengths", toolchain, in_default_namespace), "lengths");
        const auto lib = geo(tmp / "geo", toolchain);
        const auto llvm = s::payload_root("xim-x-llvm", s::llvm_version()) / "bin";
        const auto ninja = s::newest_payload("xim-x-ninja", "ninja");
        expect(fatal(ninja.has_value()));
        const auto cmake = s::cmake_program()->string();
        // CMake 4.5 gives a module it reads from a `.cps` no module of a package that one requires, which
        // this property states; a library of its own, installed and read so, needs the line as well.
        s::project use{tmp / "use", {
            {"CMakeLists.txt", "cmake_minimum_required(VERSION 4.3)\nproject(use LANGUAGES CXX)\nfind_package(geo REQUIRED)\n"
                               "set_property(TARGET geo::modules APPEND PROPERTY IMPORTED_CXX_MODULES_LINK_LIBRARIES mcpplibs.lengths::modules)\n"
                               "add_executable(modules main.cpp)\ntarget_link_libraries(modules PRIVATE geo::modules)\n"},
            {"main.cpp", "#include <cstdio>\nimport geo;\nint main() { geo::Shape s; const int a = geo::area(), f = geo::far(), c = geo::calls(); "
                         "std::printf(\"GEO %d %d %d %d\\n\", a, f, c, s.sides()); }\n"}}};
        // A program of the same package that uses its headers, compiled as C++14: no unit is
        // compiled for it, and CMake asks neither the compiler nor the generator for modules.
        s::project headers{tmp / "headers", {
            {"CMakeLists.txt", "cmake_minimum_required(VERSION 4.3)\nproject(headers LANGUAGES CXX)\nfind_package(geo REQUIRED)\n"
                               "set(CMAKE_CXX_STANDARD 14)\nadd_executable(header header.cpp)\ntarget_link_libraries(header PRIVATE geo::geo)\n"},
            {"header.cpp", "#include <cstdio>\n#include <geo.h>\nint main() { std::printf(\"FAR %d\\n\", geo_far()); }\n"}}};
        for (const std::string target : {"geo", "geo-shared"}) {
            e2e::expect_diagnostic("is an implementation partition");
            const auto package = packed(lib, target);
            // Every build type reads the one configuration the package is.
            const auto built = [&](const s::project& of, const std::string& type) {
                const auto build = of.dir().parent_path() / std::format("build-{}-{}-{}", of.dir().filename().string(), target, type);
                auto c = s::run(cmake, {"-G", "Ninja", "-S", of.dir().string(), "-B", build.string(), "-DCMAKE_BUILD_TYPE=" + type,
                                        "-DCMAKE_PREFIX_PATH=" + leg_of(package).string() + ";" + leg_of(base).string(),
                                        "-DCMAKE_CXX_COMPILER=" + (llvm / "clang++").string(),
                                        "-DCMAKE_CXX_COMPILER_CLANG_SCAN_DEPS=" + (llvm / "clang-scan-deps").string(),
                                        "-DCMAKE_MAKE_PROGRAM=" + (s::payload_root("xim-x-ninja", *ninja) / "ninja").string()});
                expect(fatal(c.status == 0)) << c.out << c.err;
                c = s::run(cmake, {"--build", build.string()});
                expect(fatal(c.status == 0)) << c.out << c.err;
                return build;
            };
            // 42, then 42 + 4 sides + the first call; the library and the program count together.
            for (const std::string type : {"", "Debug", "Release"})
                expect(s::has_line(s::run(built(use, type) / "modules").out, "^GEO 42 47 2 4$")) << target << " " << type;
            const auto plain = built(headers, "Release");
            expect(s::has_line(s::run(plain / "header").out, "^FAR 47$")) << target;
            expect(s::lacks(s::read_file(plain / "build.ninja"), "geo.cppm")) << "a unit is compiled for a program that includes a header";
        }
    };
}};

}  // namespace
