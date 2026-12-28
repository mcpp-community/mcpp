// The products of a build under the paths a target and a profile name (mcpp.build.products,
// design 2026-12-28 §2.4 and §2.9), and the shape of `target/` (mcpp.build.target_layout).
import std;
import mcpplibs.mtest;
import mcpp.build.plan;
import mcpp.build.products;
import mcpp.build.target_layout;
import mcpp.home.files;

using namespace mcpplibs::mtest;
namespace products = mcpp::build::products;
namespace layout = mcpp::build::target_layout;
namespace fs = std::filesystem;

namespace {

struct Project {
    fs::path root;
    Project() : root(fs::temp_directory_path() / std::format("mcpp_products_test_{}", std::random_device{}())) {
        fs::create_directories(root);
    }
    ~Project() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    fs::path configuration(std::string_view key) const { return layout::configuration(root / "target", key); }
};

void write(const fs::path& p, std::string_view body) {
    fs::create_directories(p.parent_path());
    fs::remove(p);   // a linker writes another file, and does not write into the one there
    std::ofstream(p, std::ios::binary) << body;
}
std::string read(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

constexpr std::string_view kA = "00000000000000aa", kB = "00000000000000bb";

// A plan of `project` in the configuration `key` that links `programs` and `tests` into `bin/`.
mcpp::build::BuildPlan plan_of(const Project& project, std::string_view key, std::vector<std::string> programs,
                               std::vector<std::string> tests = {}) {
    mcpp::build::BuildPlan plan;
    plan.projectRoot = project.root;
    plan.outputDir = project.configuration(key);
    plan.productRoot = layout::products("x86_64-linux-gnu", "dev");
    for (auto const& [names, kind] : {std::pair{programs, mcpp::build::LinkUnit::Binary},
                                      std::pair{tests, mcpp::build::LinkUnit::TestBinary}})
        for (auto const& n : names) {
            mcpp::build::LinkUnit u;
            u.targetName = n;
            u.kind = kind;
            u.output = fs::path("bin") / n;
            plan.linkUnits.push_back(u);
        }
    return plan;
}
std::string graph_of(const mcpp::build::BuildPlan& plan) {
    std::string out;
    for (auto const& u : plan.linkUnits)
        out += std::format("build {} : cxx_link obj/{}.o\n", u.output.generic_string(), u.targetName);
    return out;
}
// Declares the plan, writes each of its files with `text`, and publishes.
std::expected<void, std::string> build(const Project& project, const mcpp::build::BuildPlan& plan, std::string_view text) {
    if (auto d = products::declare(plan, graph_of(plan)); !d) return d;
    for (auto const& u : plan.linkUnits) write(plan.outputDir / u.output, text);
    return products::publish(project.root, plan.outputDir, plan.state_dir());
}

const fs::path kDev = fs::path("target") / "x86_64-linux-gnu" / "dev" / "bin";

} // namespace

UTest configurations_are_found_where_they_are_and_where_an_earlier_mcpp_put_them{"TargetLayout/ConfigurationsAreFoundWhereTheyAreAndWhereAnEarlierMcppPutThem", [] {
    Project p;
    const auto target = p.root / "target";
    fs::create_directories(layout::configuration(target, kA));
    fs::create_directories(target / "x86_64-linux-gnu" / kB);
    fs::create_directories(target / "x86_64-linux-gnu" / "dev" / "bin");
    fs::create_directories(target / "dist" / "app-1.0");
    fs::create_directories(target / ".build-mcpp" / "00000000000000cc");
    expect(eq(layout::configurations(target),
              (std::vector{target / ".build" / kA, target / "x86_64-linux-gnu" / kB})));
    expect(layout::is_key(kA));
    expect(!layout::is_key("release"));
    expect(!layout::is_key("00000000000000AA"));
}};

UTest outputs_of_a_graph_are_read_unescaped{"Products/OutputsOfAGraphAreReadUnescaped", [] {
    const auto out = products::outputs("rule x\n  command = build bin/no : x\n"
                                       "build obj/a.o : cxx a.cpp\n"
                                       "build bin/my$ app | bin/my$ app.map : link obj/a.o | bin/libz.so\n"
                                       "build bin/app.dlls: place bin/app\n");
    expect(eq(out, (std::vector<std::string>{"bin/app.dlls", "bin/my app", "bin/my app.map"})));
}};

UTest a_product_stands_under_its_target_and_profile{"Products/AProductStandsUnderItsTargetAndProfile", [] {
    Project p;
    const auto plan = plan_of(p, kA, {"app"});
    expect(fatal(build(p, plan, "one").has_value()));
    write(plan.outputDir / "bin/app.dlls", "a stamp");
    write(plan.outputDir / "bin/app.mcpp-unit.lock", "a lock");
    write(plan.outputDir / "bin/data/table.txt", "beside it");
    expect(fatal(products::publish(p.root, plan.outputDir, plan.state_dir()).has_value()));
    expect(eq(read(p.root / kDev / "app"), "one"));
    expect(eq(read(p.root / kDev / "data/table.txt"), "beside it"));
    expect(!fs::exists(p.root / kDev / "app.dlls")) << "a step's stamp is not a product";
    expect(!fs::exists(p.root / kDev / "app.mcpp-unit.lock")) << "a step's lock is not a product";
    expect(!fs::is_symlink(p.root / kDev / "app"));
    expect(eq(products::Paths(plan.outputDir, plan.state_dir()).of(plan.outputDir / "bin/app"), kDev / "app"));
    expect(eq(products::shown(p.root), std::set<std::string>{std::string(kA)}));
    expect(eq(products::built_for(plan.outputDir), "x86_64-linux-gnu/dev"));
}};

UTest another_configurations_product_replaces_a_newer_file{"Products/AnotherConfigurationsProductReplacesANewerFile", [] {
    Project p;
    const auto a = plan_of(p, kA, {"app"}), b = plan_of(p, kB, {"app"});
    expect(fatal(build(p, a, "gcc").has_value()));
    // The other compiler's product, older than what is placed: nothing was compiled.
    expect(fatal(products::declare(b, graph_of(b)).has_value()));
    write(b.outputDir / "bin/app", "clang");
    fs::last_write_time(b.outputDir / "bin/app", fs::file_time_type::clock::now() - std::chrono::hours{48});
    expect(fatal(products::publish(p.root, b.outputDir, b.state_dir()).has_value()));
    expect(eq(read(p.root / kDev / "app"), "clang"));
    expect(eq(products::shown(p.root), std::set<std::string>{std::string(kB)}));
    expect(fatal(products::publish(p.root, a.outputDir, a.state_dir()).has_value()));
    expect(eq(read(p.root / kDev / "app"), "gcc"));
}};

UTest a_product_no_target_makes_is_removed_and_the_tests_stay{"Products/AProductNoTargetMakesIsRemovedAndTheTestsStay", [] {
    Project p;
    expect(fatal(build(p, plan_of(p, kA, {"app", "tool"}, {"app_test"}), "x").has_value()));
    expect(fatal(build(p, plan_of(p, kA, {"app", "tool"}), "x").has_value()));
    expect(fs::exists(p.root / kDev / "app_test")) << "a plan without tests says nothing of them";
    // `tool` is renamed. ninja leaves bin/tool where it was, in the configuration's directory.
    expect(fatal(build(p, plan_of(p, kA, {"app", "tool2"}), "x").has_value()));
    expect(fs::exists(p.configuration(kA) / "bin/tool"));
    expect(!fs::exists(p.root / kDev / "tool"));
    expect(fs::exists(p.root / kDev / "tool2"));
    expect(fs::exists(p.root / kDev / "app_test"));
    // It is made again under its first name.
    expect(fatal(build(p, plan_of(p, kA, {"app", "tool"}), "y").has_value()));
    expect(eq(read(p.root / kDev / "tool"), "y"));
    expect(!fs::exists(p.root / kDev / "tool2"));
}};

UTest a_build_programs_place_has_the_products_and_not_the_tests{"Products/ABuildProgramsPlaceHasTheProductsAndNotTheTests", [] {
    Project p;
    auto plan = plan_of(p, kA, {"app"}, {"app_test"});
    plan.productPlaces.push_back({"bin", "build/out", "app"});
    expect(fatal(build(p, plan, "one").has_value()));
    expect(eq(read(p.root / "build/out/app"), "one"));
    expect(!fs::exists(p.root / "build/out/app_test"));
    // The place is stated no longer: its files go, and the directories they leave empty.
    plan.productPlaces.clear();
    expect(fatal(build(p, plan, "one").has_value()));
    expect(!fs::exists(p.root / "build"));
    expect(fs::exists(p.root / kDev / "app"));
}};

// Both ways: a program's name becomes a directory of programs, and a directory's a program.
UTest a_program_becomes_a_directory_and_a_directory_a_program{"Products/AProgramBecomesADirectoryAndADirectoryAProgram", [] {
    Project p;
    const auto one = plan_of(p, kA, {"app"}, {"e2e"}), many = plan_of(p, kB, {"app"}, {"e2e/plain", "e2e/other"});
    expect(fatal(build(p, one, "one").has_value()));
    const auto apart = build(p, many, "many");
    expect(fatal(apart.has_value())) << apart.error();
    expect(eq(read(p.root / kDev / "e2e/plain"), "many"));
    const auto again = build(p, one, "again");
    expect(fatal(again.has_value())) << again.error();
    expect(eq(read(p.root / kDev / "e2e"), "again"));
}};

// SPEC-011 §3: the file a running program keeps on Windows has a name of its own.
UTest a_file_set_aside_is_no_product_and_goes_when_nothing_holds_it{"Products/AFileSetAsideIsNoProductAndGoesWhenNothingHoldsIt", [] {
    Project project;
    const auto file = project.root / "app.exe";
    write(file, "first");
    mcpp::home::set_aside(file);
    expect(!fs::exists(file));
    expect(eq(read(project.root / "app.exe.old-1"), std::string("first")));
    write(file, "second");
    write(project.root / "app.exe.old-new", "a file of the user");
    mcpp::home::drop_set_aside(file);
    expect(!fs::exists(project.root / "app.exe.old-1"));
    expect(fs::exists(file) && fs::exists(project.root / "app.exe.old-new"));
    expect(mcpp::home::is_set_aside("app.exe.old-12"));
    for (std::string_view other : {"app.exe", "app.exe.old-", "app.old-1.exe", ".old-1"}) expect(!mcpp::home::is_set_aside(other)) << other;
    // One left in a configuration is not placed.
    const auto plan = plan_of(project, kA, {"app"});
    expect(fatal(products::declare(plan, graph_of(plan)).has_value()));
    write(plan.outputDir / "bin/app", "program");
    write(plan.outputDir / "bin/app.old-1", "an earlier program that runs");
    expect(fatal(products::publish(project.root, plan.outputDir, plan.state_dir()).has_value()));
    expect(fs::exists(project.root / plan.productRoot / "bin/app"));
    expect(!fs::exists(project.root / plan.productRoot / "bin/app.old-1"));
}};

UTest a_file_nobody_placed_is_not_written_over{"Products/AFileNobodyPlacedIsNotWrittenOver", [] {
    Project p;
    auto plan = plan_of(p, kA, {"app"});
    plan.productPlaces.push_back({"bin", "out", "app"});
    write(p.root / "out/app", "mine");
    const auto placed = build(p, plan, "one");
    expect(fatal(!placed.has_value()));
    expect(ne(placed.error().find("was not placed by mcpp"), std::string::npos)) << placed.error();
    expect(eq(read(p.root / "out/app"), "mine"));
}};

// One file that cannot be placed leaves those before it recorded: they are replaced once it can be.
UTest a_placement_that_stopped_goes_on_when_its_cause_is_gone{"Products/APlacementThatStoppedGoesOnWhenItsCauseIsGone", [] {
    Project p;
    auto plan = plan_of(p, kA, {"a", "b", "c"});
    plan.productPlaces.push_back({"bin", "out", "app"});
    expect(fatal(products::declare(plan, graph_of(plan)).has_value()));
    for (auto const& u : plan.linkUnits) write(plan.outputDir / u.output, "one");
    fs::path last;   // the one the walk comes to last, so that the others are placed
    for (auto const& e : fs::directory_iterator(plan.outputDir / "bin")) last = e.path().filename();
    write(p.root / "out" / last, "mine");
    expect(fatal(!products::publish(p.root, plan.outputDir, plan.state_dir()).has_value()));
    expect(products::shown(p.root).empty()) << "a placement that stopped shows no configuration";
    fs::remove(p.root / "out" / last);
    const auto again = build(p, plan, "second");
    expect(fatal(again.has_value())) << again.error();
    for (const std::string name : {"a", "b", "c"}) expect(eq(read(p.root / "out" / name), "second")) << name;
}};

UTest two_places_of_one_file_are_refused_when_the_graph_is_written{"Products/TwoPlacesOfOneFileAreRefusedWhenTheGraphIsWritten", [] {
    Project p;
    auto plan = plan_of(p, kA, {});
    for (auto const* member : {"a", "b"}) {
        mcpp::build::LinkUnit u;
        u.targetName = "app";
        u.kind = mcpp::build::LinkUnit::Binary;
        u.output = fs::path("bin") / member / "app";
        plan.linkUnits.push_back(u);
        mcpp::build::BuildPlan::LinkGroup g;
        g.member = member;
        g.productDir = fs::path("bin") / member;
        plan.linkGroups.push_back(g);
        plan.productPlaces.push_back({g.productDir, "out", member});
    }
    const auto declared = products::declare(plan, graph_of(plan));
    expect(fatal(!declared.has_value()));
    expect(ne(declared.error().find("two products are placed at `out/app`"), std::string::npos)) << declared.error();
}};

// A library beside two programs is one file while its content is one.
UTest a_file_beside_two_programs_is_placed_once{"Products/AFileBesideTwoProgramsIsPlacedOnce", [] {
    Project p;
    auto plan = plan_of(p, kA, {});
    for (const std::string member : {"a", "b"}) {
        mcpp::build::LinkUnit u;
        u.targetName = member;
        u.kind = mcpp::build::LinkUnit::Binary;
        u.output = fs::path("bin") / member / member;
        plan.linkUnits.push_back(u);
        mcpp::build::BuildPlan::LinkGroup g;
        g.member = member;
        g.productDir = fs::path("bin") / member;
        plan.linkGroups.push_back(g);
        plan.productPlaces.push_back({g.productDir, "out", member});
    }
    const auto graph = graph_of(plan) + "build bin/a/rt.dll bin/b/rt.dll : copy rt.dll\n";
    const auto publish = [&](std::string_view a, std::string_view b) {
        for (auto const& u : plan.linkUnits) write(plan.outputDir / u.output, u.targetName);
        write(plan.outputDir / "bin/a/rt.dll", a);
        write(plan.outputDir / "bin/b/rt.dll", b);
        return products::publish(p.root, plan.outputDir, plan.state_dir());
    };
    const auto declared = products::declare(plan, graph);
    expect(fatal(declared.has_value())) << declared.error();
    const auto once = publish("one runtime", "one runtime");
    expect(fatal(once.has_value())) << once.error();
    for (const std::string name : {"a", "b"}) expect(eq(read(p.root / "out" / name), name));
    expect(eq(read(p.root / "out/rt.dll"), std::string("one runtime")));
    const auto differ = publish("one runtime", "another");
    expect(fatal(!differ.has_value()));
    expect(ne(differ.error().find("two different files are placed at `out/rt.dll`"), std::string::npos)) << differ.error();
}};

UTest cleaning_removes_what_was_placed_outside_target_and_keeps_what_was_changed{"Products/CleaningRemovesWhatWasPlacedOutsideTargetAndKeepsWhatWasChanged", [] {
    Project p;
    auto plan = plan_of(p, kA, {"app", "tool"});
    plan.productPlaces.push_back({"bin", "out", "app"});
    expect(fatal(build(p, plan, "one").has_value()));
    write(p.root / "out/tool", "changed by hand");
    const auto removed = products::remove_placed(p.root);
    expect(eq(removed.files, std::size_t{1}));
    expect(eq(removed.kept, (std::vector<fs::path>{"out/tool"})));
    expect(!fs::exists(p.root / "out/app"));
    expect(fs::exists(p.root / "target")) << "what lies in target/ is the caller's";
}};

UTest a_plan_without_a_product_root_declares_and_places_nothing{"Products/APlanWithoutAProductRootDeclaresAndPlacesNothing", [] {
    Project p;
    auto plan = plan_of(p, kA, {"tool"});
    plan.productRoot.clear();
    expect(fatal(build(p, plan, "one").has_value()));
    expect(!fs::exists(p.root / "target/x86_64-linux-gnu"));
    expect(!fs::exists(plan.outputDir / "products.json"));
}};
