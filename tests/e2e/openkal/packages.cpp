// Library packages on a platform that links with ld.lld itself (design 2026-12-25, M14 to M20):
// what a dependency states of its libraries reaches the image's link, and a package `mcpp pack`
// writes for such a target, static and shared, is linked and run as written.
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

#if defined(__x86_64__) || defined(_M_X64)
constexpr std::string_view host_arch = "x86_64";
#elif defined(__aarch64__) || defined(_M_ARM64)
constexpr std::string_view host_arch = "aarch64";
#else
constexpr std::string_view host_arch = "";
#endif

std::string openkal_target() {
    if (host_arch.empty()) skip("no ok-image row for this machine");
    return std::string(host_arch) + "-openkal";
}

// A target's first file under `root` matching `pattern` (`ls <pattern> | head -1`).
std::optional<fs::path> first(const fs::path& root, std::string_view pattern) {
    auto found = s::glob(root, pattern);
    if (found.empty()) return std::nullopt;
    return found.front();
}

// No C library, no C++ run-time, no compiler run-time: the image is its own.
constexpr std::string_view no_layers = "[target.'cfg(platform = \"openkal\")'.layers]\nc-abi            = false\n\"c++-abi\"        = false\ncompiler-runtime = false\n";

// An image with no C library that calls `add` of a library and writes what it returned.
constexpr std::string_view adder_main = R"(typedef unsigned long u;
struct kal_stream { u h; };
struct kal_stream kal_stdout(void);
long kal_stream_write(struct kal_stream, const void*, u);
unsigned long __stack_chk_guard;
__attribute__((noreturn)) void __stack_chk_fail(void) { __builtin_trap(); }
int add(int, int);
int alias_of_add(int, int);
int ok_main(void) {
    int ok = add(2, 3) == 5 && alias_of_add(4, 5) == 9;
    kal_stream_write(kal_stdout(), ok ? "linked: 5 9\n" : "linked: no \n", 12);
    return 0;
}
)";

E2E packages{"packages", s::home_fixture, timeout{std::chrono::minutes{30}}, [] {
    "1200 a dependency's libraries reach a direct link"_test[s::llvm] = [] {
        // A package states its library as `link_library_dirs` and `libraries`, and an `ldflags`
        // word in the spelling a compiler driver takes; the image's platform links with ld.lld
        // itself. Both reach the link, and the image runs.
        const auto target = openkal_target();
        const auto tmp = s::case_dir();
        s::project lib(tmp / "add", {{"mcpp.toml", std::format("[package]\nname    = \"add\"\nversion = \"0.1.0\"\n\n[targets.add]\nkind = \"lib\"\n\n{}", no_layers)},
                                     {"src/add.c", "int add(int a, int b) { return a + b; }\n"}});
        auto r = lib.mcpp({"build", "--target", target});
        expect(fatal(e2e::succeeded(r))) << "the library did not build\n" << s::text(r);
        const auto archive = first(lib.at("target"), target + "/*/bin/libadd.a");
        expect(fatal(archive.has_value())) << "no libadd.a\n" << s::text(r);

        s::project dep(tmp / "adder", {{"mcpp.toml", "[package]\nname    = \"adder\"\nversion = \"0.1.0\"\n\n[targets.adder]\nkind = \"lib\"\n\n"
                                                     "[build]\nsources = []\nldflags = [\"-Wl,--defsym=alias_of_add=add\"]\n\n"
                                                     "[runtime]\nlink_library_dirs = [\"lib\"]\nlibraries         = [\"add\"]\n"}});
        fs::create_directories(dep.at("lib"));
        fs::copy_file(*archive, dep.at("lib/libadd.a"));

        s::project app(tmp / "app", {{"mcpp.toml", std::format("[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.c\"\n\n"
                                                               "[dependencies]\nadder = {{ path = \"../adder\" }}\n\n{}", no_layers)},
                                     {"src/main.c", adder_main}});
        r = app.mcpp({"run", "--target", target});
        expect(fatal(e2e::succeeded(r))) << "the image did not link or run\n" << s::text(r);
        expect(e2e::contains(s::text(r), "linked: 5 9")) << s::text(r);
    };
}};

}  // namespace
