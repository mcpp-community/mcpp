// SPEC-004 §20 (mcpp#1125) -- a package's own units are compiled at the standard it states.
//
// A module graph has one standard, and it is a rule about modules: the C++ units of a package that
// neither provide nor import one receive the level the package states with the `standard` key after
// the graph's. A unit that touches a module keeps the graph's level. A package that provides the
// C++ layer is read by the spelling before the key as well (#641 item 2). The flag rides the unit's
// own C++ flag vector, which every emitter reads, so these assertions on the plan are assertions on
// the compile edge, the scan edge and both build databases.


import std;
import mcpplibs.mtest;
import mcpp.build.plan;
import mcpp.manifest;
import mcpp.modgraph.graph;
import mcpp.modgraph.scanner;
import mcpp.source_kind;
import mcpp.toolchain.model;

using namespace mcpplibs::mtest;

using namespace mcpp::build;

namespace {

struct Tmp {
    std::filesystem::path path;
    Tmp() {
        path = std::filesystem::temp_directory_path()
             / std::format("mcpp_cxx_layer_std_{}", std::random_device{}());
        std::filesystem::create_directories(path);
    }
    ~Tmp() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

mcpp::toolchain::Toolchain clangLike() {
    mcpp::toolchain::Toolchain tc;
    tc.compiler     = mcpp::toolchain::CompilerId::Clang;
    tc.version      = "22.1.8";
    tc.binaryPath   = "/usr/bin/clang++";
    tc.targetTriple = "x86_64-linux-gnu";
    return tc;
}

mcpp::modgraph::SourceUnit unit(const std::filesystem::path& root,
                                const std::filesystem::path& rel,
                                std::string_view pkg, mcpp::SourceKind kind) {
    mcpp::modgraph::SourceUnit u;
    u.path        = root / rel;
    u.relPath     = rel;
    u.packageName = std::string(pkg);
    u.kind        = kind;
    std::filesystem::create_directories(u.path.parent_path());
    std::ofstream(u.path) << "/* test */\n";
    return u;
}

struct Fixture {
    std::string graphStandard = "c++20";
    // The provider's `[package] standard`; empty means it wrote none.
    std::string providerStandard = "c++23";
    std::vector<std::string> providerProvides = {"hosted-standard-library",
                                                 "mcpp:c++-abi=libc++"};
    // What the ordinary package states with the `standard` key; empty: the spelling before it.
    std::string plainStates;
    std::vector<std::string> plainFileFlags;
    // The toolchain, and the graph's experimental gates (`c++fly`).
    mcpp::toolchain::Toolchain toolchain = clangLike();
    bool rootStatesByKey = false;
};

// The C++ flags the plan gave each unit, by source file name.
std::map<std::string, std::vector<std::string>> plan_flags(const Fixture& f) {
    Tmp t;
    const auto projectRoot = t.path / "app";
    const auto providerRoot = t.path / "libcxx";
    const auto plainRoot = t.path / "plain";

    mcpp::manifest::Manifest root;
    root.package.name     = "app";
    root.package.version  = "0.1.0";
    root.package.standard = f.graphStandard;
    root.package.standardDeclared = true;
    if (f.rootStatesByKey) expect(mcpp::manifest::state_standard(root, f.graphStandard).has_value());
    mcpp::manifest::Target bin;
    bin.name = "app";
    bin.kind = mcpp::manifest::Target::Library;
    root.targets.push_back(bin);

    std::vector<mcpp::modgraph::PackageRoot> packages;
    packages.push_back({projectRoot, root});

    mcpp::manifest::Manifest provider;
    provider.package.namespace_ = "llvm";
    provider.package.name       = "libcxx";
    provider.package.version    = "22.1.8.2";
    if (!f.providerStandard.empty()) {
        provider.package.standard = f.providerStandard;
        provider.package.standardDeclared = true;
    }
    provider.provides = f.providerProvides;
    packages.push_back({providerRoot, provider});

    // An ordinary package that states a level by the spelling before the key, which is not applied
    // to it, or by the key, which is.
    mcpp::manifest::Manifest plain;
    plain.package.name     = "plain";
    plain.package.version  = "0.1.0";
    plain.package.standard = "c++23";
    plain.package.standardDeclared = true;
    if (!f.plainStates.empty()) expect(mcpp::manifest::state_standard(plain, f.plainStates).has_value());
    packages.push_back({plainRoot, plain});

    using K = mcpp::SourceKind;
    mcpp::modgraph::Graph graph;
    graph.units.push_back(unit(projectRoot, "src/app.cpp", "app", K::Cxx));
    graph.units.push_back(unit(providerRoot, "src/new.cpp", "llvm.libcxx", K::Cxx));
    auto iface = unit(providerRoot, "src/iface.cppm", "llvm.libcxx", K::ModuleInterface);
    iface.provides = mcpp::modgraph::ModuleId{"llvm.libcxx.iface"};
    iface.declaration = mcpp::modgraph::ModuleDeclaration::Interface;
    graph.units.push_back(iface);
    auto importer = unit(providerRoot, "src/importer.cpp", "llvm.libcxx", K::Cxx);
    importer.requires_.push_back(mcpp::modgraph::ModuleId{"std"});
    graph.units.push_back(importer);
    auto implUnit = unit(providerRoot, "src/iface_impl.cpp", "llvm.libcxx", K::Cxx);
    implUnit.requires_.push_back(mcpp::modgraph::ModuleId{"llvm.libcxx.iface"});
    implUnit.declaration = mcpp::modgraph::ModuleDeclaration::Implementation;
    graph.units.push_back(implUnit);
    graph.units.push_back(unit(providerRoot, "src/c_part.c", "llvm.libcxx", K::C));
    graph.units.push_back(unit(plainRoot, "src/plain.cpp", "plain", K::Cxx));
    graph.units.back().packageCxxflags = f.plainFileFlags;
    auto plainImporter = unit(plainRoot, "src/plain_importer.cpp", "plain", K::Cxx);
    plainImporter.requires_.push_back(mcpp::modgraph::ModuleId{"std"});
    graph.units.push_back(plainImporter);

    std::vector<std::size_t> topo;
    for (std::size_t i = 0; i < graph.units.size(); ++i) topo.push_back(i);

    auto plan = make_plan(root, f.toolchain, {}, graph, topo, packages,
                          projectRoot, projectRoot / "target" / "t",
                          {}, {}, {});
    if (auto&& failed = expect(plan.has_value()); !failed) failed << (plan ? "" : plan.error());
    std::map<std::string, std::vector<std::string>> out;
    if (!plan) return out;
    for (auto const& cu : plan->compileUnits)
        out[cu.source.filename().string()] = cu.packageCxxflags;
    return out;
}

bool has(const std::vector<std::string>& v, std::string_view flag) {
    return std::ranges::find(v, flag) != v.end();
}

} // namespace

UTest provider_implementation_unit_gets_the_stated_level{"CxxLayerStandard/ProviderImplementationUnitGetsTheStatedLevel", [] {
    auto flags = plan_flags(Fixture{});
    expect(fatal(flags.contains("new.cpp")));
    expect(fatal(!(flags["new.cpp"].empty())));
    expect(eq(flags["new.cpp"].back(), "-std=c++23"));
}};

UTest units_that_touch_a_module_keep_the_graph_level{"CxxLayerStandard/UnitsThatTouchAModuleKeepTheGraphLevel", [] {
    auto flags = plan_flags(Fixture{});
    expect(!has(flags["iface.cppm"], "-std=c++23"));      // provides a module
    expect(!has(flags["importer.cpp"], "-std=c++23"));    // imports std
    expect(!has(flags["iface_impl.cpp"], "-std=c++23"));  // `module M;`
    expect(!has(flags["c_part.c"], "-std=c++23"));        // not C++
}};

UTest a_package_that_states_no_standard_by_the_key_follows_the_graph{"CxxLayerStandard/APackageThatStatesNoStandardByTheKeyFollowsTheGraph", [] {
    auto flags = plan_flags(Fixture{});
    expect(!has(flags["plain.cpp"], "-std=c++23"));
    expect(!has(flags["app.cpp"], "-std=c++23"));
}};

UTest a_provider_that_states_nothing_is_unchanged{"CxxLayerStandard/AProviderThatStatesNothingIsUnchanged", [] {
    Fixture f;
    f.providerStandard.clear();
    auto flags = plan_flags(f);
    for (auto const& [file, v] : flags)
        for (auto const& flag : v)
            expect(!flag.starts_with("-std=")) << file << ": " << flag;
}};

UTest only_the_current_layer_spelling_is_enough{"CxxLayerStandard/OnlyTheCurrentLayerSpellingIsEnough", [] {
    Fixture f;
    f.providerProvides = {"mcpp:c++-abi=libc++"};
    auto flags = plan_flags(f);
    expect(fatal(!(flags["new.cpp"].empty())));
    expect(eq(flags["new.cpp"].back(), "-std=c++23"));
}};

UTest the_spelling_before_the_key_is_applied_to_the_layer_only{"CxxLayerStandard/TheSpellingBeforeTheKeyIsAppliedToTheLayerOnly", [] {
    Fixture f;
    f.providerProvides.clear();
    auto flags = plan_flags(f);
    expect(!has(flags["new.cpp"], "-std=c++23"));
}};

UTest the_level_is_exactly_the_stated_one_under_a_higher_graph{"CxxLayerStandard/TheLevelIsExactlyTheStatedOneUnderAHigherGraph", [] {
    Fixture f;
    f.graphStandard = "c++26";
    auto flags = plan_flags(f);
    expect(fatal(!(flags["new.cpp"].empty())));
    expect(eq(flags["new.cpp"].back(), "-std=c++23"));
}};

UTest the_same_level_as_the_graph_adds_nothing{"CxxLayerStandard/TheSameLevelAsTheGraphAddsNothing", [] {
    Fixture f;
    f.graphStandard = "c++23";
    auto flags = plan_flags(f);
    expect(!has(flags["new.cpp"], "-std=c++23"));
}};

// mcpp#1125: sources written for C++17 under a root of any level.
UTest a_package_compiles_its_own_units_at_the_level_it_states{"PackageStandard/APackageCompilesItsOwnUnitsAtTheLevelItStates", [] {
    for (const std::string graph : { "c++20", "c++23", "c++26" })
        for (const std::string own : { "c++11", "c++14", "gnu++17" }) {
            Fixture f;
            f.graphStandard = graph;
            f.plainStates = own;
            auto flags = plan_flags(f);
            expect(fatal(!flags["plain.cpp"].empty())) << graph << " / " << own;
            expect(eq(flags["plain.cpp"].back(), "-std=" + own));
            expect(!has(flags["plain_importer.cpp"], "-std=" + own)) << "a unit that imports std left the graph's level";
            expect(!has(flags["app.cpp"], "-std=" + own)) << "the statement reached another package";
        }
}};

UTest a_level_above_the_graphs_is_applied_too{"PackageStandard/ALevelAboveTheGraphsIsAppliedToo", [] {
    Fixture f;
    f.plainStates = "c++26";
    auto flags = plan_flags(f);
    expect(fatal(!flags["plain.cpp"].empty()));
    expect(eq(flags["plain.cpp"].back(), "-std=c++26"));
    expect(flags["plain_importer.cpp"].empty());
}};

// The root is a package as well: below c++20 its own units are at its level, and its module units,
// with the rest of the graph, at the default.
UTest the_root_states_a_level_below_modules{"PackageStandard/TheRootStatesALevelBelowModules", [] {
    Fixture f;
    f.graphStandard = "c++17";
    f.rootStatesByKey = true;
    auto flags = plan_flags(f);
    expect(fatal(!flags["app.cpp"].empty()));
    expect(eq(flags["app.cpp"].back(), "-std=c++17"));
    expect(!has(flags["plain.cpp"], "-std=c++17"));
}};

// COMPAT(std-in-file-flags): the one way a package had to state a level before the key.
UTest a_standard_among_the_file_flags_keeps_its_place{"PackageStandard/AStandardAmongTheFileFlagsKeepsItsPlace", [] {
    Fixture f;
    f.plainStates = "c++17";
    f.plainFileFlags = {"-std=c++14"};
    auto flags = plan_flags(f);
    expect(eq(flags["plain.cpp"], std::vector<std::string>{"-std=c++14"}));
}};

// GCC refuses -freflection below C++26, so a unit of a lower level is given its opposite.
UTest a_gate_of_the_graph_is_off_below_its_level{"PackageStandard/AGateOfTheGraphIsOffBelowItsLevel", [] {
    Fixture f;
    f.graphStandard = "c++fly";
    f.rootStatesByKey = true;
    f.plainStates = "c++17";
    f.toolchain.compiler = mcpp::toolchain::CompilerId::GCC;
    f.toolchain.version = "16.1.0";
    f.toolchain.binaryPath = "/usr/bin/g++";
    auto flags = plan_flags(f);
    expect(eq(flags["plain.cpp"], std::vector<std::string>{"-std=c++17", "-fno-reflection"}));
    expect(flags["app.cpp"].empty());
}};

UTest the_predicate_names_either_spelling_of_the_layer{"CxxLayerStandard/ThePredicateNamesEitherSpellingOfTheLayer", [] {
    mcpp::manifest::Manifest m;
    expect(!mcpp::manifest::provides_cxx_layer(m));
    m.provides = {"hosted-standard-library"};
    expect(bool(mcpp::manifest::provides_cxx_layer(m)));
    m.provides = {"mcpp:c++-abi=libc++"};
    expect(bool(mcpp::manifest::provides_cxx_layer(m)));
    m.provides = {"mcpp:c-abi=musl"};
    expect(!mcpp::manifest::provides_cxx_layer(m));
}};
