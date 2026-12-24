import std;
import mcpplibs.mtest;
import mcpp.libs.contents;

using namespace mcpplibs::mtest;

UTest the_rest_of_a_stream{"Contents/TheRestOfAStream", [] {
    const auto file = std::filesystem::temp_directory_path() / std::format("mcpp-contents-{}", std::random_device{}());
    for (const std::size_t size : {0uz, 1uz, 16383uz, 16384uz, 16385uz, 100000uz}) {
        std::string text(size, 'x');
        if (size) text.back() = '\n';
        std::ofstream(file, std::ios::binary) << "one\n" << text;
        std::istringstream kept("one\n" + text);
        std::ifstream read(file, std::ios::binary);
        for (std::istream* in : {static_cast<std::istream*>(&kept), static_cast<std::istream*>(&read)}) {
            std::string first;
            std::getline(*in, first);
            expect(mcpp::libs::contents(*in) == text) << size;
        }
    }
    std::filesystem::remove(file);
}};

// A pipe cannot say where it ends.
UTest a_stream_without_positions_is_read_to_its_end{"Contents/AStreamWithoutPositionsIsReadToItsEnd", [] {
    struct Counted final : std::streambuf {
        std::size_t left = 100000;
        char now = 0;
        int_type underflow() override {
            if (left == 0) return traits_type::eof();
            now = static_cast<char>('a' + --left % 26);
            setg(&now, &now, &now + 1);
            return traits_type::to_int_type(now);
        }
    } counted;
    std::istream in(&counted);
    const auto text = mcpp::libs::contents(in);
    expect(eq(text.size(), 100000uz));
    expect(text.starts_with("dcba") && text.ends_with("cba")) << text.substr(0, 8);
}};

UTest a_stream_that_did_not_open_is_empty{"Contents/AStreamThatDidNotOpenIsEmpty", [] {
    std::ifstream in(std::filesystem::temp_directory_path() / "mcpp-no-such-file");
    expect(mcpp::libs::contents(in).empty());
}};
