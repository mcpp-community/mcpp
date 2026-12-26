// A library package used by the interface of its images (SPEC-014 §4.10; design 2026-12-25, sections
// 9 and 14): a program of this system compiles what the package generated, the images travel in the
// program or beside it, and the run-time they need is that of the platform of their target. The
// packages here are written as `mcpp pack` writes them. Their images hold no code, and the library
// that would load them is the test's own (`carrier`), which tells what the program was given.
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

#if defined(__aarch64__) || defined(_M_ARM64)
constexpr std::string_view host_arch = "aarch64";
#else
constexpr std::string_view host_arch = "x86_64";
#endif

std::string this_system() { return s::on_windows() ? "windows" : s::on_macos() ? "macos" : "linux"; }

// What a build reads of an image: an ELF library that names those it needs.
std::string image(const std::vector<std::string>& needs = {}) {
    std::string names(1, '\0'), bytes(0x200, '\0');
    const auto put = [&](std::size_t at, std::uint64_t value, int size) {
        for (int i = 0; i < size; ++i) bytes[at + static_cast<std::size_t>(i)] = static_cast<char>(value >> (8 * i));
    };
    const auto segment = [&](std::size_t at, std::uint64_t type, std::uint64_t from, std::uint64_t size) {
        put(at, type, 4), put(at + 8, from, 8), put(at + 16, from, 8), put(at + 32, size, 8), put(at + 40, size, 8);
    };
    std::vector<std::pair<std::uint64_t, std::uint64_t>> entries;
    for (const auto& n : needs) entries.emplace_back(1, names.size()), names += n + '\0';
    entries.insert(entries.end(), {{5, 0x200}, {10, names.size()}, {0, 0}});
    bytes.replace(0, 7, "\x7f" "ELF\2\1\1");
    bytes.replace(9, 7, "OPENKAL");   // as openkal marks an image, which the system's loader refuses
    put(0x10, 3, 2), put(0x12, host_arch == "aarch64" ? 183 : 62, 2), put(0x14, 1, 4), put(0x20, 0x40, 8);
    put(0x34, 0x40, 2), put(0x36, 0x38, 2), put(0x38, 2, 2);
    segment(0x40, 1, 0, 0x200 + names.size());
    segment(0x78, 2, 0x100, 16 * entries.size());
    for (std::size_t i = 0; i < entries.size(); ++i) put(0x100 + 16 * i, entries[i].first, 8), put(0x108 + 16 * i, entries[i].second, 8);
    return bytes + names;
}

void write_binary(const fs::path& file, std::string_view bytes) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary | std::ios::trunc).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

constexpr std::string_view carrier_h = R"(#ifdef __cplusplus
extern "C" {
#endif
int carrier_images(void);                      /* how many files the program carries */
long long carrier_size(const char* name);      /* of one of them, or -1 */
#ifdef __cplusplus
}
#endif
)";
constexpr std::string_view carrier_c = R"(#include "carrier.h"
#include <string.h>
#ifndef MCPP_FEATURE_CARRIED
#error "the interface asks for the feature `carried'"
#endif
extern const unsigned char mcpp_carried_files[];
static unsigned long long number(const unsigned char* p, int size) {
    unsigned long long n = 0;
    while (size-- > 0) n = n << 8 | p[size];
    return n;
}
int carrier_images(void) { return number(mcpp_carried_files, 4) == 1 ? (int)number(mcpp_carried_files + 4, 4) : -1; }
long long carrier_size(const char* name) {
    for (int i = 0; i < carrier_images(); ++i) {
        const unsigned char* file = mcpp_carried_files + 8 + 24 * i;
        const unsigned char* bytes = mcpp_carried_files + number(file + 8, 8);
        if (strcmp((const char*)mcpp_carried_files + number(file, 8), name) != 0) continue;
        return bytes[0] == 0x7f && (bytes - mcpp_carried_files) % 16 == 0 ? (long long)number(file + 16, 8) : -2;
    }
    return -1;
}
)";
constexpr std::string_view carrier_manifest =
    "[package]\nname    = \"carrier\"\nversion = \"1.2.0\"\n\n[build]\ninclude_dirs = [\"include\"]\n\n[features]\ncarried = {}\n";

void write_carrier(const fs::path& dir) {
    s::project(dir, {{"mcpp.toml", carrier_manifest}, {"include/carrier.h", carrier_h}, {"src/carrier.c", carrier_c}});
}

struct stated {
    std::string name, version = "1.0.0";
    std::vector<std::string> needs;                                    // of its image
    std::string dependencies;                                          // lines of [dependencies]
    std::string requires_;                                             // of the leg of its images
    std::string complete_on = R"(["linux", "macos", "windows"])";
    std::string more;                                                  // of the interface
};

// The tables an interface adds to a library package, and its files: `<name>_size` is the size of the
// image that the program carries.
std::string write_interface(const fs::path& dir, const stated& p) {
    const s::project files(dir, {});
    files.write("interface-c/" + p.name + ".h", std::format("#ifdef __cplusplus\nextern \"C\"\n#endif\nlong long {}_size(void);\n", p.name));
    files.write("interface-c/src/" + p.name + ".c",
                std::format("#include \"{0}.h\"\n#include <carrier.h>\nlong long {0}_size(void) {{ return carrier_size(\"lib{0}.okso\"); }}\n", p.name));
    write_binary(dir / std::format("lib/{}-openkal/shared/lib{}.okso", host_arch, p.name), image(p.needs));
    return std::format("\n[distribution.legs.\"{0}-openkal\"]\nbuilt    = \"clang 23.1.3\"\nrequires = [{1}]\n\n"
                       "[distribution.interface]\nleg          = \"openkal\"\ninclude_dirs = [\"interface-c\"]\nsources      = [\"interface-c/src/{2}.c\"]\n"
                       "images       = [\"shared/lib{2}.okso\"]\ncarrier      = {{ name = \"carrier\", version = \"^1.0.0\", features = [\"carried\"] }}\n"
                       "complete_on  = {3}\n{4}",
                       host_arch, p.requires_, p.name, p.complete_on, p.more);
}

// A package whose only leg is of images. What its source requires of the target's layers and of its ABI is the images'
// target's to supply, and is not asked of a program of this system.
void write_package(const fs::path& dir, const stated& p) {
    const auto interface = write_interface(dir, p);
    s::project(dir, {{"mcpp.toml", std::format("[package]\nname     = \"{0}\"\nversion  = \"{1}\"\nrequires = [\"mcpp:c-abi=tiny\"]\nrequires_abi = {{ threads = true }}\n\n"
                                               "[build]\nsources      = []\ninclude_dirs = [\"include\"]\n\n"
                                               "[dependencies]\n{2}\n[runtime]\nartifacts = [\n  {{ abi = \"{3}-openkal\", role = \"shared-library\", "
                                               "path = \"lib/{3}-openkal/shared/lib{0}.okso\", provenance = \"mcpp-pack@2026.12.26.1\" }},\n]\n\n"
                                               "[distribution]\nformat = 1\nsource = \"{0}@{1}\"\n{4}", p.name, p.version, p.dependencies, host_arch, interface)},
                     {"include/" + p.name + ".h", "#error \"a program of this system was given the headers of the images' own target\"\n"}});
}

std::string app_manifest(std::string_view dependencies, std::string_view more = "") {
    return std::format("[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[dependencies]\n"
                       "carrier = {{ path = \"../carrier\", override = true }}\n{}\n{}", dependencies, more);
}

constexpr std::string_view counts_main = R"(#include <carrier.h>
#include <counts.h>
#include <cstdio>
int main() { std::printf("images: %d, counts: %lld\n", carrier_images(), counts_size()); }
)";

// The files beside the program of the newest build.
bool beside(const s::project& app, std::string_view name) {
    const auto program = s::newest_file(app.at("target"), s::exe("app"));
    return program && fs::is_regular_file(program->parent_path() / name);
}

E2E interfaces{"interfaces", s::home_fixture, timeout{std::chrono::minutes{10}}, [] {
    "a program uses a library of images by its interface, and carries or accompanies them"_test = [] {
        const auto tmp = s::case_dir();
        write_carrier(tmp / "carrier");
        write_package(tmp / "counts", {.name = "counts"});
        const auto size = image().size();
        s::project app(tmp / "app", {{"mcpp.toml", app_manifest("counts = { path = \"../counts\" }")},
                                     {"src/main.cpp", counts_main},
                                     {"tests/carries.cpp", "#include <counts.h>\nint main() { return counts_size() > 0 ? 0 : 1; }\n"}});
        auto r = app.mcpp({"run"});
        expect(fatal(e2e::succeeded(r))) << "the program did not build or run\n" << s::text(r);
        expect(e2e::contains(r.out, std::format("images: 1, counts: {}", size))) << s::text(r);
        expect(e2e::contains(s::text(r), "counts 1.0.0  openkal image, carried in the program")) << s::text(r);
        expect(!beside(app, "libcounts.okso")) << "an image that the program carries lies beside it too";
        // A test is a program of its own, and carries them itself.
        r = app.mcpp({"test"});
        expect(e2e::succeeded(r)) << "a test has no image\n" << s::text(r);

        // The shared form is files beside the program, which carries none of them.
        app.write("mcpp.toml", app_manifest("counts = { path = \"../counts\", linkage = \"shared\" }"));
        r = app.mcpp({"run"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(e2e::contains(r.out, "images: 0, counts: -1")) << s::text(r);
        expect(e2e::contains(s::text(r), "counts 1.0.0  openkal image, beside the program")) << s::text(r);
        expect(beside(app, "libcounts.okso")) << "the image was not placed beside the program";
        // A pack carries it beside the program, and traces nothing of it: the carrier opens it.
        r = app.mcpp({"pack", "--mode", "vendored", "--pkg-format", "dir", "-o", (tmp / "packed").string()});
        expect(e2e::succeeded(r)) << "a program with images beside it was not packed\n" << s::text(r);
        expect(!s::find_files(tmp / "packed", R"(libcounts\.okso)").empty()) << s::text(r);

        // An image that changed is carried anew.
        app.write("mcpp.toml", app_manifest("counts = { path = \"../counts\" }"));
        write_binary(tmp / std::format("counts/lib/{}-openkal/shared/libcounts.okso", host_arch), image() + "more");
        r = app.mcpp({"run"});
        expect(e2e::contains(r.out, std::format("images: 1, counts: {}", size + 4))) << s::text(r);
    };

    "a library of images finds those it uses as images, and their run-time by the platform"_test = [] {
        // `top` uses `counts`, and both need the run-time that the platform of their target names. A
        // program of `top` alone carries the three, `top`'s first.
        const auto tmp = s::case_dir();
        write_carrier(tmp / "carrier");
        write_package(tmp / "counts", {.name = "counts", .needs = {"libtinyrt.okso"}, .requires_ = "\"libtinyrt >=1.2 <2\""});
        write_package(tmp / "top", {.name = "top", .needs = {"libcounts.okso", "libtinyrt.okso"}, .dependencies = "counts = { path = \"../counts\" }\n"});
        const auto run_time = [&](std::string_view version) {
            s::project(tmp / "tinyrt", {{"mcpp.toml", std::format("[package]\nname     = \"tinyrt-dev\"\nversion  = \"{}\"\nprovides = [\"mcpp:c-abi=tiny\"]\n\n[build]\nsources = []\n\n"
                                                                  "[runtime]\nartifacts = [\n  {{ abi = \"{}-openkal\", role = \"shared-library\", path = \"lib/libtinyrt.okso\", provenance = \"tinyrt\" }},\n]\n",
                                                                  version, host_arch)}});
        };
        run_time("1.3.0");
        write_binary(tmp / "tinyrt/lib/libtinyrt.okso", image() + "run-time");
        s::project(tmp / "platform", {{"mcpp.toml", std::format("[package]\nname    = \"tiny-platform\"\nversion = \"0.1.0\"\n\n[platform]\ntargets = [\"{}-openkal\"]\nsysroot = {{ path = \"../tinyrt\" }}\n", host_arch)}});
        constexpr std::string_view platform = "[target.'cfg(os = \"openkal\")']\nplatform = { path = \"../platform\" }\n";
        s::project app(tmp / "app", {{"mcpp.toml", app_manifest("top = { path = \"../top\" }", platform)},
                                     {"src/main.cpp", R"(#include <carrier.h>
#include <top.h>
#include <cstdio>
int main() { std::printf("images: %d, top: %lld, run-time: %lld\n", carrier_images(), top_size(), carrier_size("libtinyrt.okso")); }
)"}});
        auto r = app.mcpp({"run"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(e2e::contains(r.out, std::format("images: 3, top: {}, run-time: {}", image({"libcounts.okso", "libtinyrt.okso"}).size(), image().size() + 8))) << s::text(r);

        // Beside the program lie all three.
        app.write("mcpp.toml", app_manifest("top = { path = \"../top\", linkage = \"shared\" }\ncounts = { path = \"../counts\", linkage = \"shared\" }", platform));
        r = app.mcpp({"run"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(e2e::contains(r.out, "images: 0,")) << s::text(r);
        for (const auto* name : {"libtop.okso", "libcounts.okso", "libtinyrt.okso"}) expect(beside(app, name)) << name;

        // A pack of the whole closure rewrites the search path of what the system's loader loads, and of no
        // image: `top`'s names two it needs, and arrives as it was.
        if (this_system() == "linux") {
            r = app.mcpp({"pack", "--mode", "self-contained", "--pkg-format", "dir", "-o", (tmp / "whole").string()});
            expect(e2e::succeeded(r)) << "a program with images beside it was not packed whole\n" << s::text(r);
            const auto carried = s::find_files(tmp / "whole", R"(libtop\.okso)");
            expect(!carried.empty()) << s::text(r);
            if (!carried.empty())
                expect(s::read_file(carried.front()) == image({"libcounts.okso", "libtinyrt.okso"})) << "pack rewrote an image";
        }

        // The run-time is held to the range that the images state.
        run_time("1.1.0");
        r = app.mcpp({"build"});
        expect(fatal(!r)) << "a run-time older than the images need was taken\n" << s::text(r);
        expect(e2e::contains(s::text(r), "counts@1.0.0 need libtinyrt >=1.2 <2, and this build's is tinyrt-dev@1.1.0")) << s::text(r);

        // One that the base does not have is named with the image that needs it.
        run_time("1.3.0");
        write_package(tmp / "counts", {.name = "counts", .needs = {"libother.okso"}});
        r = app.mcpp({"build"});
        expect(fatal(!r)) << s::text(r);
        expect(e2e::contains(s::text(r), "libcounts.okso needs libother.okso, which no package of this build has")) << s::text(r);
    };

    "a package that cannot serve this build by its interface is refused with the reason"_test = [] {
        const auto tmp = s::case_dir();
        write_carrier(tmp / "carrier");
        s::project app(tmp / "app", {{"mcpp.toml", app_manifest("counts = { path = \"../counts\" }")}, {"src/main.cpp", counts_main}});
        const auto refused = [&](std::string_view what, std::string_view why) {
            const auto r = app.mcpp({"build"});
            expect(!r) << what << " was accepted\n" << s::text(r);
            expect(e2e::contains(s::text(r), why)) << what << "\n" << s::text(r);
            expect(s::lacks(s::text(r), "#error")) << what << " was compiled\n" << s::text(r);
        };
        const auto others = s::on_linux() ? R"(["macos", "windows"])" : R"(["linux"])";
        write_package(tmp / "counts", {.name = "counts", .complete_on = others});
        refused("an interface that lacks something here", "its interface is not complete on " + this_system());
        write_package(tmp / "counts", {.name = "counts", .more = "compilers    = [\"another\"]\n"});
        refused("an interface for another compiler", "its interface is compiled by another, and this build uses ");
        write_package(tmp / "counts", {.name = "counts", .requires_ = "\"c++ >=99\""});
        refused("an interface of a later language level", "its interface is c++ >=99 and this build is c++");
        fs::remove_all(tmp / "counts/lib");
        write_package(tmp / "counts", {.name = "counts"});
        fs::rename(tmp / std::format("counts/lib/{}-openkal", host_arch), tmp / "counts/lib/riscv64-openkal");
        refused("a package without an image of this architecture", std::format("it has no image for {}", host_arch));
        fs::remove_all(tmp / "counts/lib");
        // One library is one copy in a process: what an image uses is not built from source beside it.
        s::project(tmp / "below", {{"mcpp.toml", "[package]\nname    = \"below\"\nversion = \"0.3.0\"\n"}, {"src/below.c", "int below(void) { return 1; }\n"}});
        write_package(tmp / "counts", {.name = "counts", .dependencies = "below = { path = \"../below\" }\n"});
        refused("an image over a library built from source", "below@0.3.0, which is built from source here");
    };

    "a library of this system is taken before the images of its package"_test = [] {
        // The package has both. A program links the library; one that uses another package's images,
        // which use this library, is given its images too: one library is one copy in a process.
        const auto tmp = s::case_dir();
        write_carrier(tmp / "carrier");
        s::project source(tmp / "source", {{"mcpp.toml", "[package]\nname    = \"counts\"\nversion = \"1.0.0\"\n\n[build]\ninclude_dirs = [\"include\"]\n\n[targets.counts]\nkind = \"lib\"\n"},
                                           {"include/counts.h", "#ifdef __cplusplus\nextern \"C\"\n#endif\nlong long counts_size(void);\n"},
                                           {"src/counts.c", "#include \"counts.h\"\nlong long counts_size(void) { return 7; }\n"}});
        auto r = source.mcpp({"pack", "counts", "--pkg-format", "dir", "-o", (tmp / "counts").string()});
        expect(fatal(e2e::succeeded(r))) << "pack failed\n" << s::text(r);
        const s::project counts(tmp / "counts", {});
        counts.write("mcpp.toml", counts.read("mcpp.toml") + write_interface(tmp / "counts", {.name = "counts"}));

        s::project app(tmp / "app", {{"mcpp.toml", app_manifest("counts = { path = \"../counts\" }")},
                                     {"src/main.cpp", "#include <counts.h>\n#include <cstdio>\nint main() { std::printf(\"counts: %lld\\n\", counts_size()); }\n"}});
        // The carrier alone is in the graph by the override; it is no part of this program.
        app.write("mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[dependencies]\ncounts = { path = \"../counts\" }\n");
        r = app.mcpp({"run"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(e2e::contains(r.out, "counts: 7")) << s::text(r);
        expect(s::lacks(s::text(r), "openkal image")) << s::text(r);

        write_package(tmp / "top", {.name = "top", .needs = {"libcounts.okso"}, .dependencies = "counts = { path = \"../counts\" }\n"});
        app.write("mcpp.toml", app_manifest("counts = { path = \"../counts\" }\ntop = { path = \"../top\" }"));
        r = app.mcpp({"run"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(e2e::contains(r.out, std::format("counts: {}", image().size()))) << "the program links a second copy of the library\n" << s::text(r);
    };

    "the library that loads images is resolved for the package and recorded as the engine's request"_test[s::fresh_sandbox] = [] {
        const auto tmp = s::case_dir();
        write_package(tmp / "counts", {.name = "counts"});
        const fs::path payload = ".mcpp/.xlings/data/xpkgs/acme.carrier/1.2.0";
        s::project app(tmp / "app", {{"local-index/pkgs/a/acme.carrier.lua", R"(package = {
    spec = "1", namespace = "acme", name = "acme.carrier",
    description = "the library that loads images", licenses = {"MIT"}, type = "package",
    xpm = {
        linux  = { ["1.2.0"] = { url = "u", sha256 = "0" } },
        macosx = { ["1.2.0"] = { url = "u", sha256 = "0" } },
    },
}
)"},
                                     {(payload / "mcpp.toml").generic_string(), std::string(carrier_manifest).replace(carrier_manifest.find("name    = "), 9, "namespace = \"acme\"\nname    =")},
                                     {(payload / "include/carrier.h").generic_string(), carrier_h},
                                     {(payload / "src/carrier.c").generic_string(), carrier_c},
                                     {"mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[indices]\nacme = { path = \"local-index\" }\n\n[dependencies]\ncounts = { path = \"../counts\" }\n"},
                                     {"src/main.cpp", "#include <counts.h>\nint main() { return counts_size() > 0 ? 0 : 1; }\n"}});
        const s::project counts(tmp / "counts", {});
        auto manifest = counts.read("mcpp.toml");
        manifest.replace(manifest.find("name = \"carrier\""), 16, "name = \"acme.carrier\"");
        counts.write("mcpp.toml", manifest);
        const auto r = app.mcpp({"run"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        const auto lock = app.read("mcpp.lock");
        const auto at = lock.find("carrier");
        expect(fatal(at != std::string::npos)) << lock;
        expect(lock.find("origin  = \"platform\"", at) != std::string::npos) << lock;
    };
}};

}  // namespace
