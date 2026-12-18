// A provided format's products where `mcpp pack -o` names them (src/pack/dispatch.cppm,
// `collect_products`). `-o <file>` with one product writes it under that name; the okb a
// release packs with `-o dist/mcpp-<version>.okb` stayed in target/dist/ before, and dist/
// had nothing. A format that wrote several products is refused, naming the directory form.
import std;
import mcpplibs.mtest;
import mcpp.pack.dispatch;

using namespace mcpplibs::mtest;
namespace fs = std::filesystem;

namespace {

struct Room {
    fs::path root;
    Room() {
        root = fs::temp_directory_path() / std::format("mcpp-pack-dispatch-{}",
                   std::chrono::steady_clock::now().time_since_epoch().count());
        fs::create_directories(root / "dist");
    }
    ~Room() { std::error_code ec; fs::remove_all(root, ec); }
    void write(const fs::path& rel, std::string_view text) const {
        fs::create_directories((root / rel).parent_path());
        std::ofstream(root / rel, std::ios::binary) << text;
    }
    std::function<fs::path(const std::string&)> absolute() const {
        return [r = root](const std::string& p) { return r / "dist" / p; };
    }
};

std::string read(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

} // namespace

UTest the_one_product_takes_the_file_name{"PackDispatch/OutputFileNamesTheOneProduct", [] {
    Room room;
    room.write("dist/app-1.0.okb", "okb bytes");
    const mcpp::pack::SubmittedProducts submitted{{"app-1.0.okb"}, {}};
    const auto out = room.root / "release" / "app-1.0-renamed.okb";
    auto got = mcpp::pack::collect_products("okb", submitted, room.absolute(), false, {}, out);
    expect(fatal(got.has_value())) << (got ? "" : got.error());
    expect(got->reported.size() == 1u);
    expect(got->reported.front() == out.lexically_normal()) << got->reported.front().string();
    expect(read(out) == "okb bytes") << "the product was not copied under the name -o gave";
    expect(!fs::exists(room.root / "release" / "app-1.0.okb")) << "the copy kept the product's own name too";
}};

UTest the_product_already_there_is_kept{"PackDispatch/OutputFileThatIsTheProductIsKept", [] {
    Room room;
    room.write("dist/app-1.0.okb", "okb bytes");
    const mcpp::pack::SubmittedProducts submitted{{"app-1.0.okb"}, {}};
    auto got = mcpp::pack::collect_products("okb", submitted, room.absolute(), false, {},
                                            room.root / "dist" / "app-1.0.okb");
    expect(fatal(got.has_value())) << (got ? "" : got.error());
    expect(read(room.root / "dist" / "app-1.0.okb") == "okb bytes");
}};

UTest several_products_refuse_one_file{"PackDispatch/OutputFileWithSeveralProductsIsRefused", [] {
    Room room;
    room.write("dist/app.js", "script");
    room.write("dist/app.html", "page");
    const mcpp::pack::SubmittedProducts submitted{{"app.js", "app.html"}, {}};
    auto got = mcpp::pack::collect_products("web", submitted, room.absolute(), false, {},
                                            room.root / "release" / "app.html");
    expect(fatal(!got.has_value())) << "-o naming one file accepted two products";
    expect(got.error().contains("-o <directory>/")) << got.error();
}};
