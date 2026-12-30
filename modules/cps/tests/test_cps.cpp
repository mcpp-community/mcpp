import std;
import mcpplibs.mtest;
import mcpp.cps;
import mcpp.cps.module_metadata;
import mcpp.cps.usage;

using namespace mcpplibs::mtest;

// SUBSYSTEM-LEVEL: one CPS description read (with its supplemental files), written and read back,
// versions, the prefix `@prefix@` stands for, the platform words, and the answer to a declaration
// over a prefix laid out as CMake 4.5 and `mcpp pack` lay it out (design 2026-11-27 §3.12); and the
// list of module units a description names (design 2026-12-30). That a build program's declaration
// reaches the build, and that CMake reads what `mcpp pack` writes, is stated by the e2e suite
// (tests/e2e/build-program/cps.cpp, tests/e2e/pack/cps.cpp, tests/e2e/pack/library.cpp).

namespace cps = mcpp::cps;
namespace fs = std::filesystem;

namespace {

struct Tmp {
    fs::path path;
    Tmp() {
        path = fs::temp_directory_path() / std::format("mcpp_cps_test_{}", std::random_device{}());
        fs::create_directories(path);
    }
    ~Tmp() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    void put(const fs::path& rel, std::string_view text) const {
        fs::create_directories((path / rel).parent_path());
        std::ofstream(path / rel, std::ios::binary) << text;
    }
};

// A CMake 4.5 installation (`install(PACKAGE_INFO)`): the main file states the components and
// their interface, the configuration file their locations.
void cmake_imaging(const Tmp& t) {
    t.put("lib/cps/Imaging/Imaging.cps", R"({
      "cps_version": "0.15.0", "name": "Imaging", "version": "1.2.0",
      "cps_path": "@prefix@/lib/cps/Imaging",
      "components": {
        "image":  { "type": "archive", "includes": ["@prefix@/include"],
                    "definitions": { "*": { "IMAGING_STATIC": "1" }, "cpp": { "IMAGING_CXX": null } } },
        "shapes": { "type": "dylib", "includes": ["@prefix@/include"], "requires": [":image"] }
      }
    })");
    t.put("lib/cps/Imaging/Imaging@release.cps", R"({
      "name": "Imaging", "configuration": "Release",
      "components": {
        "image":  { "link_languages": ["cpp"], "location": "@prefix@/lib/libimage.a" },
        "shapes": { "location": "@prefix@/lib/libshapes.so" }
      }
    })");
    t.put("lib/cps/Imaging/Imaging@debug.cps", R"({
      "name": "Imaging", "configuration": "Debug",
      "components": {
        "image":  { "location": "@prefix@/lib/libimaged.a" },
        "shapes": { "location": "@prefix@/lib/libshapesd.so" }
      }
    })");
}

cps::Platform linux_x86_64() {
    return cps::platform_of({"x86_64", "linux", "gnu", "Linux", "libstdc++"});
}

// An installation whose component `geo` has modules, as CMake 4.3 and later writes one: the list is
// stated under a configuration, and the least C++ standard as a compile feature.
void installed_modules(const Tmp& t, std::string_view type, std::string_view metadata) {
    t.put("lib/cps/geo/geo.cps", std::format(R"({{
      "cps_version": "0.15.0", "name": "geo", "version": "1.0.0", "cps_path": "@prefix@/lib/cps/geo",
      "components": {{ "geo": {{ "type": "{}", "compile_features": ["c++23"] }} }}
    }})", type));
    t.put("lib/cps/geo/geo@release.cps", std::format(R"({{
      "name": "geo", "configuration": "Release",
      "components": {{ "geo": {{ {} "cpp_module_metadata": "@prefix@/lib/cps/geo/geo.modules.json" }} }}
    }})", type == "interface" ? "" : R"("location": "@prefix@/lib/libgeo.a",)"));
    t.put("lib/cps/geo/geo.modules.json", metadata);
    t.put("include/geo/geo.cppm", "export module geo;\n");
    t.put("include/geo/shape.cppm", "export module geo:shape;\n");
}

constexpr std::string_view kGeoModules = R"({
  "version": 1, "revision": 1,
  "modules": [
    { "logical-name": "geo", "source-path": "../../../include/geo/geo.cppm" },
    { "logical-name": "geo:shape", "source-path": "../../../include/geo/shape.cppm" },
    { "logical-name": "std", "source-path": "../../../include/std.cppm", "is-std-library": true }
  ]
})";

} // namespace

UTest a_package_reads_with_its_configuration_files{"Cps/APackageReadsWithItsConfigurationFiles", [] {
    Tmp t;
    cmake_imaging(t);
    auto p = cps::read(t.path / "lib/cps/Imaging/Imaging.cps");
    expect(fatal(p.has_value())) << (p ? "" : p.error());
    expect(eq(p->name, std::string("Imaging")));
    expect(eq(p->files.size(), std::size_t{3}));
    expect(eq(p->available, std::vector<std::string>{"Debug", "Release"}));
    const auto a = cps::merged(p->components.at("image"), "Release");
    expect(eq(a.location, std::string("@prefix@/lib/libimage.a")));
    expect(eq(a.includes.at("*"), std::vector<std::string>{"@prefix@/include"}));
    expect(eq(a.linkLanguages, std::vector<std::string>{"cpp"}));
    expect(!p->components.at("image").attributes.definitions.at("cpp").at("IMAGING_CXX").has_value())
        << "a null definition is a name without a value";
    auto prefix = cps::prefix_of(*p);
    expect(fatal(prefix.has_value()));
    expect(eq(prefix->lexically_normal(), t.path.lexically_normal()));
}};

UTest a_written_package_reads_back{"Cps/AWrittenPackageReadsBack", [] {
    cps::Package p;
    p.name = "acme.imaging";
    p.version = "1.2.0";
    p.compatVersion = cps::compat_version_of(p.version);
    p.cpsPath = "@prefix@/lib/x86_64-linux-gnu/cps/acme.imaging";
    p.platform = linux_x86_64();
    p.extensions["x_mcpp_abi"] = "x86_64-linux-gnu-gcc16";
    p.requires_["acme.json"] = {"1.0", {"json"}};
    p.defaultComponents = {"imaging"};
    cps::Component c;
    c.type = "archive";
    c.attributes.location = "@prefix@/lib/x86_64-linux-gnu/libimaging.a";
    c.attributes.includes["*"] = {"@prefix@/include"};
    c.attributes.requires_ = {"acme.json:json"};
    c.attributes.linkLanguages = {"cpp"};
    p.components["imaging"] = c;
    const auto text = cps::write(p);
    expect(text.contains("\"cps_version\": \"0.15.0\""));
    auto back = cps::parse(text);
    expect(fatal(back.has_value())) << (back ? "" : back.error());
    expect(eq(back->package.compatVersion, std::string("1.0.0")));
    expect(eq(back->package.platform.kernel, std::string("linux")));
    expect(eq(back->package.platform.cRuntimeVendor, std::string("gnu")));
    expect(eq(back->package.extensions.at("x_mcpp_abi"), std::string("x86_64-linux-gnu-gcc16")));
    expect(eq(back->package.requires_.at("acme.json").components, std::vector<std::string>{"json"}));
    expect(eq(back->package.components.at("imaging").attributes.location, c.attributes.location));
}};

UTest versions_compare_by_their_numbers{"Cps/VersionsCompareByTheirNumbers", [] {
    expect(cps::compare_versions("1.2", "1.2.0") == std::optional<int>(0));
    expect(cps::compare_versions("1.10.0", "1.9.9") == std::optional<int>(1));
    expect(!cps::compare_versions("1.x", "1.0"));
    cps::Package p;
    p.version = "1.4.2";
    p.compatVersion = "1.0.0";
    expect(cps::satisfies(p, "1.2"));
    expect(!cps::satisfies(p, "1.5"));
    expect(!cps::satisfies(p, "0.9"));
    expect(eq(cps::compat_version_of("0.3.1"), std::string("0.3.0")));
    expect(eq(cps::compat_version_of("0.0.4"), std::string("0.0.4")));
}};

UTest platforms_compare_in_cps_words{"Cps/PlatformsCompareInCpsWords", [] {
    const auto build = linux_x86_64();
    expect(eq(build.kernel, std::string("linux")));
    expect(eq(build.cppRuntimeVendor, std::string("gnu")));
    expect(cps::mismatches({"AMD64", "Linux", "", "", "", ""}, build).empty()) << "case and aliases";
    expect(cps::mismatches({}, build).empty()) << "an unstated field constrains nothing";
    const auto m = cps::mismatches({"arm64", "linux", "musl", "", "llvm", ""}, build);
    expect(eq(m.size(), std::size_t{3}));
    expect(eq(m.front(), std::string("isa arm64, this build x86_64")));
    expect(eq(cps::platform_of({"x86_64", "windows", "gnu", "", "libstdc++"}).cRuntimeVendor, std::string("gnu")));
    expect(cps::mismatches({"x86_64", "windows", "mingw", "", "", ""},
                           cps::platform_of({"x86_64", "windows", "gnu", "", "libstdc++"})).empty())
        << "MinGW's runtime is one vendor under two words";
    expect(eq(cps::platform_of({"x86_64", "windows", "msvc", "", "msvc-stl"}).cRuntimeVendor, std::string("microsoft")));
    expect(eq(cps::platform_of({"aarch64", "macos", "", "Darwin", "libc++"}).kernel, std::string("darwin")));
}};

UTest a_declaration_takes_the_default_components_under_the_profiles_configuration{
    "Cps/ADeclarationTakesTheDefaultComponentsUnderTheProfilesConfiguration", [] {
    Tmp t;
    cmake_imaging(t);
    cps::Request r{"Imaging", {t.path}, {"shapes"}, "", "", cps::preferred_configurations("dev"), linux_x86_64()};
    auto u = cps::usage(r);
    expect(fatal(u.has_value())) << (u ? "" : u.error().message);
    const auto lib = [&](std::string_view f) { return (t.path / "lib" / f).generic_string(); };
    expect(eq(u->linkWords, std::vector<std::string>{lib("libshapesd.so"), lib("libimaged.a")}))
        << "a library before the one it requires, under Debug";
    expect(eq(u->runtimeDirs, std::vector<std::string>{(t.path / "lib").generic_string()}));
    expect(eq(u->includeDirs, std::vector<std::string>{(t.path / "include").generic_string()}));
    expect(std::ranges::contains(u->cflags, std::string("-DIMAGING_STATIC=1")));
    expect(std::ranges::contains(u->cxxflags, std::string("-DIMAGING_CXX")));
    expect(!std::ranges::contains(u->cflags, std::string("-DIMAGING_CXX")));
    expect(eq(u->filesRead.size(), std::size_t{3}));
    r.preferred = cps::preferred_configurations("release");
    auto rel = cps::usage(r);
    expect(fatal(rel.has_value()));
    expect(eq(rel->linkWords.front(), lib("libshapes.so")));
}};

UTest components_that_are_not_stated_are_refused{"Cps/ComponentsThatAreNotStatedAreRefused", [] {
    Tmp t;
    cmake_imaging(t);
    auto u = cps::usage({"Imaging", {t.path}, {}, "", "", {}, linux_x86_64()});
    expect(fatal(!u.has_value()));
    expect(eq(u.error().code, std::string("cps-components-unstated")));
    expect(u.error().message.contains("image, shapes"));
    auto missing = cps::usage({"Imaging", {t.path}, {"filters"}, "", "", {}, linux_x86_64()});
    expect(fatal(!missing.has_value()));
    expect(eq(missing.error().code, std::string("cps-component-not-found")));
}};

UTest a_leg_of_another_platform_is_skipped_and_named{"Cps/ALegOfAnotherPlatformIsSkippedAndNamed", [] {
    Tmp t;
    for (auto [triple, isa] : {std::pair{"aarch64-linux-gnu", "aarch64"}, std::pair{"x86_64-linux-gnu", "x86_64"}})
        t.put(std::format("lib/{}/cps/acme.imaging/acme.imaging.cps", triple), std::format(R"({{
          "cps_version": "0.15.0", "name": "acme.imaging", "version": "1.2.0", "compat_version": "1.0.0",
          "cps_path": "@prefix@/lib/{0}/cps/acme.imaging",
          "platform": {{ "isa": "{1}", "kernel": "linux" }},
          "default_components": ["imaging"],
          "components": {{ "imaging": {{ "type": "archive", "location": "@prefix@/lib/{0}/libimaging.a" }} }}
        }})", triple, isa));
    auto u = cps::usage({"acme.imaging", {t.path}, {}, "1.1", "", {}, linux_x86_64()});
    expect(fatal(u.has_value())) << (u ? "" : u.error().message);
    expect(eq(u->linkWords, std::vector<std::string>{(t.path / "lib/x86_64-linux-gnu/libimaging.a").generic_string()}));
    auto none = cps::usage({"acme.imaging", {t.path}, {}, "2.0", "", {}, linux_x86_64()});
    expect(fatal(!none.has_value()));
    expect(eq(none.error().code, std::string("cps-no-matching-package")));
    expect(none.error().message.contains("isa aarch64, this build x86_64"));
    expect(none.error().message.contains("requested 2.0"));
    auto absent = cps::usage({"zlib", {t.path}, {}, "", "", {}, linux_x86_64()});
    expect(fatal(!absent.has_value()));
    expect(eq(absent.error().code, std::string("cps-no-matching-package")));
    expect(absent.error().message.contains("looked in"));
}};

UTest a_requirement_of_another_package_is_read_from_the_prefixes{
    "Cps/ARequirementOfAnotherPackageIsReadFromThePrefixes", [] {
    Tmp t;
    t.put("share/cps/app/app.cps", R"({
      "cps_version": "0.15.0", "name": "app", "cps_path": "@prefix@/share/cps/app",
      "requires": { "zlib": { "version": "1.2" } },
      "default_components": ["core"],
      "components": { "core": { "type": "interface", "includes": { "c": ["@prefix@/include/app"] },
                                "link_requires": ["zlib:z"] } }
    })");
    t.put("cps/zlib.cps", R"({
      "cps_version": "0.15.0", "name": "zlib", "version": "1.3.1", "compat_version": "1.0",
      "cps_path": "@prefix@/cps",
      "components": { "z": { "type": "archive", "location": "@prefix@/lib/libz.a", "includes": ["@prefix@/include"],
                             "link_libraries": ["m"] } }
    })");
    auto u = cps::usage({"app", {t.path}, {}, "", "", {}, linux_x86_64()});
    expect(fatal(u.has_value())) << (u ? "" : u.error().message);
    expect(eq(u->cflags, std::vector<std::string>{"-I" + (t.path / "include/app").generic_string()}));
    expect(u->includeDirs.empty()) << "a link requirement's compile attributes do not reach the build";
    expect(eq(u->linkWords, std::vector<std::string>{(t.path / "lib/libz.a").generic_string(), "-lm"}));
}};

UTest a_description_that_is_not_cps_is_refused{"Cps/ADescriptionThatIsNotCpsIsRefused", [] {
    Tmp t;
    t.put("cps/broken.cps", "{ \"name\": \"broken\", \"components\": [] }");
    auto u = cps::usage({"broken", {t.path}, {"x"}, "", "", {}, linux_x86_64()});
    expect(fatal(!u.has_value()));
    expect(eq(u.error().code, std::string("cps-description-invalid")));
    expect(u.error().message.contains("broken.cps"));
}};

UTest a_written_list_of_modules_reads_back{"Cps/AWrittenListOfModulesReadsBack", [] {
    Tmp t;
    std::vector<cps::ModuleUnit> units{
        {.name = "geo", .source = t.path / "interface/geo.cppm",
         .includeDirs = {t.path / "interface/include"}, .systemIncludeDirs = {t.path / "interface/third"},
         .definitions = {{"GEO_DEPTH", "3"}, {"GEO_FAST", std::nullopt}, {"NDEBUG", std::nullopt, true}}},
        {.name = "geo:detail", .source = t.path / "interface/detail.cppm", .isInterface = false}};
    const auto text = cps::write_module_metadata(units, t.path / "lib/cps");
    expect(text.contains("\"source-path\": \"../../interface/geo.cppm\"")) << "a path relative to the list's own directory";
    expect(!text.contains(t.path.generic_string())) << "and none of the machine that wrote it";
    t.put("moved/lib/cps/geo.modules.json", text);
    auto back = cps::read_module_metadata(t.path / "moved/lib/cps/geo.modules.json");
    expect(fatal(back.has_value())) << (back ? "" : back.error());
    expect(fatal(eq(back->size(), std::size_t{2})));
    auto const& geo = back->front();
    expect(eq(geo.name, std::string("geo")));
    expect(eq(geo.source.generic_string(), (t.path / "moved/interface/geo.cppm").generic_string()));
    expect(geo.isInterface && !geo.isStandard);
    expect(eq(geo.includeDirs.front().generic_string(), (t.path / "moved/interface/include").generic_string()));
    expect(eq(geo.systemIncludeDirs.front().generic_string(), (t.path / "moved/interface/third").generic_string()));
    expect(fatal(eq(geo.definitions.size(), std::size_t{3})));
    expect(geo.definitions[0].value == std::optional<std::string>("3"));
    expect(!geo.definitions[1].value && !geo.definitions[1].undefine);
    expect(geo.definitions[2].undefine);
    expect(!back->back().isInterface) << "an internal partition an interface needs";
}};

UTest a_list_of_modules_states_what_is_wrong_with_it{"Cps/AListOfModulesStatesWhatIsWrongWithIt", [] {
    Tmp t;
    const auto error = [&](std::string_view text) {
        t.put("m.json", text);
        auto units = cps::read_module_metadata(t.path / "m.json");
        return units ? std::string("read") : units.error();
    };
    expect(eq(cps::read_module_metadata(t.path / "none.json").error(), std::string("it cannot be read")));
    expect(eq(error("[]"), std::string("it is not a JSON object")));
    expect(eq(error("{}"), std::string("it states no `version`")));
    expect(error(R"({"version": 2, "modules": []})").contains("version 2")) << "a later major version is refused, not guessed at";
    expect(eq(error(R"({"version": 1, "revision": 7})"), std::string("read"))) << "a later revision reads";
    expect(eq(error(R"({"version": 1, "modules": {}})"), std::string("`modules` is not a list")));
    expect(eq(error(R"({"version": 1, "modules": [1]})"), std::string("`modules` holds something that is not a module")));
    expect(eq(error(R"({"version": 1, "modules": [{"source-path": "a.cppm"}]})"), std::string("a module has no `logical-name`")));
    expect(eq(error(R"({"version": 1, "modules": [{"logical-name": "a"}]})"), std::string("a module has no `source-path`")));
    const auto arguments = [&](std::string_view of) {
        return error(std::format(R"({{"version": 1, "modules": [{{"logical-name": "a", "source-path": "a.cppm",
            "local-arguments": {}}}]}})", of));
    };
    expect(eq(arguments("[]"), std::string("the `local-arguments` of `a` are not a map")));
    expect(eq(arguments(R"({"include-directories": "inc"})"), std::string("`include-directories` is not a list of paths")));
    expect(eq(arguments(R"({"definitions": [{"value": "1"}]})"), std::string("a definition has no `name`")));
    expect(eq(arguments(R"({"definitions": [{"name": "A", "value": []}]})"),
              std::string("the value of the definition `A` is not a string")));
    expect(eq(arguments(R"({"definitions": [{"name": "A", "value": 1}], "vendor": {"x": 1}})"), std::string("read")))
        << "a number is read as its text, and a vendor's own argument constrains nothing";
}};

UTest a_component_gives_its_module_units{"Cps/AComponentGivesItsModuleUnits", [] {
    Tmp t;
    installed_modules(t, "archive", kGeoModules);
    const cps::Request r{"geo", {t.path}, {"geo"}, "", "", {}, linux_x86_64()};
    auto u = cps::usage(r);
    expect(fatal(u.has_value())) << (u ? "" : u.error().message);
    expect(fatal(eq(u->moduleUnits.size(), std::size_t{2}))) << "the standard library's modules are the toolchain's";
    expect(eq(u->moduleUnits[0].unit.source.generic_string(), (t.path / "include/geo/geo.cppm").generic_string()));
    expect(eq(u->moduleUnits[1].unit.name, std::string("geo:shape")));
    expect(u->moduleUnits[0].inLibrary);
    expect(std::ranges::contains(u->filesRead, t.path / "lib/cps/geo/geo.modules.json")) << "a new list is a new answer";
    expect(eq(u->cxxLevel, 23));
    expect(eq(u->cxxLevelOf, std::string("geo:geo")));
}};

UTest a_component_without_a_library_gives_units_no_library_holds{
    "Cps/AComponentWithoutALibraryGivesUnitsNoLibraryHolds", [] {
    Tmp t;
    installed_modules(t, "interface", kGeoModules);
    auto u = cps::usage({"geo", {t.path}, {"geo"}, "", "", {}, linux_x86_64()});
    expect(fatal(u.has_value())) << (u ? "" : u.error().message);
    expect(fatal(eq(u->moduleUnits.size(), std::size_t{2})));
    expect(!u->moduleUnits[0].inLibrary && !u->moduleUnits[1].inLibrary);
    expect(u->linkWords.empty());
}};

UTest modules_apart_from_the_library_they_require_are_held_by_it{"Cps/ModulesApartFromTheLibraryTheyRequireAreHeldByIt", [] {
    // What `mcpp pack` writes: a component for the headers and the library, and one for the modules.
    Tmp t;
    installed_modules(t, "archive", kGeoModules);
    t.put("cps/apart.cps", R"({
      "cps_version": "0.15.0", "name": "apart", "cps_path": "@prefix@/cps", "default_components": ["apart"],
      "components": {
        "apart":   { "type": "archive", "location": "@prefix@/lib/libapart.a", "includes": ["@prefix@/include"] },
        "modules": { "type": "interface", "requires": [":middle"], "cpp_module_metadata": "@prefix@/lib/cps/geo/geo.modules.json" },
        "middle":  { "type": "interface", "requires": [":apart", ":modules"] }
      }
    })");
    const auto of = [&](std::vector<std::string> components) {
        auto u = cps::usage({"apart", {t.path}, std::move(components), "", "", {}, linux_x86_64()});
        expect(fatal(u.has_value())) << (u ? "" : u.error().message);
        return *u;
    };
    const auto modules = of({"modules"});
    expect(fatal(eq(modules.moduleUnits.size(), std::size_t{2})));
    expect(modules.moduleUnits[0].inLibrary) << "through the component between them, and a circle ends";
    expect(eq(modules.linkWords, std::vector<std::string>{(t.path / "lib/libapart.a").generic_string()}));
    expect(eq(modules.includeDirs.size(), std::size_t{1}));
    expect(of({}).moduleUnits.empty()) << "the headers alone name no unit";
}};

UTest a_list_of_modules_that_cannot_be_used_is_refused{"Cps/AListOfModulesThatCannotBeUsedIsRefused", [] {
    for (auto [metadata, why] : {std::pair{std::string_view("{"), "it is not a JSON object"},
                                 std::pair{std::string_view(R"({"version": 1, "modules": [
                                     {"logical-name": "gone", "source-path": "gone.cppm"}]})"), "the source of the module `gone`"}}) {
        Tmp t;
        installed_modules(t, "archive", metadata);
        auto u = cps::usage({"geo", {t.path}, {"geo"}, "", "", {}, linux_x86_64()});
        expect(fatal(!u.has_value()));
        expect(eq(u.error().code, std::string("cps-description-invalid")));
        expect(u.error().message.contains("geo.modules.json")) << u.error().message;
        expect(u.error().message.contains(why)) << u.error().message;
    }
}};

UTest modules_of_two_components_are_taken_once{"Cps/ModulesOfTwoComponentsAreTakenOnce", [] {
    Tmp t;
    installed_modules(t, "archive", kGeoModules);
    t.put("cps/both.cps", R"({
      "cps_version": "0.15.0", "name": "both", "cps_path": "@prefix@/cps",
      "components": {
        "both":  { "type": "interface", "requires": [":again", "geo:geo"], "compile_features": ["c++20"] },
        "again": { "type": "interface", "cpp_module_metadata": "../lib/cps/geo/geo.modules.json" },
        "link":  { "type": "interface", "link_requires": ["geo:geo"] }
      }
    })");
    const auto units = [&](std::string component) {
        auto u = cps::usage({"both", {t.path}, {std::move(component)}, "", "", {}, linux_x86_64()});
        expect(fatal(u.has_value())) << (u ? "" : u.error().message);
        return std::pair{u->moduleUnits.size(), u->cxxLevel};
    };
    expect(units("both") == std::pair{std::size_t{2}, 23}) << "one file, one unit; the highest standard asked for";
    expect(units("link") == std::pair{std::size_t{0}, 0}) << "what is only linked is not imported";
}};

UTest a_description_states_modules_as_the_schema_does{"Cps/ADescriptionStatesModulesAsTheSchemaDoes", [] {
    cps::Package p;
    p.name = "geo";
    p.cpsPath = "@prefix@/lib/cps/geo";
    p.configurations = {"Release"};
    cps::Component c;
    c.type = "archive";
    c.attributes.location = "@prefix@/lib/libgeo.a";
    c.attributes.compileFeatures = {cps::cxx_feature(23)};
    c.configurations["Release"].moduleMetadata = "geo.modules.json";
    p.components["geo"] = c;
    const auto text = cps::write(p);
    expect(text.contains("\"compile_features\": [")) << text;
    expect(text.contains("\"c++23\"")) << text;
    auto back = cps::parse(text);
    expect(fatal(back.has_value())) << (back ? "" : back.error());
    auto const& geo = back->package.components.at("geo");
    expect(geo.attributes.moduleMetadata.empty()) << "a consumer looks for it under a configuration";
    expect(eq(cps::merged(geo, "Release").moduleMetadata, std::string("geo.modules.json")));
    expect(cps::cxx_level("c++23") == std::optional<int>(23));
    expect(!cps::cxx_level("c17") && !cps::cxx_level("gnu") && !cps::cxx_level("c++2c"));
    expect(*cps::cxx_level("c++98") < *cps::cxx_level("c++11"));
}};
