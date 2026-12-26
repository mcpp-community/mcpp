// mcpp.libs.cache_size — the grammar of [cache] max_size (mcpp#1153).
import std;
import mcpplibs.mtest;
import mcpp.libs.cache_size;

using namespace mcpplibs::mtest;
namespace cs = mcpp::libs::cache_size;

UTest infinity_and_none_are_the_two_keywords{"CacheSize/InfinityAndNoneAreTheTwoKeywords", [] {
    const auto unlimited = cs::parse("Infinity");
    expect(fatal(unlimited.has_value())) << unlimited.error();
    expect(unlimited->kind == cs::Kind::Unlimited);
    const auto disabled = cs::parse("None");
    expect(fatal(disabled.has_value())) << disabled.error();
    expect(disabled->kind == cs::Kind::Disabled);
}};

UTest a_size_is_bytes_or_bits_by_the_case_of_b{"CacheSize/ASizeIsBytesOrBitsByTheCaseOfB", [] {
    const auto mib = cs::parse("20MiB");
    expect(fatal(mib.has_value())) << mib.error();
    expect(mib->kind == cs::Kind::Limited);
    expect(eq(mib->bytes, std::uintmax_t{20} * 1024 * 1024));
    const auto mibit = cs::parse("20Mib");
    expect(fatal(mibit.has_value())) << mibit.error();
    expect(eq(mibit->bytes, std::uintmax_t{20} * 1024 * 1024 / 8));
    expect(eq(cs::parse("20miB")->bytes, std::uintmax_t{20} * 1024 * 1024));
    expect(eq(cs::parse("20mib")->bytes, std::uintmax_t{20} * 1024 * 1024 / 8));
    expect(eq(cs::parse("512B")->bytes, std::uintmax_t{512}));
    expect(eq(cs::parse("8b")->bytes, std::uintmax_t{1}));
    expect(eq(cs::parse("1GiB")->bytes, std::uintmax_t{1024} * 1024 * 1024));
}};

UTest everything_else_is_refused{"CacheSize/EverythingElseIsRefused", [] {
    for (auto text : {"", "0", "0B", "1b", "20", "20G", "20Gi", "20XB", "Infinity ", " infinity",
                      "NONE", "none", "-1GiB", "1.5GiB", "1 GiB", "20Ki"}) {
        const auto r = cs::parse(text);
        expect(fatal(!r.has_value())) << text << " was accepted";
        expect(r.error().contains("[cache] max_size")) << r.error();
    }
}};
