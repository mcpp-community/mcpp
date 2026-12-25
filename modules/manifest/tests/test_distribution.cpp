import std;
import mcpplibs.mtest;
import mcpp.libs.toml;
import mcpp.manifest.distribution;

using namespace mcpplibs::mtest;
using mcpp::manifest::parse_range;

// `[distribution]` of a library package (SPEC-014 §4.9), as a consumer's build reads it.

UTest a_range_holds_by_its_numbers{"Distribution/ARangeHoldsByItsNumbers", [] {
    struct Case { std::string_view range, value; bool holds; };
    for (auto const& c : std::initializer_list<Case>{
             {"glibc >=2.38", "2.38", true},          {"glibc >=2.38", "2.41", true},
             {"glibc >=2.38", "2.9", false},          {"foo >=1.2 <2", "1.2.0", true},
             {"foo >=1.2 <2", "1.10", true},          {"foo >=1.2 <2", "2.0.0", false},
             {"foo >=1.0 <2", "1", true},             {"msvc >=19.44", "19.44.35207", true},
             {"libokrt >=1.2", "1.1.4", false},       {"libokrt >=1.2", "2.0.0", true},
             {"msvc-crt ==md", "md", true},           {"msvc-crt ==md", "mt", false},
             {"c++ >=17", "23", true},                {"c++ >=23", "20", false},
             {"macos >=13.0", "13", true},            {"glibc >=2.38", "", false}})
        expect(parse_range(c.range).holds(c.value) == c.holds) << c.range << " and '" << c.value << "'";
}};

UTest a_text_that_is_no_range_holds_for_nothing{"Distribution/ATextThatIsNoRangeHoldsForNothing", [] {
    for (std::string_view text : {"glibc", "glibc 2.38", "glibc ~2.38", ""}) {
        const auto range = parse_range(text);
        expect(range.bounds.empty()) << text;
        expect(!range.holds("2.38")) << text;
        expect(eq(range.text, std::string(text)));
    }
}};

UTest the_table_is_read{"Distribution/TheTableIsRead", [] {
    auto doc = mcpp::libs::toml::parse(R"([distribution]
format        = 1
source        = "compat.zlib@1.3.2"
features      = ["a"]
dependencies  = []

[distribution.legs."x86_64-linux-gnu/libstdcxx"]
built    = "gcc 15.1.0"
requires = ["glibc >=2.38", "libstdc++ >=15"]

[distribution.interface]
leg          = "openkal"
include_dirs = ["interface-c"]
sources      = ["interface-c/src/z.c"]
images       = ["shared/libz.okso"]
carrier      = { name = "openkal-run", version = "^0.10.0", features = ["carried"] }
complete_on  = ["linux", "macos"]
compilers    = ["gcc", "clang"]
)");
    expect(fatal(doc.has_value()));
    const auto d = mcpp::manifest::read_distribution(*doc->get_table("distribution"));
    expect(fatal(d.has_value()));
    expect(eq(d->format, 1));
    expect(eq(d->source, std::string("compat.zlib@1.3.2")));
    expect(fatal(d->leg("x86_64-linux-gnu/libstdcxx") != nullptr));
    expect(eq(d->leg("x86_64-linux-gnu/libstdcxx")->requires_.size(), 2u));
    expect(d->leg("x86_64-openkal") == nullptr);
    expect(fatal(d->interface.has_value()));
    expect(eq(d->interface->images, std::vector<std::string>{"shared/libz.okso"}));
    expect(eq(d->interface->carrierName, std::string("openkal-run")));
    expect(eq(d->interface->carrierFeatures, std::vector<std::string>{"carried"}));
    expect(eq(d->interface->completeOn, std::vector<std::string>{"linux", "macos"}));
}};

UTest a_later_format_is_only_its_number{"Distribution/ALaterFormatIsOnlyItsNumber", [] {
    auto doc = mcpp::libs::toml::parse("[distribution]\nformat = 2\nsource = \"a@1\"\n");
    expect(fatal(doc.has_value()));
    const auto d = mcpp::manifest::read_distribution(*doc->get_table("distribution"));
    expect(fatal(d.has_value()));
    expect(eq(d->format, 2));
    expect(d->source.empty());
}};

UTest an_interface_without_its_images_is_refused{"Distribution/AnInterfaceWithoutItsImagesIsRefused", [] {
    auto doc = mcpp::libs::toml::parse("[distribution]\nformat = 1\n[distribution.interface]\nleg = \"openkal\"\n");
    expect(fatal(doc.has_value()));
    expect(!mcpp::manifest::read_distribution(*doc->get_table("distribution")).has_value());
}};
