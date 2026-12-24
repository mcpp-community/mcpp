import std;
import mcpplibs.mtest;
import mcpp.libs.contents;

using namespace mcpplibs::mtest;

UTest the_rest_of_a_stream{"Contents/TheRestOfAStream", [] {
    for (const std::size_t size : {0uz, 1uz, 16383uz, 16384uz, 16385uz, 100000uz}) {
        std::string text(size, 'x');
        if (size) text.back() = '\n';
        std::istringstream in("one\n" + text);
        std::string first;
        std::getline(in, first);
        expect(mcpp::libs::contents(in) == text) << size;
    }
}};

UTest a_stream_that_did_not_open_is_empty{"Contents/AStreamThatDidNotOpenIsEmpty", [] {
    std::ifstream in(std::filesystem::temp_directory_path() / "mcpp-no-such-file");
    expect(mcpp::libs::contents(in).empty());
}};
