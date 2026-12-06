import std;
import mcpplibs.mtest;
import mcpp.build.backend;
import mcpp.pack.build_options;

using namespace mcpplibs::mtest;

UTest verbose_pack_drive{"PackBuildOptions/VerboseReachesTheBackend", [] {
    expect(mcpp::pack::build_options(true).verbose);
}};

UTest quiet_pack_drive{"PackBuildOptions/DefaultOutputRemainsNonVerbose", [] {
    expect(!mcpp::pack::build_options(false).verbose);
}};

UTest distribution_continues{"PackBuildOptions/DistributionKeepsGoingIndependently", [] {
    const auto quiet = mcpp::pack::build_options(false, true);
    const auto verbose = mcpp::pack::build_options(true, true);
    expect(!quiet.verbose);
    expect(quiet.keepGoing);
    expect(verbose.verbose);
    expect(verbose.keepGoing);
    expect(!mcpp::pack::build_options(true, false).keepGoing);
}};

UTest unrelated_defaults{"PackBuildOptions/OtherBackendDefaultsAreUnchanged", [] {
    const mcpp::build::BuildOptions defaults;
    for (bool verbose : {false, true}) {
        const auto options = mcpp::pack::build_options(verbose);
        expect(eq(options.dryRun, defaults.dryRun));
        expect(eq(options.requireCompileDatabase, defaults.requireCompileDatabase));
        expect(options.ninjaTargets.empty());
        expect(eq(options.buildTimeoutSecs, defaults.buildTimeoutSecs));
        expect(options.progress == defaults.progress);
        expect(eq(options.report, defaults.report));
    }
}};
