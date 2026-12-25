import std;
import mcpplibs.mtest;
import mcpp.build.carried_files;
import mcpp.pack.image_interface;
import mcpp.toolchain.triple;

using namespace mcpplibs::mtest;
using namespace mcpp::pack;

// The interface of a library's images (SPEC-014 §6.1): what its generator answers, and the object by
// which a program carries files.

namespace {

InterfaceRequest request() {
    return { .package = "compat.zlib", .version = "1.3.2",
             .legs = {{ .dir = "x86_64-openkal", .triple = "x86_64-openkal", .arch = "x86_64",
                        .image = "shared/libz.okso" }} };
}

std::uint64_t number(std::string_view bytes, std::size_t at, std::size_t size) {
    std::uint64_t out = 0;
    for (std::size_t i = 0; i < size; ++i) out |= std::uint64_t(static_cast<unsigned char>(bytes[at + i])) << (8 * i);
    return out;
}

} // namespace

UTest an_answer_is_what_the_manifest_states{"ImageInterface/AnAnswerIsWhatTheManifestStates", [] {
    const auto made = read_image_interface(R"({
        "kind": "mcpp.interface-result", "version": 1, "later": "ignored",
        "include_dirs": ["."], "sources": ["src/z.c"],
        "carrier": { "name": "openkal-run", "version": "^0.10.0", "features": ["carried"] },
        "library": { "name": "z-c", "sources": ["library/z.cpp"], "cxxflags": ["-fno-access-control"] },
        "compilers": ["gcc", "clang"], "systems": ["linux", "macos", "windows"],
        "missing": [ { "name": "gzdopen", "at": "zlib.h:1345", "why": "a file descriptor", "systems": ["windows"] } ] })",
        request());
    expect(fatal(made.has_value()));
    expect(eq(made->stated.leg, std::string("openkal")));
    expect(eq(made->stated.includeDirs, std::vector<std::string>{"interface-c"}));
    expect(eq(made->stated.sources, std::vector<std::string>{"interface-c/src/z.c"}));
    expect(eq(made->stated.images, std::vector<std::string>{"shared/libz.okso"}));
    expect(eq(made->stated.completeOn, std::vector<std::string>{"linux", "macos"}));
    expect(eq(made->stated.compilers, std::vector<std::string>{"gcc", "clang"}));
    expect(eq(made->libraryName, std::string("z-c")));
    expect(eq(interface_report(*made),
              std::vector<std::string>{"not used on windows: it lacks gzdopen: a file descriptor"}));
    const auto more = read_image_interface(R"({
        "kind": "mcpp.interface-result", "version": 1, "sources": ["src/z.c"], "systems": ["linux"],
        "carrier": { "name": "c", "version": "1" }, "left_out": [ { "header": "w.h", "why": "'windows.h' file not found" } ],
        "missing": [ { "name": "a", "at": "z.h:1", "why": "w" }, { "name": "b", "at": "z.h:2", "why": "w" },
                     { "name": "c", "at": "z.h:3", "why": "w" }, { "name": "d", "at": "z.h:4", "why": "w" } ] })", request());
    expect(fatal(more.has_value()));
    expect(eq(interface_report(*more),
              std::vector<std::string>{"not used on any system: it lacks 4: a, b, c, ...",
                                       "without headers that no program can include alone: w.h: 'windows.h' file not found"}));
}};

UTest an_absence_everywhere_leaves_no_system{"ImageInterface/AnAbsenceEverywhereLeavesNoSystem", [] {
    const auto made = read_image_interface(R"({
        "kind": "mcpp.interface-result", "version": 1, "sources": ["src/z.c"], "systems": ["linux", "macos"],
        "carrier": { "name": "c", "version": "1" }, "missing": [ { "name": "f", "at": "z.h:1", "why": "w" } ] })", request());
    expect(fatal(made.has_value()));
    expect(made->stated.completeOn.empty());
}};

UTest an_answer_outside_its_directory_is_refused{"ImageInterface/AnAnswerOutsideItsDirectoryIsRefused", [] {
    for (std::string_view source : {"../z.c", "/etc/passwd", "src/../../z.c"}) {
        const auto made = read_image_interface(std::format(R"({{
            "kind": "mcpp.interface-result", "version": 1, "sources": ["{}"], "systems": [],
            "carrier": {{ "name": "c", "version": "1" }} }})", source), request());
        expect(!made.has_value()) << source;
    }
}};

UTest another_answer_is_refused{"ImageInterface/AnotherAnswerIsRefused", [] {
    for (std::string_view text : {"", "{}", R"({"kind": "mcpp.interface-result", "version": 2})",
                                  R"({"kind": "mcpp.interface-result", "version": 1})"})
        expect(!read_image_interface(text, request()).has_value()) << text;
}};

UTest carried_files_lie_in_one_block{"CarriedFiles/TheyLieInOneBlock", [] {
    const auto dir = std::filesystem::temp_directory_path()
                   / std::format("mcpp-carried-{}", std::chrono::steady_clock::now().time_since_epoch().count());
    std::filesystem::create_directories(dir);
    struct Cleanup { std::filesystem::path at; ~Cleanup() { std::error_code ec; std::filesystem::remove_all(at, ec); } }
        cleanup{dir};
    const std::vector<std::pair<std::string, std::string>> contents{{"libz.okso", "first"}, {"librt-1.okso", std::string(40, 'x')}};
    std::vector<mcpp::build::CarriedFile> files;
    for (auto const& [name, text] : contents) {
        std::ofstream(dir / name, std::ios::binary) << text;
        files.push_back({name, dir / name});
    }
    for (std::string_view target : {"x86_64-linux-gnu", "aarch64-linux-musl", "x86_64-windows-msvc", "aarch64-macos"}) {
        const auto object = mcpp::build::carried_files_object(files, *mcpp::toolchain::triple::parse(target));
        expect(fatal(object.has_value())) << target;
        const auto at = object->find(std::string("\1\0\0\0\2\0\0\0", 8) + std::string("\x38\0\0\0", 4));
        expect(fatal(at != std::string::npos)) << target;
        for (std::size_t i = 0; i < contents.size(); ++i) {
            const auto entry = at + 8 + 24 * i;
            const auto name = at + number(*object, entry, 8), bytes = at + number(*object, entry + 8, 8);
            expect(eq(std::string(object->c_str() + name), contents[i].first)) << target;
            expect(eq(object->substr(bytes, number(*object, entry + 16, 8)), contents[i].second)) << target;
            expect(eq((bytes - at) % 16, 0u)) << target;
        }
        expect(object->contains(mcpp::build::kCarriedFilesSymbol)) << target;
    }
    expect(!mcpp::build::carried_files_object(files, *mcpp::toolchain::triple::parse("wasm32-emscripten")).has_value());
}};
