import std;
import mcpplibs.mtest;
import mcpp.build.test_select;

using namespace mcpplibs::mtest;

// SPEC-017 P4.4: a pattern of `mcpp test` is a program's name, a wildcard over
// whole names, or a part of one (mcpp#1137).

namespace sel = mcpp::build::test_select;

namespace {
using Words = std::vector<std::string>;
const Words kPrograms{"io", "asio", "unit", "unit_more"};
bool selected(Words patterns, std::string_view name) {
    return sel::selects(sel::settled(std::move(patterns), kPrograms), name);
}
}  // namespace

UTest a_programs_name_selects_it_and_its_parts{"TestSelect/AProgramsNameSelectsItAndItsParts", [] {
    expect(selected({"io"}, "io"));
    expect(!selected({"io"}, "asio"));
    expect(selected({"unit"}, "unit/test_a"));
    expect(!selected({"unit"}, "unit_more") && !selected({"unit"}, "unit_more/test_a"));
}};

UTest a_wildcard_matches_the_whole_name{"TestSelect/AWildcardMatchesTheWholeName", [] {
    expect(selected({"*io"}, "asio") && selected({"*io"}, "io"));
    expect(!selected({"*io"}, "ion"));
    expect(selected({"unit/*"}, "unit/test_a") && !selected({"unit/*"}, "unit"));
}};

UTest any_other_pattern_is_a_part_of_a_name{"TestSelect/AnyOtherPatternIsAPartOfAName", [] {
    expect(selected({"nit"}, "unit") && selected({"test_a"}, "unit/test_a"));
    expect(!selected({"nit"}, "io"));
}};

UTest an_exclusion_reads_as_its_pattern_does{"TestSelect/AnExclusionReadsAsItsPatternDoes", [] {
    expect(!selected({"!io"}, "io") && selected({"!io"}, "asio"));
    expect(!selected({"!*io"}, "asio") && selected({"!*io"}, "unit"));
    expect(selected({"unit", "!test_a"}, "unit/test_b") && !selected({"unit", "!test_a"}, "unit/test_a"));
}};

UTest settling_twice_changes_nothing_and_a_message_shows_what_was_written{"TestSelect/SettlingTwiceChangesNothing", [] {
    const auto once = sel::settled({"io", "!unit", "nit"}, kPrograms);
    expect(eq(sel::settled(once, kPrograms), once));
    expect(eq(sel::text(once), std::string("io !unit nit")));
    expect(eq(sel::exactly(kPrograms).front(), std::string("=io")));
}};
