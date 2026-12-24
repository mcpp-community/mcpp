import std;
import mcpplibs.mtest;
import mcpp.build.test_schedule;

using namespace mcpplibs::mtest;

// The order, the division and the shards of a `mcpp test` run read the run
// store (docs/08 "The order of a run"): every shard computes one assignment
// from one store and one list, so the shards together run each test once.

namespace fs = std::filesystem;
namespace ts = mcpp::build::test_schedule;

namespace {
struct Store {
    fs::path dir;
    Store() {
        dir = fs::temp_directory_path() / std::format("mcpp-schedule-{:08x}", std::random_device{}());
        fs::create_directories(dir);
    }
    ~Store() { std::error_code ec; fs::remove_all(dir, ec); }
    void run(std::string_view id, std::string_view started, std::string_view programs, std::string_view cases) {
        fs::create_directories(dir / "runs" / std::string(id));
        std::ofstream(dir / "runs" / std::string(id) / "programs.ndjson", std::ios::binary) << programs;
        std::ofstream(dir / "runs" / std::string(id) / "cases.ndjson", std::ios::binary) << cases;
        std::ofstream(dir / "index.ndjson", std::ios::binary | std::ios::app)
            << std::format(R"({{"id":"{}","started":"{}","schema":"mtest.run/1"}})", id, started) << "\n";
    }
};
}  // namespace

UTest the_newest_measurement_is_the_estimate{"TestSchedule/TheNewestMeasurementIsTheEstimate", [] {
    Store s;
    s.run("a", "2026-11-01T00:00:00Z", R"({"name":"p","status":"pass","ms":100})" "\n",
          R"({"program":"p","id":"c1","status":"pass","ms":40})" "\n");
    s.run("b", "2026-11-02T00:00:00Z", R"({"name":"p","status":"pass","ms":300})" "\n"
                                       R"({"name":"q","status":"built","ms":1})" "\n",
          R"({"program":"p","id":"c1","status":"pass","ms":90})" "\n");
    const auto h = ts::read_history(s.dir);
    expect(eq(h.runs, std::size_t{2}));
    expect(eq(ts::estimate(h, "p", {}), 300.0));
    // A test built and not run measured nothing: the estimate of a program
    // no run measured.
    expect(eq(ts::estimate(h, "q", {}), 300.0));
    // A case no run measured: the mean of the measured cases beside it.
    const std::vector<std::string> ids{"c1", "unmeasured"};
    expect(eq(ts::estimate(h, "p", ids), 90.0 + 90.0));
}};

UTest an_unmeasured_test_takes_its_nearest_measured_directory{
    "TestSchedule/AnUnmeasuredTestTakesItsNearestMeasuredDirectory", [] {
    Store s;
    s.run("a", "2026-11-01T00:00:00Z",
          R"({"name":"unit/a","status":"pass","ms":10})" "\n"
          R"({"name":"unit/b","status":"pass","ms":30})" "\n"
          R"({"name":"e2e/run/x","status":"pass","ms":400})" "\n"
          R"({"name":"e2e/test/y","status":"pass","ms":200})" "\n", "");
    const auto h = ts::read_history(s.dir);
    // Its directory, then the directory above it.
    expect(eq(ts::estimate(h, "unit/c", {}), 20.0));
    expect(eq(ts::estimate(h, "e2e/run/z", {}), 400.0));
    expect(eq(ts::estimate(h, "e2e/pack/w", {}), 300.0));
    // A directory the history never measured: the longest measured program,
    // so that such tests spread over the shards by count.
    expect(eq(ts::estimate(h, "examples/v", {}), 400.0));
    // Cases none of which a run measured: equal parts of their program.
    const std::vector<std::string> ids{"n1", "n2", "n3", "n4"};
    expect(eq(ts::estimate(h, "e2e/run/x", ids), 400.0));
    expect(eq(ts::divide(h, "e2e/run/x", ids, 2).size(), std::size_t{2}));
}};

UTest a_shard_reads_no_run_of_its_own_group{"TestSchedule/AShardReadsNoRunOfItsOwnGroup", [] {
    // The shards of one run, run one after another on one store, read it as
    // the first read it; the runs of another group (main's) are its history.
    Store s;
    s.run("main", "2026-11-01T00:00:00Z", R"({"name":"p","status":"pass","ms":100})" "\n", "");
    fs::create_directories(s.dir / "runs" / "shard1");
    std::ofstream(s.dir / "runs" / "shard1" / "programs.ndjson") << R"({"name":"p","status":"pass","ms":900})" "\n";
    std::ofstream(s.dir / "index.ndjson", std::ios::app)
        << R"({"id":"shard1","started":"2026-11-02T00:00:00Z","group":"7","shard":"1/2"})" "\n";
    expect(eq(ts::estimate(ts::read_history(s.dir), "p", {}), 900.0));
    expect(eq(ts::estimate(ts::read_history(s.dir, 30, std::string("7")), "p", {}), 100.0));
    expect(eq(ts::estimate(ts::read_history(s.dir, 30, std::string("8")), "p", {}), 900.0));
}};

UTest a_run_reads_the_runs_of_its_machine_class{"TestSchedule/ARunReadsTheRunsOfItsMachineClass", [] {
    // SPEC-017 P12.4: the runs on the same class of machine when the store has
    // one, else all of them.
    Store s;
    s.run("old", "2026-11-01T00:00:00Z", R"({"name":"p","status":"pass","ms":100})" "\n", "");
    fs::create_directories(s.dir / "runs" / "new");
    std::ofstream(s.dir / "runs" / "new" / "programs.ndjson") << R"({"name":"p","status":"pass","ms":160})" "\n";
    std::ofstream(s.dir / "index.ndjson", std::ios::app)
        << R"({"id":"new","started":"2026-11-02T00:00:00Z","machine":"Intel Xeon 6975P"})" "\n";
    expect(eq(ts::estimate(ts::read_history(s.dir), "p", {}), 160.0));
    expect(eq(ts::estimate(ts::read_history(s.dir, 30, std::nullopt, std::string("Intel Xeon 6975P")), "p", {}),
              160.0));
    expect(eq(ts::estimate(ts::read_history(s.dir, 30, std::nullopt, std::string("")), "p", {}), 100.0));
    expect(eq(ts::estimate(ts::read_history(s.dir, 30, std::nullopt, std::string("AMD EPYC 7763")), "p", {}),
              160.0));
}};

UTest the_shards_cover_every_test_once{"TestSchedule/TheShardsCoverEveryTestOnce", [] {
    const std::vector<double> est{50, 400, 10, 400, 90, 5, 300};
    const std::vector<std::string> names{"a", "b", "c", "d", "e", "f", "g"};
    const auto bin = ts::assign(est, names, 3);
    std::vector<double> load(3, 0);
    for (std::size_t i = 0; i < est.size(); ++i) load[bin[i]] += est[i];
    // Longest first, each to the least loaded: 400+10 | 400+5 | 300+90+50.
    expect(eq(load[0], 410.0));
    expect(eq(load[1], 405.0));
    expect(eq(load[2], 440.0));
    // The same list gives the same assignment.
    expect(ts::assign(est, names, 3) == bin);
}};

UTest a_long_part_divides_into_equal_groups{"TestSchedule/ALongPartDividesIntoEqualGroups", [] {
    Store s;
    s.run("a", "2026-11-01T00:00:00Z", "",
          R"({"program":"p","id":"x","status":"pass","ms":800})" "\n"
          R"({"program":"p","id":"y","status":"pass","ms":500})" "\n"
          R"({"program":"p","id":"z","status":"pass","ms":300})" "\n");
    const auto h = ts::read_history(s.dir);
    const std::vector<std::string> ids{"x", "y", "z"};
    const auto groups = ts::divide(h, "p", ids, 2);
    expect(eq(groups.size(), std::size_t{2}));
    expect(groups[0] == std::vector<std::string>{"x"});
    // Each group keeps the order the cases were listed in.
    expect(groups[1] == std::vector<std::string>{"y", "z"});
    expect(eq(ts::divide(h, "p", ids, 9).size(), std::size_t{3}));
}};

UTest a_case_is_divided_by_the_cases_it_declared{"TestSchedule/ACaseIsDividedByTheCasesItDeclared", [] {
    // The store names a part's cases under its own record; they are cases of
    // the program the part is of. Two programs may each have a case `trees`.
    Store s;
    s.run("a", "2026-11-01T00:00:00Z",
          R"({"name":"e2e/openkal/trees","part_of":"e2e/openkal","status":"pass","ms":1400})" "\n"
          R"({"name":"e2e/other","status":"pass","ms":5})" "\n",
          R"({"program":"e2e/openkal/trees","id":"trees","status":"pass","ms":1373})" "\n"
          R"({"program":"e2e/openkal/trees","id":"trees/955","status":"pass","ms":564})" "\n"
          R"({"program":"e2e/openkal/trees","id":"trees/992","status":"pass","ms":202})" "\n"
          R"({"program":"e2e/openkal/trees","id":"trees/992/inner","status":"pass","ms":200})" "\n"
          R"({"program":"e2e/openkal/trees","id":"trees/1078","status":"pass","ms":177})" "\n"
          R"({"program":"e2e/other","id":"trees","status":"pass","ms":5})" "\n");
    const auto h = ts::read_history(s.dir);
    // The innermost cases it declared, in id order.
    expect(ts::measured_within(h, "e2e/openkal", "trees") ==
           std::vector<std::string>{"trees/1078", "trees/955", "trees/992/inner"});
    expect(ts::measured_within(h, "e2e/other", "trees").empty());
    const std::vector<std::string> one{"trees"};
    expect(eq(ts::estimate(h, "e2e/openkal", one), 1373.0));
    expect(eq(ts::estimate(h, "e2e/other", one), 5.0));
    // The rest of a divided case: the case without what the other parts run.
    const std::vector<std::string> rest{"trees", "!trees/955"};
    expect(eq(ts::estimate(h, "e2e/openkal", rest), 1373.0 - 564.0));
    const std::vector<std::string> given{"?trees/955", "?trees/since-removed"};
    expect(eq(ts::estimate(h, "e2e/openkal", given), 564.0 + 564.0));

    // A run that divided it measured the case's rest alone: the case takes at
    // least what the cases it declared took.
    Store d;
    d.run("a", "2026-11-01T00:00:00Z",
          R"j({"name":"p (1/3)","part_of":"p","divides":"t","status":"pass","ms":500})j" "\n"
          R"j({"name":"p (2/3)","part_of":"p","divides":"t","status":"pass","ms":400})j" "\n"
          R"j({"name":"p (3/3)","part_of":"p","divides":"t","status":"pass","ms":100})j" "\n",
          R"j({"program":"p (3/3)","id":"t","status":"pass","ms":100})j" "\n"
          R"j({"program":"p (1/3)","id":"t/x","status":"pass","ms":500})j" "\n"
          R"j({"program":"p (2/3)","id":"t/y","status":"pass","ms":400})j" "\n");
    const auto hd = ts::read_history(d.dir);
    const std::vector<std::string> t{"t"};
    expect(eq(ts::estimate(hd, "p", t), 900.0));
}};

// A division is kept while it pays. The cases of one case may share what the
// first fills, and each part pays it again: the runs compare the longest part
// with the case run whole.
UTest a_division_is_kept_while_it_pays{"TestSchedule/ADivisionIsKeptWhileItPays", [] {
    const auto whole = std::string(
        R"j({"program":"p","id":"t","status":"pass","ms":1000})j" "\n"
        R"j({"program":"p","id":"t/x","status":"pass","ms":600})j" "\n"
        R"j({"program":"p","id":"t/y","status":"pass","ms":400})j" "\n");
    const auto parts = [](double first, double last) {
        return std::format(R"j({{"name":"p [t] (1/2)","part_of":"p","divides":"t","status":"pass","ms":{}}})j" "\n"
                           R"j({{"name":"p [t] (2/2)","part_of":"p","divides":"t","status":"pass","ms":{}}})j" "\n",
                           first, last);
    };
    const auto cases = std::string(
        R"j({"program":"p [t] (1/2)","id":"t/x","status":"pass","ms":900})j" "\n"
        R"j({"program":"p [t] (2/2)","id":"t","status":"pass","ms":850})j" "\n"
        R"j({"program":"p [t] (2/2)","id":"t/y","status":"pass","ms":800})j" "\n");

    // Never divided: divided once, to be measured so.
    Store never;
    never.run("a", "2026-11-01T00:00:00Z", R"j({"name":"p","status":"pass","ms":1000})j" "\n", whole);
    expect(ts::division_pays(ts::read_history(never.dir), "p", "t"));

    // Divided, and its longest part took nine tenths of the case whole: not again.
    Store slower;
    slower.run("a", "2026-11-01T00:00:00Z", R"j({"name":"p","status":"pass","ms":1000})j" "\n", whole);
    slower.run("b", "2026-11-02T00:00:00Z", parts(900, 850), cases);
    const auto hs = ts::read_history(slower.dir);
    expect(!ts::division_pays(hs, "p", "t"));
    // And the case is estimated as it ran whole, not by its parts' cases.
    const std::vector<std::string> t{"t"};
    expect(eq(ts::estimate(hs, "p", t), 1000.0));

    // Divided into parts of at most four fifths: kept.
    Store faster;
    faster.run("a", "2026-11-01T00:00:00Z", R"j({"name":"p","status":"pass","ms":1000})j" "\n", whole);
    faster.run("b", "2026-11-02T00:00:00Z", parts(600, 500), cases);
    expect(ts::division_pays(ts::read_history(faster.dir), "p", "t"));

    // Divided, and no run in the window ran it whole: run whole, measured again.
    Store only;
    only.run("b", "2026-11-02T00:00:00Z", parts(600, 500), cases);
    const auto ho = ts::read_history(only.dir);
    expect(!ts::division_pays(ho, "p", "t"));

    // Its cases took 1700 together: whole, it might not end within 2000, and would within 3000.
    expect(ts::division_pays(ho, "p", "t", 2000));
    expect(!ts::division_pays(ho, "p", "t", 3000));
}};

UTest a_shard_is_i_of_n{"TestSchedule/AShardIsIOfN", [] {
    const auto shard = ts::parse_shard("2/4");
    expect(fatal(shard.has_value()));
    expect(eq(shard->first, 2));
    expect(eq(shard->second, 4));
    expect(!ts::parse_shard("0/4"));
    expect(!ts::parse_shard("5/4"));
    expect(!ts::parse_shard("2"));
    expect(!ts::parse_shard("a/b"));
}};

UTest the_failures_of_the_newest_run{"TestSchedule/TheFailuresOfTheNewestRun", [] {
    Store s;
    s.run("old", "2026-11-01T00:00:00Z", R"({"name":"gone","status":"fail","ms":1})" "\n", "");
    s.run("new", "2026-11-02T00:00:00Z",
          R"({"name":"e2e/cli/output","part_of":"e2e/cli","status":"fail","ms":1})" "\n"
          R"({"name":"unit/a","status":"pass","ms":1})" "\n",
          R"({"program":"e2e/cli/output","id":"842","status":"fail","ms":1})" "\n"
          R"({"program":"e2e/cli/output","id":"843","status":"pass","ms":1})" "\n");
    auto f = ts::last_failures(s.dir);
    expect(fatal(f.has_value()));
    expect(eq(f->run, std::string("new")));
    expect(f->programs == std::vector<std::string>{"e2e/cli"});
    expect(f->cases == std::vector<std::string>{"842"});
    expect(!f->whole);
    // A program that failed outside its cases runs whole.
    s.run("newer", "2026-11-03T00:00:00Z", R"({"name":"unit/b","status":"fail","ms":1})" "\n", "");
    f = ts::last_failures(s.dir);
    expect(fatal(f.has_value()));
    expect(f->programs == std::vector<std::string>{"unit/b"});
    expect(f->whole);
    expect(!ts::last_failures(s.dir / "none"));
}};
