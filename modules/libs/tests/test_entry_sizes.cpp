// mcpp.libs.entry_sizes: what an entry's files held when it was written, by size (mcpp#1132).
import std;
import mcpplibs.mtest;
import mcpp.libs.entry_sizes;

using namespace mcpplibs::mtest;
namespace fs = std::filesystem;
namespace sizes = mcpp::libs::entry_sizes;

namespace {
void write(const fs::path& file, std::string_view text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}
using names = std::vector<std::string>;
}  // namespace

UTest a_file_cut_short_is_damaged{"EntrySizes/AFileCutShortIsDamaged", [] {
    const auto entry = temp_dir() / "entry";
    write(entry / "obj/a.o", "object a");
    write(entry / "obj/b.o", "object b");
    const names files{"obj/a.o", "obj/b.o"};
    sizes::state(entry, files);
    expect(sizes::damaged(entry, files).empty());
    write(entry / "obj/a.o", "");
    write(entry / "obj/b.o", "object");
    expect(sizes::damaged(entry, files) == files);
    fs::remove(entry / "obj/b.o");
    expect(sizes::damaged(entry, files) == files);
}};

UTest a_file_no_statement_names_must_hold_something{"EntrySizes/AFileNoStatementNamesMustHoldSomething", [] {
    const auto entry = temp_dir() / "entry";
    write(entry / "bin/tool", "a program");
    write(entry / "bin/empty", "");
    // An entry an earlier mcpp wrote, and one whose statement was itself cut short.
    const names files{"bin/tool", "bin/empty"};
    expect(sizes::damaged(entry, files) == names{"bin/empty"});
    write(entry / "sizes", "bin/tool\t9\nbin/empt");
    expect(sizes::damaged(entry, files) == names{"bin/empty"});
    // A file that was empty when it was stated is whole.
    sizes::state(entry, files);
    expect(sizes::damaged(entry, files).empty());
}};

UTest a_file_outside_the_entry_is_named_by_its_path{"EntrySizes/AFileOutsideTheEntryIsNamedByItsPath", [] {
    const auto entry = temp_dir() / "record";
    const auto written = temp_dir() / "out/generated.c";
    fs::create_directories(entry);
    write(written, "int x;\n");
    const names files{written.string()};
    sizes::state(entry, files);
    expect(sizes::damaged(entry, files).empty());
    write(written, "int");
    expect(sizes::damaged(entry, files) == files);
}};
