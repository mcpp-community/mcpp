import std;
import mcpplibs.mtest;
import nlohmann.json;
import mcpp.libs.json_fields;

using namespace mcpplibs::mtest;

// SUBSYSTEM-LEVEL: the one reading of the JSON other programs write and the one escaping of the
// JSON mcpp writes as text. A field is read only with the type asked for and never throws;
// escaping is the library's, and text that is not UTF-8 is replaced rather than refused.

namespace jf = mcpp::libs::json_fields;

UTest a_field_is_read_with_its_type{"JsonFields/AFieldIsReadWithItsType", [] {
    const auto j = nlohmann::json::parse(R"({"kind":"error","message":"a\nb","percent":42.5,"started":true})");
    expect(eq(jf::text(j, "kind"), std::string("error")));
    expect(eq(jf::text(j, "message"), std::string("a\nb"))) << "an escape is decoded";
    expect(fatal(jf::number(j, "percent").has_value()));
    expect(eq(*jf::number(j, "percent"), 42.5));
    expect(jf::flag(j, "started"));
    // Another type, no such key, not an object: the empty answer, no exception.
    expect(eq(jf::text(j, "percent"), std::string{}));
    expect(!jf::number(j, "kind").has_value());
    expect(!jf::flag(j, "missing"));
    const auto discarded = nlohmann::json::parse("not json", nullptr, false);
    expect(eq(jf::text(discarded, "kind"), std::string{}));
    expect(eq(jf::text(nlohmann::json::array({1, 2}), "kind"), std::string{}));
}};

UTest a_string_is_escaped_as_the_library_writes_it{"JsonFields/AStringIsEscapedAsTheLibraryWritesIt", [] {
    expect(eq(jf::escaped("plain"), std::string("plain")));
    expect(eq(jf::escaped("q\"b\\n\nt\t\x01"), std::string("q\\\"b\\\\n\\nt\\t\\u0001")));
    expect(eq(jf::escaped("C:\\x\\y"), std::string("C:\\\\x\\\\y")));
    // Bytes that are not UTF-8 are replaced, and what is written parses back.
    const auto bad = jf::escaped(std::string("a\xff" "b"));
    const auto back = nlohmann::json::parse("\"" + bad + "\"", nullptr, false);
    expect(fatal(back.is_string()));
    expect(eq(back.get<std::string>(), std::string("a\xef\xbf\xbd" "b")));
}};

UTest a_string_at_a_path_is_read_no_further_than_it{"JsonFields/AStringAtAPathIsReadNoFurtherThanIt", [] {
    // What follows the answer is no JSON: reading on would meet it.
    expect(eq(jf::text_at(R"({"a": {"glibc": "no"}, "b": [{"runtime": {"glibc": "no"}}], "runtime": {"x": 1, "glibc": "2.44"}, !!)", {"runtime", "glibc"}),
              std::string("2.44")));
    expect(eq(jf::text_at(R"({"mirror": "CN", !!)", {"mirror"}), std::string("CN")));
    // Where the path ends without a string, it is not read on either.
    for (const std::string_view text : {R"({"runtime": {"musl": "1.2"}, "runtime": {"glibc": "2.44"}})", R"({"runtime": "glibc", "x": {"glibc": "2.44"}})",
                                        R"({"runtime": ["glibc", {"glibc": "2.44"}]})", R"({"runtime": {"glibc": {"glibc": "2.44"}}})",
                                        R"({"runtime": {"glibc": 2}})", R"([{"runtime": {"glibc": "2.44"}}])", R"("glibc")", "{", ""})
        expect(eq(jf::text_at(text, {"runtime", "glibc"}), std::string{})) << text;
}};
