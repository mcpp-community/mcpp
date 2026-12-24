import std;
import mcpplibs.mtest;
import mcpp.upgrade;

using namespace mcpplibs::mtest;

// SUBSYSTEM-LEVEL: the channel read from a path, the command, the xlings of a home, the
// declaration that pins mcpp, and the notice's rule and record. That `mcpp self update` runs the
// xlings it finds, and that the notice is said once on a terminal, is stated by the e2e suite.

namespace up = mcpp::upgrade;
namespace fs = std::filesystem;

namespace {

fs::path scratch(std::string_view name) {
    auto dir = fs::temp_directory_path() / std::format("mcpp-upgrade-{}-{:x}", name, std::random_device{}());
    fs::create_directories(dir);
    return dir;
}

}  // namespace

UTest the_command_is_mcpp_self_update{"Upgrade/TheCommandIsMcppSelfUpdate", [] {
    expect(eq(up::command(), std::string_view("mcpp self update")));
}};

UTest only_an_xlings_store_is_the_xlings_channel{"Upgrade/OnlyAnXlingsStoreIsTheXlingsChannel", [] {
    const auto x = up::install_of("/home/u/.xlings/data/xpkgs/xim-x-mcpp/2026.12.19.1/bin/mcpp");
    expect(x.channel == up::Channel::xlings);
    expect(eq(x.home.generic_string(), std::string("/home/u/.xlings")));
    // The image a runner starts lies in the same version directory.
    const auto image = up::install_of("/home/u/.xlings/data/xpkgs/xim-x-mcpp/2026.12.19.1/lib/x86_64/mcpp.oke");
    expect(image.channel == up::Channel::xlings);
    expect(eq(image.home.generic_string(), std::string("/home/u/.xlings")));
    // Another package's store is not mcpp's channel.
    expect(up::install_of("/home/u/.xlings/data/xpkgs/xim-x-gcc/16.2.0/bin/mcpp").channel != up::Channel::xlings);
    const struct { const char* path; up::Channel channel; } rows[] = {
        {"/home/u/src/mcpp/target/x86_64-linux-gnu/0123/bin/mcpp", up::Channel::development},
        {"/nix/store/abc-mcpp-2026.12.19.1/bin/mcpp",              up::Channel::nix},
        {"/opt/homebrew/Cellar/mcpp/2026.12.19.1/bin/mcpp",        up::Channel::homebrew},
        {"/home/u/.venv/lib/python3.12/site-packages/mcpp/bin/mcpp", up::Channel::pypi},
        {"/opt/mcpp/bin/mcpp",                                     up::Channel::system},
        {"/usr/bin/mcpp",                                          up::Channel::system},
        {"/home/u/.mcpp/bin/mcpp",                                 up::Channel::bundle},
        {"/home/u/.mcpp/lib/x86_64/mcpp.oke",                      up::Channel::bundle},
        {"/home/u/tools/mcpp",                                     up::Channel::unknown},
    };
    for (const auto& r : rows)
        expect(up::install_of(r.path).channel == r.channel) << r.path << " is " << up::describe(up::install_of(r.path).channel);
}};

UTest a_windows_store_path_names_its_home{"Upgrade/AWindowsStorePathNamesItsHome", [] {
    if constexpr (std::is_same_v<fs::path::value_type, wchar_t>) {
        const auto x = up::install_of(R"(C:\Users\u\.xlings\data\xpkgs\xim-x-mcpp\2026.12.19.1\bin\mcpp.exe)");
        expect(x.channel == up::Channel::xlings);
        expect(eq(x.home.generic_string(), std::string("C:/Users/u/.xlings")));
    } else {
        const auto x = up::install_of("C:/Users/u/.xlings/data/xpkgs/xim-x-mcpp/2026.12.19.1/bin/mcpp.exe");
        expect(x.channel == up::Channel::xlings);
        expect(eq(x.home.generic_string(), std::string("C:/Users/u/.xlings")));
    }
    // The okb as a runner hands it to the image on Windows: a Windows spelling in a path type whose
    // separator is `/` (measured on the candidate of 2026.12.19.1).
    const auto okb = up::install_of(std::string(R"(C:\Users\u\.xlings\data\xpkgs\xim-x-mcpp\2026.12.19.1\mcpp-2026.12.19.1.okb)"));
    expect(okb.channel == up::Channel::xlings);
    expect(eq(okb.home.generic_string(), std::string("C:/Users/u/.xlings")));
}};

UTest a_home_offers_its_environments_xlings_then_its_entry{"Upgrade/AHomeOffersItsEnvironmentsXlingsThenItsEntry", [] {
    const auto unix = up::home_xlings("/h", false);
    expect(fatal(eq(unix.size(), 2u)));
    expect(eq(unix[0].generic_string(), std::string("/h/subos/current/bin/xlings")));
    expect(eq(unix[1].generic_string(), std::string("/h/bin/xlings")));
    expect(eq(up::home_xlings("/h", true)[0].filename().string(), std::string("xlings.exe")));
    expect(up::xlings_install_command(false).contains("quick_install.sh | bash"));
    expect(up::xlings_install_command(true).starts_with("irm ") && up::xlings_install_command(true).contains("quick_install.ps1 | iex"));
}};

UTest a_declaration_that_names_mcpp_pins_it{"Upgrade/ADeclarationThatNamesMcppPinsIt", [] {
    expect(up::declaration_names_mcpp("[workspace]\nmcpp = \"2026.12.13.2\"\n"));
    expect(up::declaration_names_mcpp("[workspace]\n\"xim:mcpp\" = \"2026.12.13.2\"\n"));
    expect(up::declaration_names_mcpp(R"({"workspace": {"mcpp": "2026.12.13.2", "gcc": "16"}})"));
    expect(up::declaration_names_mcpp(R"({"workspace":{"xim:mcpp":"2026.12.13.2"}})"));
    expect(!up::declaration_names_mcpp("[workspace]\ngcc = \"16\"\nmcpp-index-tool = \"1\"\n"));
    expect(!up::declaration_names_mcpp(R"({"workspace": {"cmake": "4"}, "note": "built by mcpp"})"));
    // A project's file: xlings.toml first, its earlier name only without it.
    const auto dir = scratch("project");
    expect(!up::project_names_mcpp(dir));
    { std::ofstream(dir / ".xlings.json", std::ios::binary) << R"({"workspace": {"mcpp": "1"}})"; }
    expect(up::project_names_mcpp(dir));
    { std::ofstream(dir / "xlings.toml", std::ios::binary) << "[workspace]\ngcc = \"16\"\n"; }
    expect(!up::project_names_mcpp(dir)) << "xlings.toml is the declaration where both are";
    fs::remove_all(dir);
}};

UTest an_earlier_xlings_keeps_what_its_home_declares{"Upgrade/AnEarlierXlingsKeepsWhatItsHomeDeclares", [] {
    expect(up::keeps_declared("xlings 2026.12.22.2\n"));
    expect(up::keeps_declared("[warn] a home of an earlier client\nxlings 2026.12.17.1\r\n"));
    expect(!up::keeps_declared("xlings 2026.12.23.1\n"));
    expect(!up::keeps_declared("xlings 2027.1.4.1"));
    expect(!up::keeps_declared("")) << "what says no version is taken as it is";
    expect(!up::keeps_declared("xlings dev"));
}};

UTest a_version_is_told_once_a_week_and_a_newer_one_at_once{"Upgrade/AVersionIsToldOnceAWeekAndANewerOneAtOnce", [] {
    constexpr std::int64_t now = 2'000'000'000;
    expect(up::due("2026.12.19.1", "2026.12.20.1", std::nullopt, now));
    expect(!up::due("2026.12.19.1", "2026.12.19.1", std::nullopt, now)) << "not newer";
    expect(!up::due("2026.12.19.1", "2026.12.18.1", std::nullopt, now)) << "older";
    expect(!up::due("2026.12.19.1", "not-a-version", std::nullopt, now));
    const up::Said said{"2026.12.20.1", now - 3600};
    expect(!up::due("2026.12.19.1", "2026.12.20.1", said, now)) << "said an hour ago";
    expect(up::due("2026.12.19.1", "2026.12.20.1", up::Said{"2026.12.20.1", now - up::kRepeatSeconds}, now)) << "a week ago";
    expect(up::due("2026.12.19.1", "2026.12.21.1", said, now)) << "a newer version is news";
    expect(up::due("2026.12.19.1", "2026.12.20.1", up::Said{"2026.12.20.1", 0}, now)) << "when is not known";
    expect(up::due("2026.12.19.1", "2026.12.20.1", up::Said{"2026.12.20.1", now + 3600}, now)) << "said in the future";
}};

UTest the_record_reads_back_and_keeps_other_entries{"Upgrade/TheRecordReadsBackAndKeepsOtherEntries", [] {
    const auto dir = scratch("record");
    const auto file = dir / "state" / "notices.json";
    expect(!up::read_said(file).has_value());
    fs::create_directories(file.parent_path());
    { std::ofstream(file, std::ios::binary) << R"({"other": {"k": 1}})"; }
    expect(fatal(up::write_said(file, {"2026.12.20.1", 123})));
    const auto back = up::read_said(file);
    expect(fatal(back.has_value()));
    expect(eq(back->version, std::string("2026.12.20.1")));
    expect(eq(back->at, std::int64_t{123}));
    std::ifstream in(file, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    expect(text.contains("\"other\"")) << text;
    { std::ofstream(file, std::ios::binary | std::ios::trunc) << "{ not json"; }
    expect(!up::read_said(file).has_value());
    fs::remove_all(dir);
}};

UTest a_process_that_synced_says_so{"Upgrade/AProcessThatSyncedSaysSo", [] {
    expect(!up::index_synced());
    up::note_index_synced();
    expect(up::index_synced());
}};
