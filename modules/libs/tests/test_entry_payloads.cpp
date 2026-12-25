// mcpp.libs.entry_payloads: what an entry of a cache was made against, beside its key (mcpp#1140).
import std;
import mcpplibs.mtest;
import mcpp.libs.entry_payloads;

using namespace mcpplibs::mtest;
namespace fs = std::filesystem;
using mcpp::libs::entry_payloads::Payloads;
using mcpp::libs::entry_payloads::made_against;
using mcpp::libs::entry_payloads::state;

namespace {
// An entry with one file, made at `at`.
fs::path entry_of(std::string_view name, fs::file_time_type at) {
    const auto dir = temp_dir() / name;
    fs::create_directories(dir);
    std::ofstream(dir / "a.o") << "object";
    fs::last_write_time(dir / "a.o", at);
    return dir;
}
const auto now = fs::file_time_type::clock::now();
}  // namespace

UTest a_stated_entry{"EntryPayloads/AnEntryServesThePayloadsItStates", [] {
    const auto entry = entry_of("stated", now - std::chrono::hours(48));
    const Payloads first{{"compat-x-zlib/1.3.1+r1", "xim-x-glibc/2.44.3+r6"}, now};
    state(entry, first);
    // What is stated decides, whatever the age of the files.
    expect(made_against(entry, entry / "a.o", first));
    expect(!made_against(entry, entry / "a.o", {{"compat-x-zlib/1.3.1+r2", "xim-x-glibc/2.44.3+r6"}, now}));
    expect(!made_against(entry, entry / "a.o", {{"xim-x-glibc/2.44.3+r6"}, now}));
    // None packaged again is a statement too: the first repackaging is told from it.
    state(entry, {});
    expect(made_against(entry, entry / "a.o", {}));
    expect(!made_against(entry, entry / "a.o", {{"xim-x-glibc/2.44.3+r1"}, now - std::chrono::hours(72)}));
}};

UTest an_entry_that_states_nothing{"EntryPayloads/AnEntryOfAnEarlierMcppIsJudgedByItsAge", [] {
    const auto entry = entry_of("unstated", now - std::chrono::hours(24));
    const Payloads before{{"xim-x-glibc/2.44.3+r6"}, now - std::chrono::hours(48)};
    const Payloads after{{"xim-x-glibc/2.44.3+r6"}, now};
    expect(made_against(entry, entry / "a.o", before)) << "made after the payload was put in place";
    expect(!made_against(entry, entry / "a.o", after)) << "made before it";
    expect(!made_against(entry, entry / "gone.o", before));
    expect(made_against(entry, entry / "a.o", {{}, now})) << "no payload was packaged again";
}};

UTest payloads_join{"EntryPayloads/ThePayloadsOfAnEntryAreThoseOfAllItReads", [] {
    Payloads all{{"b/1+r1"}, now - std::chrono::hours(2)};
    all.join({{"a/1+r2", "b/1+r1"}, now});
    expect(all.words == std::vector<std::string>{"a/1+r2", "b/1+r1"} && all.since == now);
}};
