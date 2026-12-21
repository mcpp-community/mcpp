
import std;
import mcpplibs.mtest;
import mcpp.modgraph.p1689;
import mcpp.toolchain.model;

using namespace mcpplibs::mtest;

using namespace mcpp::modgraph::p1689;

namespace {

constexpr const char* kSimpleProvider = R"({
"rules": [
{
"primary-output": "/tmp/foo.o",
"provides": [
{
"logical-name": "foo",
"is-interface": true
}
],
"requires": [
{
"logical-name": "std"
}
,
{
"logical-name": "foo:impl"
}
]
}
],
"version": 0,
"revision": 0
}
)";

constexpr const char* kPureConsumer = R"({
"rules": [
{
"primary-output": "/tmp/main.o",
"provides": [],
"requires": [
{ "logical-name": "std" },
{ "logical-name": "myapp.lib" }
]
}
]
})";

constexpr const char* kEmptyRequires = R"({
"rules": [
{
"primary-output": "/tmp/lone.o",
"provides": [{"logical-name": "lone", "is-interface": true}],
"requires": []
}
]
})";

} // namespace

UTest simple_provider{"P1689Parse/SimpleProvider", [] {
    auto r = parse_ddi(kSimpleProvider);
    if (auto&& failed = expect(fatal(bool(r))); !failed) failed << r.error();
    expect(eq(r->primaryOutput, "/tmp/foo.o"));
    expect(fatal(eq(r->provides.size(), 1u)));
    expect(eq(r->provides[0].logicalName, "foo"));
    // Not EXPECT_TRUE: on an optional that only asserts "the key was present",
    // which stays green when the value parses as false.
    expect(eq(r->provides[0].isInterface, std::optional<bool>{true}));
    expect(fatal(eq(r->requires_.size(), 2u)));
    expect(eq(r->requires_[0], "std"));
    expect(eq(r->requires_[1], "foo:impl"));
}};

UTest pure_consumer{"P1689Parse/PureConsumer", [] {
    auto r = parse_ddi(kPureConsumer);
    if (auto&& failed = expect(fatal(bool(r))); !failed) failed << r.error();
    expect(r->provides.empty());
    expect(fatal(eq(r->requires_.size(), 2u)));
    expect(eq(r->requires_[0], "std"));
    expect(eq(r->requires_[1], "myapp.lib"));
}};

UTest empty_requires{"P1689Parse/EmptyRequires", [] {
    auto r = parse_ddi(kEmptyRequires);
    if (auto&& failed = expect(fatal(bool(r))); !failed) failed << r.error();
    expect(fatal(eq(r->provides.size(), 1u)));
    expect(eq(r->provides[0].logicalName, "lone"));
    expect(r->requires_.empty());
}};

// ─── is-interface decides whether a source may be published ────────────────
//
// `export module M:api;` and `module M:impl;` differ only in the keyword, and
// `mcpp pack` publishes the interface closure's SOURCE. The compiler is the one
// participant here that actually parsed the declaration, so its answer — and
// its silence — both have to survive the trip.

constexpr const char* kImplementationPartition = R"({
"rules": [
{
"primary-output": "/tmp/secret.o",
"provides": [{"logical-name": "mathkit:secret", "is-interface": false}],
"requires": []
}
]
})";

constexpr const char* kNoIsInterfaceKey = R"({
"rules": [
{
"primary-output": "/tmp/quiet.o",
"provides": [{"logical-name": "mathkit:quiet"}],
"requires": []
}
]
})";

UTest implementation_partition_is_not_an_interface{"P1689Parse/ImplementationPartitionIsNotAnInterface", [] {
    auto r = parse_ddi(kImplementationPartition);
    if (auto&& failed = expect(fatal(bool(r))); !failed) failed << r.error();
    expect(fatal(eq(r->provides.size(), 1u)));
    expect(eq(r->provides[0].logicalName, "mathkit:secret"));
    expect(eq(r->provides[0].isInterface, std::optional<bool>{false}));
}};

UTest an_absent_is_interface_key_stays_absent{"P1689Parse/AnAbsentIsInterfaceKeyStaysAbsent", [] {
    // P1689 makes the key optional, so absence has to reach the packer as
    // "nobody said" rather than as either answer. It used to arrive as `false`
    // by struct default — which is the same value as an explicit
    // implementation partition, i.e. the two became indistinguishable.
    auto r = parse_ddi(kNoIsInterfaceKey);
    if (auto&& failed = expect(fatal(bool(r))); !failed) failed << r.error();
    expect(fatal(eq(r->provides.size(), 1u)));
    expect(eq(r->provides[0].logicalName, "mathkit:quiet"));
    expect(!(r->provides[0].isInterface.has_value()));
}};

UTest rejects_non_object{"P1689Parse/RejectsNonObject", [] {
    auto r = parse_ddi("[]");
    expect(!r);
    expect(ne(r.error().find("top-level"), std::string::npos));
}};

UTest rejects_missing_rules{"P1689Parse/RejectsMissingRules", [] {
    auto r = parse_ddi(R"({"version": 0})");
    expect(!r);
    expect(ne(r.error().find("rules"), std::string::npos));
}};

// The scan's words are constructed once (mcpp#1026), for the backend's three drivers (design
// 2026-12-21 D5). The build's scan edge joins them; the plan's scan of a unit hands them to the
// program as arguments, a path with a space one argument, no shell quoting in them. The program
// driver's record is its standard output: no `-o` names it.
UTest the_edge_joins_the_scan_words{"P1689Scan/TheEdgeJoinsTheScanWords", [] {
    using mcpp::modgraph::p1689::ScanDriver;
    const auto gcc = scan_command({.prefix = "$launcher ", .driver = "$cxx_driver @$out.rsp",
                                   .flags = {"$cxxflags", "$unit_cxxflags"}, .lang = {"$unit_lang"},
                                   .in = "$in", .out = "$out", .depsTarget = "$deps_target",
                                   .depFile = "$out.dep", .scratch = "$out.scan"});
    expect(eq(gcc, std::string("$launcher $cxx_driver @$out.rsp $cxxflags $unit_cxxflags -fmodules "
                               "-fdeps-format=p1689r5 -fdeps-file=$out -fdeps-target=$deps_target "
                               "-M -MM -MF $out.dep $unit_lang -E $in -o $out.scan")));
    const auto program = scan_command({.kind = ScanDriver::program, .driver = "$cxx_driver", .scanDeps = "$scan_deps",
                                       .flags = {"$cxxflags", "$unit_cxxflags"}, .lang = {"$unit_lang"},
                                       .in = "$in", .out = "$out", .compileTarget = "$compile_target"});
    expect(eq(program, std::string("$scan_deps -format=p1689 -- $cxx_driver $cxxflags "
                                   "$unit_cxxflags $unit_lang -c $in -o $compile_target")));
    const auto msvc = scan_command({.kind = ScanDriver::msvc, .prefix = "$exec ", .driver = "$cxx_driver @$out.rsp",
                                    .flags = {"$cxxflags", "$unit_cxxflags"}, .in = "$in", .out = "$out",
                                    .compileTarget = "$compile_target"});
    expect(eq(msvc, std::string("$exec $cxx_driver @$out.rsp $cxxflags $unit_cxxflags /scanDependencies $out "
                                "/TP /c $in /Fo:$compile_target")));
}};

UTest the_plan_passes_the_scan_words_as_arguments{"P1689Scan/ThePlanPassesTheScanWordsAsArguments", [] {
    const auto argv = scan_words({.kind = mcpp::modgraph::p1689::ScanDriver::program,
                                  .driver = "C:/llvm/bin/clang++.exe", .scanDeps = "C:/llvm/bin/clang-scan-deps.exe",
                                  .flags = {"-std=c++23", "-IC:/My Project/include"}, .lang = {"-x", "c++-module"},
                                  .in = "C:/My Project/src/m.cppm", .out = "C:/t/m.ddi", .compileTarget = "C:/t/m.o"});
    const std::vector<std::string> expected{
        "C:/llvm/bin/clang-scan-deps.exe", "-format=p1689", "--",
        "C:/llvm/bin/clang++.exe", "-std=c++23", "-IC:/My Project/include", "-x", "c++-module",
        "-c", "C:/My Project/src/m.cppm", "-o", "C:/t/m.o"};
    std::string joined;
    for (auto const& word : argv) joined += "[" + word + "]";
    expect(argv == expected) << joined;
    for (auto const& word : argv) expect(eq(word.find('\''), std::string::npos)) << word;
}};

// The driver is the toolchain's family's, unless a program answers its `scan-deps` role.
UTest the_driver_follows_the_role_and_the_family{"P1689Scan/TheDriverFollowsTheRoleAndTheFamily", [] {
    using mcpp::modgraph::p1689::ScanDriver;
    using mcpp::modgraph::p1689::scan_driver;
    mcpp::toolchain::Toolchain msvc;
    msvc.compiler = mcpp::toolchain::CompilerId::MSVC;
    expect(scan_driver(msvc, false) == ScanDriver::msvc) << "cl.exe scans itself";
    mcpp::toolchain::Toolchain clang;
    clang.compiler = mcpp::toolchain::CompilerId::Clang;
    expect(scan_driver(clang, true) == ScanDriver::program) << "clang scans through its program";
    expect(scan_driver(clang, false) == ScanDriver::none) << "and without one has no scan";
    mcpp::toolchain::Toolchain gcc;
    gcc.compiler = mcpp::toolchain::CompilerId::GCC;
    expect(scan_driver(gcc, true) == ScanDriver::program) << "a stated program drives any family's scan";
}};
