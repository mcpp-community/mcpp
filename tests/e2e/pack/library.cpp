// Library packages: the interface and headers a package publishes and what it withholds, the
// gate a prebuilt package keeps, a fat package's legs, shared libraries, an older client,
// undetermined partitions, platform coverage, module extensions, relocation, stripping, and
// the interface a library states (formerly tests/e2e/242, 243, 244, 245, 251, 252, 253, 254,
// 261, 264, 265, 828).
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

bool failed(const e2e::outcome& r) { return r.started && r.status != 0; }

// The entries of `dir`, sorted (`find <dir> -maxdepth 1`).
std::vector<fs::path> entries(const fs::path& dir) {
    std::vector<fs::path> out;
    std::error_code ec;
    if (fs::is_directory(dir, ec))
        for (const auto& e : fs::directory_iterator(dir)) out.push_back(e.path());
    std::ranges::sort(out);
    return out;
}

// The first directory of the project's target/dist named `<prefix>*`.
std::optional<fs::path> dist_dir(const s::project& p, std::string_view prefix) {
    for (const auto& e : entries(p.at("target/dist")))
        if (fs::is_directory(e) && e.filename().string().starts_with(prefix)) return e;
    return std::nullopt;
}

// The first file of the project's target/dist named `<prefix>*<suffix>`.
std::optional<fs::path> dist_file(const s::project& p, std::string_view prefix, std::string_view suffix) {
    for (const auto& e : entries(p.at("target/dist"))) {
        const auto n = e.filename().string();
        if (fs::is_regular_file(e) && n.starts_with(prefix) && n.ends_with(suffix)) return e;
    }
    return std::nullopt;
}

// A manifest path as the manifest spells it (`host_path`: forward slashes on every host).
std::string host_path(const fs::path& p) { return p.generic_string(); }

// Every line of `text` with the first match of `re` replaced (`sed -E 's/re/to/'`).
std::string sed(std::string_view text, const std::regex& re, const std::string& to) {
    std::string out;
    std::istringstream in{std::string(text)};
    for (std::string l; std::getline(in, l);)
        out += std::regex_replace(l, re, to, std::regex_constants::format_first_only) + "\n";
    return out;
}

// Whether some file under `root` holds `needle` (`grep -RIl needle root`).
bool any_file_holds(const fs::path& root, std::string_view needle) {
    for (const auto& f : s::find_files(root, ".*"))
        if (s::read_file(f).find(needle) != std::string::npos) return true;
    return false;
}

// SHT_SYMTAB or a .debug_* section: what stripping removes.
bool has_symtab(const fs::path& f) {
    for (const auto& sec : s::elf_sections(f))
        if (sec.type == 2 || sec.name.starts_with(".debug_")) return true;
    return false;
}

// The lines of a packed manifest's table `header`, without the header.
std::string table_body(std::string_view manifest, std::string_view header) {
    std::string out;
    std::istringstream in{std::string(manifest)};
    bool inside = false;
    for (std::string l; std::getline(in, l);) {
        if (l.starts_with('[')) inside = l == header;
        else if (inside && !l.empty()) out += l + "\n";
    }
    return out;
}

// The first line of `manifest` that starts with `prefix`.
std::string line_of(std::string_view manifest, std::string_view prefix) {
    std::istringstream in{std::string(manifest)};
    for (std::string l; std::getline(in, l);)
        if (l.starts_with(prefix)) return l;
    return {};
}

// The DT_NEEDED of the program `name` built under `app`'s target/.
std::vector<std::string> program_needs(const s::project& app, std::string_view name) {
    for (const auto& f : s::find_files(app.at("target"), ".*"))
        if (f.filename() == name && f.parent_path().filename() == "bin") return s::read_header(f).needed;
    return {};
}

E2E library{"library", s::home_fixture, [] {
    "242 pack library interface and headers"_test = [] {
        // A library package carries its module interface and its headers; a consumer by
        // header, by module and by both at once builds and runs against it. --compress zstd
        // writes a zstd frame, --pkg-format zip a zip, and single-file is refused for a library.
        // A file a unit includes beside itself travels with it, under the same path, and one
        // outside the unit's directory that the package does not carry is refused.
        const auto tmp = s::case_dir();
        s::project lib{tmp / "mathkit", {{"src/mathkit.cppm", R"cpp(module;
#include "../include/mathkit_c.h"
export module mathkit;
export import :api;
)cpp"}, {"src/api.cppm", R"cpp(export module mathkit:api;
export namespace mk { int add(int a, int b); }
#include "detail/twice.inc"
)cpp"}, {"src/detail/twice.inc", R"cpp(#include "factor.inc"
export namespace mk { inline int twice(int a) { return a * MK_FACTOR; } }
)cpp"}, {"src/detail/factor.inc", "#define MK_FACTOR 2\n"}, {"src/impl.cpp", R"cpp(module mathkit;
namespace mk { int add(int a, int b) { return a + b; } }
)cpp"},
                                         {"src/capi.c", R"cpp(int mathkit_add(int a, int b) { return a + b; }
)cpp"}, {"include/mathkit_c.h", R"cpp(#ifdef __cplusplus
extern "C" {
#endif
int mathkit_add(int a, int b);
#ifdef __cplusplus
}
#endif
)cpp"}, {"mcpp.toml", R"cpp([package]
name    = "mathkit"
version = "0.1.0"
[build]
sources      = ["src/*.cppm", "src/*.cpp", "src/*.c"]
include_dirs = ["include"]
[targets.mathkit]
kind = "lib"
)cpp"}}};
        auto r = lib.mcpp({"pack", "mathkit"});
        const auto placed = lib.mcpp({"pack", "mathkit", "--pkg-format", "dir", "-o", (tmp / "out/mathkit").string()});
        expect(eq(placed.status, 0)) << s::text(placed);
        expect(fs::is_regular_file(tmp / "out/mathkit/mcpp.toml")) << s::text(placed);
        expect(fatal(e2e::succeeded(r))) << "pack failed\n" << s::text(r);
        r = lib.mcpp({"pack", "mathkit", "--pkg-format", "tar", "--compress", "zstd"});
        expect(fatal(e2e::succeeded(r))) << "pack --compress zstd failed\n" << s::text(r);
        const auto zst = dist_file(lib, "mathkit-0.1.0-", ".tar.zst");
        expect(fatal(zst.has_value())) << "no .tar.zst for --compress zstd\n" << s::text(r);
        expect(fatal(s::read_file(*zst).starts_with(std::string("\x28\xb5\x2f\xfd", 4)))) << zst->string() << " is not a zstd frame";
        r = lib.mcpp({"pack", "mathkit", "--pkg-format", "zip"});
        expect(fatal(e2e::succeeded(r))) << "pack --pkg-format zip failed\n" << s::text(r);
        expect(fatal(dist_file(lib, "mathkit-0.1.0-", ".zip").has_value())) << "no zip for --pkg-format zip\n" << s::text(r);
        r = lib.mcpp({"pack", "mathkit", "--pkg-format", "single-file"});
        expect(fatal(failed(r))) << "a library was packed as a single file\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "is a library"))) << "the single-file refusal does not say why\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "--pkg-format single-file packs a program"))) << "the single-file refusal does not name the flag\n" << s::text(r);
        r = lib.mcpp({"pack", "mathkit", "--pkg-format", "polyglot"});
        expect(fatal(failed(r))) << "a library was packed as a polyglot\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "--pkg-format polyglot packs a program"))) << "the polyglot refusal does not name the flag\n" << s::text(r);
        r = lib.mcpp({"pack", "mathkit"});
        expect(fatal(e2e::succeeded(r))) << "pack failed\n" << s::text(r);
        const auto pkg = dist_dir(lib, "mathkit-0.1.0-");
        expect(fatal(pkg.has_value())) << "no package directory\n" << s::text(r);
        for (std::string_view f : {"mcpp.toml", "interface/mathkit.cppm", "interface/api.cppm", "include/mathkit_c.h",
                                   "interface/detail/twice.inc", "interface/detail/factor.inc"})
            expect(fatal(fs::is_regular_file(*pkg / f))) << "package is missing " << f;
        expect(fatal(!s::find_files(*pkg / "lib", R"((lib)?mathkit\..*)").empty())) << "package has no artifact under lib/<triple>/";
        expect(fatal(s::has_line(s::text(r), "Interface.*mathkit.cppm"))) << "no interface list";
        expect(fatal(s::has_line(s::text(r), "Withheld.*impl.cpp"))) << "no withheld list";
        auto consume = [&](std::string_view name, std::string_view main_cpp) {
            s::project c{tmp / name, {{"src/main.cpp", std::string(main_cpp)}, {"mcpp.toml", std::format(R"cpp([package]
name    = "{1}"
version = "0.1.0"
[dependencies]
mathkit = {{ path = "{0}" }}
[targets.{1}]
kind = "bin"
main = "src/main.cpp"
)cpp", host_path(*pkg), name)}}};
            auto run = c.mcpp({"run"});
            expect(fatal(e2e::succeeded(run))) << name << " failed\n" << s::text(run);
            expect(fatal(e2e::contains(s::text(run), "ok=5"))) << name << " printed the wrong answer\n" << s::text(run);
        };
        consume("c_hdr", "#include <cstdio>\n#include <mathkit_c.h>\nint main(){ std::printf(\"ok=%d\\n\", mathkit_add(2,3)); return 0; }\n");
        consume("c_mod", "#include <cstdio>\nimport mathkit;\nint main(){ std::printf(\"ok=%d\\n\", mk::add(2,3) + mk::twice(1) - 2); return 0; }\n");
        consume("c_both", "#include <cstdio>\n#include <mathkit_c.h>\nimport mathkit;\nint main(){ std::printf(\"ok=%d\\n\", mathkit_add(2,3) + mk::add(2,3) - 5); return 0; }\n");
        // Outside the unit's directory, and in no directory the package carries.
        lib.write("shared/outside.inc", "#define MK_OUTSIDE 1\n");
        e2e::expect_diagnostic("lies outside the directory of");
        lib.write("src/api.cppm", lib.read("src/api.cppm") + "#include \"../shared/outside.inc\"\n");
        r = lib.mcpp({"pack", "mathkit"});
        expect(fatal(failed(r))) << "a unit's include outside its directory was not refused\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "outside.inc"))) << "the refusal does not name the file\n" << s::text(r);
    };
    "a header that includes outside its directory keeps its file at the same relative path"_test = [] {
        // A forwarding header (`#include "../../lib/fwd.h"`), as the compat descriptors write them: the
        // package keeps the files in their places relative to one another, and a consumer compiles.
        const auto tmp = s::case_dir();
        s::project lib{tmp / "fwd", {{"mcpp/include/fwd.h", "#include \"../../lib/fwd.h\"\n"},
                                     {"lib/fwd.h", "#include \"detail.h\"\n#ifdef __cplusplus\nextern \"C\"\n#endif\nint fwd_value(void);\n"},
                                     {"lib/detail.h", "#define FWD_VALUE 7\n"},
                                     {"lib/fwd.c", "#include \"fwd.h\"\nint fwd_value(void) { return FWD_VALUE; }\n"},
                                     {"mcpp.toml", "[package]\nname    = \"fwd\"\nversion = \"0.1.0\"\n\n[build]\nsources      = [\"lib/*.c\"]\n"
                                                   "include_dirs = [\"mcpp/include\"]\n\n[targets.fwd]\nkind = \"lib\"\n"}}};
        const auto out = tmp / "packed";
        auto r = lib.mcpp({"pack", "fwd", "--pkg-format", "dir", "-o", out.string()});
        expect(fatal(e2e::succeeded(r))) << "pack failed\n" << s::text(r);
        expect(fs::is_regular_file(out / "include/mcpp/include/fwd.h")) << s::text(r);
        expect(fs::is_regular_file(out / "include/lib/detail.h")) << "a file the forwarded header includes is missing";
        s::project app{tmp / "app", {{"src/main.cpp", "#include <fwd.h>\nint main() { return fwd_value() == FWD_VALUE ? 0 : 1; }\n"},
                                     {"mcpp.toml", std::format("[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[dependencies]\n"
                                                               "fwd = {{ path = \"{}\" }}\n", host_path(out))}}};
        r = app.mcpp({"run"});
        expect(e2e::succeeded(r)) << "a consumer of the package did not build\n" << s::text(r);
    };
    "243 pack library interface closure"_test = [] {
        // The interface closure decides what is published: an implementation partition's
        // source is withheld and its object kept in the archive, as every unit's is; a root
        // that imports the partition publishes it with a warning; restoring the root withholds
        // it again; the consumer links.
        const auto tmp = s::case_dir();
        s::project lib{tmp / "mathkit", {{"src/mathkit.cppm", R"cpp(export module mathkit;
export import :api;
)cpp"}, {"src/api.cppm", R"cpp(export module mathkit:api;
export namespace mk { int answer(); }
)cpp"}, {"src/secret.cppm", R"cpp(module mathkit:secret;
namespace mk { int secret_bias() { return 40; } }
)cpp"},
                                         {"src/impl.cpp", R"cpp(module mathkit;
namespace mk {
int secret_bias();
int answer() { return secret_bias() + 2; }
}
)cpp"}, {"mcpp.toml", R"cpp([package]
name    = "mathkit"
version = "0.1.0"
[build]
sources = ["src/*.cppm", "src/*.cpp"]
[targets.mathkit]
kind = "lib"
)cpp"}}};
        auto r = lib.mcpp({"pack", "mathkit"});
        expect(fatal(e2e::succeeded(r))) << "pack failed\n" << s::text(r);
        auto pkg = dist_dir(lib, "mathkit-0.1.0-");
        expect(fatal(pkg.has_value())) << "no package directory\n" << s::text(r);
        expect(fatal(fs::is_regular_file(*pkg / "interface/mathkit.cppm"))) << "root interface not published";
        expect(fatal(fs::is_regular_file(*pkg / "interface/api.cppm"))) << "interface partition not published";
        expect(fatal(!fs::exists(*pkg / "interface/secret.cppm"))) << "LEAK: the implementation partition's source was published";
        expect(fatal(!any_file_holds(*pkg / "interface", "secret_bias") && !any_file_holds(*pkg / "include", "secret_bias")))
            << "LEAK: implementation source text found in the published interface";
        const auto archives = s::find_files(*pkg / "lib", R"((lib)?mathkit\..*)");
        if (!archives.empty() && s::read_header(archives.front()).kind == s::format::archive) {
            std::string members;
            for (const auto& m : s::archive_members(archives.front())) members += m + "\n";
            expect(fatal(e2e::contains(members, "secret.m.o"))) << "the implementation partition's OBJECT was dropped; nothing would link\n" << members;
            // The library is whole (design 2026-12-30): a consumer that compiles the interface for its BMI alone
            // links the published units' objects from here, and mcpp's names its own before the archive.
            for (std::string_view unit : {"mathkit.m.o", "api.m.o"})
                expect(fatal(e2e::contains(members, unit))) << "the object of a published interface unit is not in the archive\n" << members;
        }
        const auto root = lib.read("src/mathkit.cppm");
        lib.write("src/mathkit.cppm", root + "import :secret;\n");
        lib.remove("target");
        r = lib.mcpp({"pack", "mathkit"});
        expect(fatal(e2e::succeeded(r))) << "hazard pack failed\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "secret.cppm is an implementation partition"))) << "publishing an implementation partition's source was not reported\n" << s::text(r);
        const auto hazpkg = dist_dir(lib, "mathkit-0.1.0-");
        expect(fatal(hazpkg && fs::exists(*hazpkg / "interface/secret.cppm"))) << "the warning fired but the source was not actually published";
        lib.write("src/mathkit.cppm", root);
        lib.remove("target");
        r = lib.mcpp({"pack", "mathkit"});
        expect(fatal(e2e::succeeded(r))) << "repack failed\n" << s::text(r);
        pkg = dist_dir(lib, "mathkit-0.1.0-");
        expect(fatal(pkg && !fs::exists(*pkg / "interface/secret.cppm"))) << "restore did not withhold it again";
        s::project app{tmp / "app", {{"src/main.cpp", R"cpp(#include <cstdio>
import mathkit;
int main(){ std::printf("ok=%d\n", mk::answer()); return 0; }
)cpp"}, {"mcpp.toml", std::format(R"cpp([package]
name    = "app"
version = "0.1.0"
[dependencies]
mathkit = {{ path = "{0}" }}
[targets.app]
kind = "bin"
main = "src/main.cpp"
)cpp", host_path(*pkg))}}};
        auto run = app.mcpp({"run"});
        expect(fatal(e2e::succeeded(run))) << "consumer failed\n" << s::text(run);
        expect(e2e::contains(s::text(run), "ok=42")) << "wrong answer\n" << s::text(run);
    };
    "244 pack library gate"_test = [] {
        // The three refusals a prebuilt package makes: an edited interface (its digest), a
        // package for another compiler (its abi tag, listing the published tags and naming
        // the one found), and a build inside the package; restored, the consumer runs again.
        const auto tmp = s::case_dir();
        s::project lib{tmp / "mathkit", {{"src/mathkit.cppm", R"cpp(export module mathkit;
export namespace mk { int answer(); }
)cpp"}, {"src/impl.cpp", R"cpp(module mathkit;
namespace mk { int answer() { return 42; } }
)cpp"}, {"mcpp.toml", R"cpp([package]
name    = "mathkit"
version = "0.1.0"
[build]
sources = ["src/*.cppm", "src/*.cpp"]
[targets.mathkit]
kind = "lib"
)cpp"}}};
        auto r = lib.mcpp({"pack", "mathkit"});
        expect(fatal(e2e::succeeded(r))) << "pack failed\n" << s::text(r);
        const auto found = dist_dir(lib, "mathkit-0.1.0-");
        expect(fatal(found.has_value())) << "no package directory\n" << s::text(r);
        const fs::path pkg = *found;
        s::project app{tmp / "app", {{"src/main.cpp", R"cpp(#include <cstdio>
import mathkit;
int main(){ std::printf("ok=%d\n", mk::answer()); return 0; }
)cpp"}, {"mcpp.toml", std::format(R"cpp([package]
name    = "app"
version = "0.1.0"
[dependencies]
mathkit = {{ path = "{0}" }}
[targets.app]
kind = "bin"
main = "src/main.cpp"
)cpp", host_path(pkg))}}};
        r = app.mcpp({"run"});
        expect(fatal(e2e::succeeded(r))) << "baseline failed\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "ok=42"))) << "baseline wrong answer\n" << s::text(r);

        const auto interface = s::read_file(pkg / "interface/mathkit.cppm");
        s::project{pkg, {{"interface/mathkit.cppm", interface + "\n// tampered\n"}}};
        app.remove("target");
        r = app.mcpp({"build"});
        expect(fatal(failed(r))) << "an edited interface built anyway — this is the silent-wrong-data case\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "does not match what was packaged"))) << "refused, but not for the interface digest\n" << s::text(r);
        s::project{pkg, {{"interface/mathkit.cppm", interface}}};

        const auto manifest = s::read_file(pkg / "mcpp.toml");
        const std::regex abi{R"re((abi[[:space:]]*=[[:space:]]*"[^"]*-)[a-z]+[0-9]+(-))re"};
        s::project{pkg, {{"mcpp.toml", sed(manifest, abi, "$1forgedstl99$2")}}};
        app.remove("target");
        r = app.mcpp({"build"});
        expect(fatal(failed(r))) << "a package built for another compiler was accepted\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "no prebuilt artifact matches this toolchain"))) << "refused, but not for the abi tag\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "published tags"))) << "the refusal did not list the published tags\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "forgedstl99"))) << "the refusal did not name the tag it found\n" << s::text(r);
        s::project{pkg, {{"mcpp.toml", manifest}}};

        r = s::mcpp({"build"}, pkg);
        expect(fatal(failed(r))) << "building inside a distribution package 'succeeded' — it compiles declarations, links nothing, and reports Finished\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "distribution package produced by"))) << "refused, but not as a distribution package\n" << s::text(r);
        app.remove("target");
        r = app.mcpp({"run"});
        expect(fatal(e2e::succeeded(r))) << "restore failed\n" << s::text(r);
        expect(e2e::contains(s::text(r), "ok=42")) << "restore wrong answer\n" << s::text(r);
    };
    "245 pack library fat target selection"_test[s::gcc][s::musl] = [] {
        // One package, several targets: legs selected by cfg() predicates, never a bare
        // triple, and each build (native included) picks exactly its own leg.
        const auto tmp = s::case_dir();
        s::project lib{tmp / "mathkit", {{"src/mathkit.cppm", R"cpp(export module mathkit;
export namespace mk { int answer(); }
)cpp"}, {"src/impl.cpp", R"cpp(module mathkit;
namespace mk { int answer() { return 42; } }
)cpp"}, {"mcpp.toml", R"cpp([package]
name    = "mathkit"
version = "0.1.0"
[build]
sources = ["src/*.cppm", "src/*.cpp"]
[targets.mathkit]
kind = "lib"
)cpp"}}};
        auto r = lib.mcpp({"pack", "mathkit", "--target", "x86_64-linux-gnu", "--target", "x86_64-linux-musl"});
        expect(fatal(e2e::succeeded(r))) << "fat pack failed\n" << s::text(r);
        const fs::path pkg = lib.at("target/dist/mathkit-0.1.0");
        for (std::string_view t : {"x86_64-linux-gnu", "x86_64-linux-musl"})
            expect(fatal(!s::find_files(pkg / "lib" / t, R"(libmathkit\.a)").empty())) << "no artifact for " << t;
        r = lib.mcpp({"pack", "mathkit", "--target", "x86_64-linux-gnu", "--target", "x86_64-linux-musl",
                      "--pkg-format", "tar", "--message-format", "json"});
        expect(fatal(e2e::succeeded(r))) << "fat pack json failed\n" << s::text(r);
        {
            const auto env = nlohmann::json::parse(r.out);
            const auto& arts = env["data"]["artifacts"];
            expect(fatal(arts.size() == 1u && arts[0]["format"] == "tar"
                         && arts[0]["targets"].is_array() && arts[0]["targets"].size() == 2u))
                << "a multi-leg library artifact does not list both legs\n" << r.out;
        }
        const auto manifest = s::read_file(pkg / "mcpp.toml");
        expect(fatal(e2e::contains(manifest, "target.'cfg("))) << "legs are not selected by cfg() predicates\n" << manifest;
        expect(fatal(s::no_line(manifest, R"(^\[target\.'x86_64-)"))) << "a leg is selected by a BARE TRIPLE, which is inert on a native build";
        s::project app{tmp / "app", {{"src/main.cpp", R"cpp(#include <cstdio>
import mathkit;
int main(){ std::printf("ok=%d\n", mk::answer()); return 0; }
)cpp"}, {"mcpp.toml", std::format(R"cpp([package]
name    = "app"
version = "0.1.0"
[dependencies]
mathkit = {{ path = "{0}" }}
[targets.app]
kind = "bin"
main = "src/main.cpp"
)cpp", host_path(pkg))}}};
        auto check = [&](std::string_view label, std::string_view want, std::vector<std::string> args) {
            app.remove("target");
            args.insert(args.begin(), "build");
            auto b = app.mcpp(args);
            expect(fatal(e2e::succeeded(b))) << label << " build failed\n" << s::text(b);
            std::optional<fs::path> nj;
            for (const auto& f : s::find_files(app.at("target"), R"(build\.ninja)"))
                if (!nj && f.generic_string().find("/.build-mcpp/") == std::string::npos) nj = f;
            expect(fatal(nj.has_value())) << label << ": no build.ninja";
            const auto text = s::read_file(*nj);
            const std::regex leg{R"(mathkit-0\.1\.0[\\/]lib[\\/]([A-Za-z0-9_-]+))"};
            std::set<std::string> legs;
            for (auto it = std::sregex_iterator(text.begin(), text.end(), leg); it != std::sregex_iterator(); ++it)
                legs.insert((*it)[1].str());
            std::string seen;
            for (const auto& l : legs) seen += l + " ";
            expect(fatal(legs.size() == 1u)) << label << " saw " << legs.size() << " leg(s), expected exactly 1: " << seen;
            expect(fatal(*legs.begin() == want)) << label << " picked the wrong leg: " << seen;
        };
        check("native", "x86_64-linux-gnu", {});
        check("gnu", "x86_64-linux-gnu", {"--target", "x86_64-linux-gnu"});
        check("musl", "x86_64-linux-musl", {"--target", "x86_64-linux-musl"});
    };
    "251 pack library shared"_test = [] {
        // A `kind = "shared"` package is produced correctly or refused clearly. Off ELF it
        // carries a .dylib or .dll. On ELF it carries the SONAME the loader asks for, records
        // the artifact as a shared library with runtime_search_dirs, and the consumer runs
        // and needs the soname.
        const auto tmp = s::case_dir();
        s::project lib{tmp / "mathkit", {{"src/mathkit.cppm", R"cpp(export module mathkit;
export namespace mk { int answer(); }
)cpp"}, {"src/impl.cpp", R"cpp(module mathkit;
namespace mk { int answer() { return 42; } }
)cpp"}, {"mcpp.toml", R"cpp([package]
name    = "mathkit"
version = "0.1.0"
[build]
sources = ["src/*.cppm", "src/*.cpp"]
[targets.mathkit-shared]
kind   = "shared"
soname = "libmathkit.so.1"
)cpp"}}};
        if (!s::on_linux()) {
            auto r = lib.mcpp({"pack", "mathkit-shared"});
            expect(fatal(e2e::succeeded(r))) << "shared pack failed off ELF\n" << s::text(r);
            const auto nonelf = dist_dir(lib, "mathkit-0.1.0-");
            expect(fatal(nonelf.has_value())) << "no package directory\n" << s::text(r);
            bool found = false;
            for (const auto& e : fs::recursive_directory_iterator(*nonelf))
                found = found || e.path().extension() == ".dylib" || e.path().extension() == ".dll";
            expect(found) << "no shared library in the package";
            return;
        }
        auto r = lib.mcpp({"pack", "mathkit-shared"});
        expect(fatal(e2e::succeeded(r))) << "shared pack failed\n" << s::text(r);
        const auto found = dist_dir(lib, "mathkit-0.1.0-");
        expect(fatal(found.has_value())) << "no package directory\n" << s::text(r);
        const fs::path pkg = *found;
        const auto so = s::find_files(pkg / "lib", R"(libmathkit-shared\.so)");
        expect(fatal(!so.empty())) << "no .so in the package";
        const auto libdir = so.front().parent_path();
        expect(fatal(fs::exists(libdir / "libmathkit.so.1"))) << "the package does not carry the SONAME the loader will ask for";
        const auto manifest = s::read_file(pkg / "mcpp.toml");
        expect(fatal(s::has_line(manifest, R"(role *= *"shared-library")"))) << "artifact is not recorded as a shared library\n" << manifest;
        expect(fatal(e2e::contains(manifest, "runtime_search_dirs"))) << "no runtime_search_dirs — the consumer could not find it\n" << manifest;
        s::project app{tmp / "app", {{"src/main.cpp", R"cpp(#include <cstdio>
import mathkit;
int main(){ std::printf("ok=%d\n", mk::answer()); return 0; }
)cpp"}, {"mcpp.toml", std::format(R"cpp([package]
name    = "app"
version = "0.1.0"
[dependencies]
mathkit = {{ path = "{0}" }}
[targets.app]
kind = "bin"
main = "src/main.cpp"
)cpp", host_path(pkg))}}};
        r = app.mcpp({"run"});
        expect(fatal(e2e::succeeded(r))) << "consumer failed to run\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "ok=42"))) << "wrong answer\n" << s::text(r);
        const auto exe = s::find_file(app.at("target"), "app");
        expect(fatal(exe.has_value())) << "no consumer binary";
        const auto needed = s::read_header(*exe).needed;
        expect(std::ranges::contains(needed, std::string("libmathkit.so.1"))) << "the consumer does not NEED the soname";
    };
    "252 pack library old client"_test = [] {
        // An mcpp that predates library packaging still builds against a package this one
        // produces: the generated manifest uses only sections an older mcpp reads, or, as
        // `[distribution]` (SPEC-014 §4.9), ignores; when
        // $MCPP_BOOT names a released mcpp of another version, that client runs the consumer.
        const auto tmp = s::case_dir();
        s::project lib{tmp / "mathkit", {{"src/mathkit.cppm", R"cpp(export module mathkit;
export namespace mk { int answer(); }
)cpp"}, {"src/impl.cpp", R"cpp(module mathkit;
namespace mk { int answer() { return 42; } }
)cpp"}, {"mcpp.toml", R"cpp([package]
name    = "mathkit"
version = "0.1.0"
[build]
sources = ["src/*.cppm", "src/*.cpp"]
[targets.mathkit]
kind = "lib"
)cpp"}}};
        auto r = lib.mcpp({"pack", "mathkit"});
        expect(fatal(e2e::succeeded(r))) << "pack failed\n" << s::text(r);
        const auto found = dist_dir(lib, "mathkit-0.1.0-");
        expect(fatal(found.has_value())) << "no package directory\n" << s::text(r);
        const fs::path pkg = *found;
        const std::regex known{R"(^\[\[?(package|build|modules|targets\.|target\.|dependencies|dev-dependencies|runtime|profile\.|features|lib|pack|workspace|indices|resources|xlings|capabilities|tools|distribution))"};
        std::string bad;
        for (const auto& l : s::lines_with(s::read_file(pkg / "mcpp.toml"), "["))
            if (l.starts_with("[") && !std::regex_search(l, known)) bad += l + "\n";
        expect(fatal(bad.empty())) << "the generated manifest uses sections an older mcpp cannot read:\n" << bad;
        s::project app{tmp / "app", {{"src/main.cpp", R"cpp(#include <cstdio>
import mathkit;
int main(){ std::printf("ok=%d\n", mk::answer()); return 0; }
)cpp"}, {"mcpp.toml", std::format(R"cpp([package]
name    = "app"
version = "0.1.0"
[dependencies]
mathkit = {{ path = "{0}" }}
[targets.app]
kind = "bin"
main = "src/main.cpp"
)cpp", host_path(pkg))}}};
        r = app.mcpp({"run"});
        expect(fatal(e2e::succeeded(r))) << "the PR binary could not consume its own package\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "ok=42"))) << "wrong answer\n" << s::text(r);
        const auto boot = s::env("MCPP_BOOT");
        if (!boot || boot->empty() || !fs::is_regular_file(*boot)) return;  // the real old-client check did not run
        // Asked where the old client is to run: the bootstrap is an xvm shim, which answers only
        // inside the project that declares it, and outside it prints no version.
        auto version = [&](const std::string& program) {
            auto v = e2e::run({.argv = {program, "--version"}, .cwd = app.dir()});
            auto out = v.out;
            while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
            return out;
        };
        const auto boot_ver = version(*boot);
        const auto new_ver = version(s::mcpp_path());
        if (!std::regex_search(boot_ver, std::regex{R"(^mcpp [0-9])"}) || boot_ver == new_ver) return;
        app.remove("target");
        auto old = e2e::run({.argv = {*boot, "run"}, .cwd = app.dir()});
        expect(fatal(e2e::succeeded(old))) << "the released mcpp (" << boot_ver << ") cannot build against a package this one produced\n" << s::text(old);
        expect(e2e::contains(s::text(old), "ok=42")) << "the old client built it but ran it wrong\n" << s::text(old);
    };
    "253 pack library undetermined partition"_test = [] {
        // A scanned implementation partition is named as one and not as undetermined; a
        // partition declared in [scan_overrides] is published with "cannot tell which kind"
        // and not called an implementation partition; the consumer builds against it.
        const auto tmp = s::case_dir();
        s::project lib{tmp / "mathkit", {{"src/mathkit.cppm", R"cpp(export module mathkit;
import :secret;
export namespace mk { int answer(); }
)cpp"}, {"src/secret.cppm", R"cpp(module mathkit:secret;
namespace mk { int secret_bias() { return 40; } }
)cpp"}, {"src/impl.cpp", R"cpp(module mathkit;
namespace mk {
int secret_bias();
int answer() { return secret_bias() + 2; }
}
)cpp"}}};
        auto manifest = [&](std::string_view extra) { lib.write("mcpp.toml", std::format(R"cpp([package]
name    = "mathkit"
version = "0.1.0"
[build]
sources = ["src/*.cppm", "src/*.cpp"]
[targets.mathkit]
kind = "lib"
{0}
)cpp", extra)); };
        manifest("");
        auto r = lib.mcpp({"pack", "mathkit"});
        expect(fatal(e2e::succeeded(r))) << "pack failed\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "secret.cppm is an implementation partition"))) << "the scanned case lost its known-implementation-partition warning\n" << s::text(r);
        expect(fatal(s::lacks(s::text(r), "cannot tell which kind"))) << "mcpp read `module mathkit:secret;` and still claims it cannot tell";
        manifest("\n[scan_overrides.\"src/secret.cppm\"]\nprovides = [\"mathkit:secret\"]");
        lib.remove("target");
        r = lib.mcpp({"pack", "mathkit"});
        expect(fatal(e2e::succeeded(r))) << "override pack failed\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "cannot tell which kind"))) << "a partition declared in [scan_overrides] was published without a word\n" << s::text(r);
        expect(fatal(s::lacks(s::text(r), "secret.cppm is an implementation partition"))) << "mcpp asserted it IS an implementation partition. Nothing told it so";
        const auto found = dist_dir(lib, "mathkit-0.1.0-");
        expect(fatal(found && fs::exists(*found / "interface/secret.cppm"))) << "the warning fired but the source was not published";
        const fs::path pkg = *found;
        s::project app{tmp / "app", {{"src/main.cpp", R"cpp(#include <cstdio>
import mathkit;
int main(){ std::printf("ok=%d\n", mk::answer()); return 0; }
)cpp"}, {"mcpp.toml", std::format(R"cpp([package]
name    = "app"
version = "0.1.0"
[dependencies]
mathkit = {{ path = "{0}" }}
[targets.app]
kind = "bin"
main = "src/main.cpp"
)cpp", host_path(pkg))}}};
        r = app.mcpp({"run"});
        expect(fatal(e2e::succeeded(r))) << "consumer failed\n" << s::text(r);
        expect(e2e::contains(s::text(r), "ok=42")) << "wrong answer\n" << s::text(r);
    };
    "254 pack library platform coverage"_test = [] {
        // `[package] platforms` is checked against the legs packed: a platform the package
        // serves but does not claim is reported; an unservable claimed platform stays quiet;
        // a servable claimed platform with no leg is reported.
        const auto tmp = s::case_dir();
        s::project lib{tmp / "mathkit", {{"src/mathkit.cppm", R"cpp(export module mathkit;
export namespace mk { int answer(); }
)cpp"}, {"src/impl.cpp", R"cpp(module mathkit;
namespace mk { int answer() { return 42; } }
)cpp"}}};
        auto manifest = [&](std::string_view platforms) { lib.write("mcpp.toml", std::format(R"cpp([package]
name      = "mathkit"
version   = "0.1.0"
platforms = [{0}]
[build]
sources = ["src/*.cppm", "src/*.cpp"]
[targets.mathkit]
kind = "lib"
)cpp", platforms)); };
        auto pack = [&] {
            lib.remove("target");
            auto r = lib.mcpp({"pack", "mathkit"});
            expect(fatal(e2e::succeeded(r))) << "pack failed\n" << s::text(r);
            return s::text(r);
        };
        manifest(R"("linux", "macos", "windows")");
        pack();
        std::string host_triple;
        for (const auto& e : entries(lib.at("target")))
            if (host_triple.empty() && fs::is_directory(e) && e.filename() != "dist" && !e.filename().string().starts_with(".")) host_triple = e.filename().string();
        std::string host_os, unservable, servable_unpacked;
        if (host_triple.find("-linux-") != std::string::npos || host_triple.ends_with("-linux")) host_os = "linux";
        else if (host_triple.find("-macos") != std::string::npos) host_os = "macos";
        else if (host_triple.find("-windows-") != std::string::npos) host_os = "windows";
        expect(fatal(!host_os.empty())) << "could not read the host platform out of target/" << host_triple;
        if (host_os == "linux") { unservable = "macos"; servable_unpacked = "windows"; }
        if (host_os == "windows") { unservable = "macos"; servable_unpacked = "linux"; }
        if (host_os == "macos") { unservable = "linux"; servable_unpacked = "windows"; }
        manifest(std::format(R"("{}")", unservable));
        auto out = pack();
        expect(fatal(e2e::contains(out, std::format("ships a {} binary", host_os)))) << "the package ships a " << host_os << " artifact while [package] platforms lists only " << unservable << ", and mcpp said nothing\n" << out;
        manifest(std::format(R"("{}", "{}")", host_os, unservable));
        out = pack();
        expect(fatal(s::lacks(out, std::format("claims {}", unservable)))) << "mcpp asked for a " << unservable << " leg on a " << host_os << " host, which cannot build one";
        expect(fatal(s::lacks(out, std::format("ships a {} binary", host_os)))) << host_os << " is declared AND packed, and mcpp still complained about it";
        manifest(std::format(R"("{}", "{}")", host_os, servable_unpacked));
        out = pack();
        expect(e2e::contains(out, std::format("claims {}", servable_unpacked))) << "[package] platforms claims " << servable_unpacked << ", this host can build for it, no such leg was packed, and mcpp said nothing\n" << out;
    };
    "261 pack follows the module extension"_test = [] {
        // `mcpp pack` follows the project's module extension (.ixx), publishes the interface
        // and not the implementation, keeps a C++ abi tag, states module_extensions for its
        // consumers (who then build without being told), and a .cppm-only package gains no
        // such key.
        const auto tmp = s::case_dir();
        s::project lib{tmp / "mathkit", {{"src/mathkit.ixx", R"cpp(export module mathkit;
export import :api;
)cpp"}, {"src/api.ixx", R"cpp(export module mathkit:api;
export namespace mk { int answer(); }
)cpp"}, {"src/impl.cpp", R"cpp(module mathkit;
namespace mk { int answer() { return 42; } }
)cpp"}, {"mcpp.toml", R"cpp([package]
name    = "mathkit"
version = "0.1.0"
[build]
sources = ["src/*.ixx", "src/*.cpp"]
module_extensions = [".ixx"]
[targets.mathkit]
kind = "lib"
)cpp"}}};
        auto r = lib.mcpp({"pack", "mathkit", "--pkg-format", "dir"});
        expect(fatal(e2e::succeeded(r))) << "pack failed\n" << s::text(r);
        const auto found = dist_dir(lib, "mathkit-0.1.0-");
        expect(fatal(found.has_value())) << "no package directory\n" << s::text(r);
        const fs::path pkg = *found;
        expect(fatal(fs::is_regular_file(pkg / "interface/mathkit.ixx") && fs::is_regular_file(pkg / "interface/api.ixx")))
            << "the module interface was not published (the convention looked for .cppm)\n" << s::text(r);
        expect(fatal(!fs::exists(pkg / "interface/impl.cpp"))) << "the implementation unit was published";
        const auto manifest = s::read_file(pkg / "mcpp.toml");
        expect(fatal(s::has_line(manifest, R"(^abi +=.*-c\+\+[0-9]+")"))) << "the leg carries a C-surface tag\n" << manifest;
        expect(fatal(e2e::contains(manifest, "module_extensions"))) << "the generated manifest lists .ixx sources without declaring the extension\n" << manifest;
        s::project app{tmp / "app", {{"src/main.cpp", R"cpp(#include <cstdio>
import mathkit;
int main(){ std::printf("pack-ixx=%d\n", mk::answer()); return 0; }
)cpp"}, {"mcpp.toml", std::format(R"cpp([package]
name    = "app"
version = "0.1.0"
[dependencies]
mathkit = {{ path = "{0}" }}
[targets.app]
kind = "bin"
main = "src/main.cpp"
)cpp", host_path(pkg))}}};
        r = app.mcpp({"run"});
        expect(fatal(e2e::succeeded(r))) << "the consumer had to be told about .ixx. The package should carry it.\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "pack-ixx=42"))) << "wrong answer\n" << s::text(r);
        s::project plain{tmp / "plain", {{"src/plain.cppm", R"cpp(export module plain;
export namespace pl { int v() { return 1; } }
)cpp"}, {"mcpp.toml", R"cpp([package]
name    = "plain"
version = "0.1.0"
[build]
sources = ["src/*.cppm"]
[targets.plain]
kind = "lib"
)cpp"}}};
        r = plain.mcpp({"pack", "plain", "--pkg-format", "dir"});
        expect(fatal(e2e::succeeded(r))) << "plain pack failed\n" << s::text(r);
        const auto plainpkg = dist_dir(plain, "plain-0.1.0-");
        expect(fatal(plainpkg.has_value())) << "no plain package directory";
        expect(s::lacks(s::read_file(*plainpkg / "mcpp.toml"), "module_extensions")) << "a .cppm-only package gained a module_extensions key it does not need";
    };
    "264 pack library is relocatable"_test[s::pack][s::python3] = [] {
        // A packed shared library carries no loader search path (#460); the consumer starts
        // against it with no injected environment; restoring a stale RUNPATH on the library
        // makes the consumer fail (the guard can see the defect), and the packed file restores it.
        const auto tmp = s::case_dir();
        s::project lib{tmp / "mathkit", {{"src/mathkit.cppm", R"cpp(export module mathkit;
export namespace mk { int answer(); }
)cpp"}, {"src/impl.cpp", R"cpp(module mathkit;
namespace mk { int answer() { return 42; } }
)cpp"}, {"mcpp.toml", R"cpp([package]
name    = "mathkit"
version = "0.1.0"
[build]
sources = ["src/*.cppm", "src/*.cpp"]
[targets.mathkit-shared]
kind   = "shared"
soname = "libmathkit.so.1"
)cpp"}}};
        auto r = lib.mcpp({"pack", "mathkit-shared"});
        expect(fatal(e2e::succeeded(r))) << "pack\n" << s::text(r);
        const auto found = dist_dir(lib, "mathkit-0.1.0-");
        expect(fatal(found.has_value())) << "no package directory\n" << s::text(r);
        const fs::path pkg = *found;
        fs::path libdir = pkg / "lib/x86_64-linux-gnu";
        if (!fs::is_directory(libdir)) {
            const auto so = s::find_files(pkg / "lib", R"(libmathkit-shared\.so)");
            if (!so.empty()) libdir = so.front().parent_path();
        }
        const auto so = libdir / "libmathkit-shared.so";
        expect(fatal(fs::is_regular_file(so))) << "no .so in the package";
        int swept = 0;
        for (const auto& e : s::find_files(libdir, ".*")) {  // a file, or a link to one
            const auto h = s::read_header(e);
            if (h.kind != s::format::elf || !h.wide) continue;
            ++swept;
            expect(!h.elf_rpath && !h.elf_runpath) << "a packaged library carries a loader search path (" << h.runpath << "): " << e.filename().string();
        }
        expect(fatal(swept >= 1)) << "swept no ELF — the test proved nothing";
        // The program holds its own C++ run-time, so that the library's one is found by the library: a
        // program that shares the process's would have it loaded before the library asks.
        s::project app{tmp / "app", {{"src/main.cpp", R"cpp(#include <cstdio>
import mathkit;
int main(){ std::printf("ok=%d\n", mk::answer()); return 0; }
)cpp"}, {"mcpp.toml", std::format(R"cpp([package]
name    = "app"
version = "0.1.0"
[dependencies]
mathkit = {{ path = "{0}" }}
[targets.app]
kind = "bin"
main = "src/main.cpp"
[build]
cxx_runtime = "self-contained"
)cpp", host_path(pkg))}}};
        r = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "consumer build\n" << s::text(r);
        std::optional<fs::path> exe;
        for (const auto& f : s::find_files(app.at("target"), "app"))
            if (!exe && f.generic_string().ends_with("/bin/app")) exe = f;
        expect(fatal(exe.has_value())) << "no consumer binary";
        auto run_bare = [&] { return s::run(*exe); };  // NOT `mcpp run`: no injected environment
        auto b = run_bare();
        expect(fatal(b.status == 0 && e2e::contains(s::text(b), "ok=42"))) << "the consumer does not start against the packed library: rc=" << b.status << " out=" << s::text(b);
        fs::copy_file(so, tmp / "packed.so");
        auto pe = e2e::run({.argv = {"patchelf", "--set-rpath", "/nonexistent-machine/.mcpp/registry/data/xpkgs/xim-x-gcc/16.1.0/lib64", so.string()}});
        expect(fatal(e2e::succeeded(pe))) << "patchelf failed\n" << s::text(pe);
        b = run_bare();
        expect(fatal(b.status != 0)) << "the consumer still ran with a stale RUNPATH restored on the library: the test cannot observe the defect it exists for";
        expect(fatal(e2e::contains(s::text(b), "cannot open shared object file"))) << "the restored defect produced an unexpected failure: " << s::text(b);
        fs::copy_file(tmp / "packed.so", so, fs::copy_options::overwrite_existing);
        b = run_bare();
        expect(b.status == 0 && e2e::contains(s::text(b), "ok=42")) << "restoring the packed library did not restore the behaviour: rc=" << b.status << " out=" << s::text(b);
    };
    "265 pack strips but stays usable"_test[s::pack][s::python3] = [] {
        // `mcpp pack` ships stripped artifacts that stay usable: a static archive stays
        // linkable, a shared library loses its symbol and debug tables and still loads;
        // --no-strip and `[pack] strip = false` keep them; --debug-symbols separates them into
        // a per-triple directory and leaves a .gnu_debuglink.
        const auto tmp = s::case_dir();
        s::project lib{tmp / "mathkit", {{"src/mathkit.cppm", R"cpp(export module mathkit;
export namespace mk { int answer(); }
)cpp"}, {"src/impl.cpp", R"cpp(module mathkit;
namespace mk { int answer() { return 42; } }
)cpp"}, {"mcpp.toml", R"cpp([package]
name    = "mathkit"
version = "0.1.0"
[build]
sources = ["src/*.cppm", "src/*.cpp"]
[targets.mathkit]
kind = "lib"
[targets.mathkit-shared]
kind   = "shared"
soname = "libmathkit.so.1"
)cpp"}}};
        auto consume = [&](const fs::path& pkg, std::string_view label) {
            fs::remove_all(tmp / "consumer");
            s::project c{tmp / "consumer", {{"src/main.cpp", R"cpp(#include <cstdio>
import mathkit;
int main(){ std::printf("ok=%d\n", mk::answer()); return 0; }
)cpp"}, {"mcpp.toml", std::format(R"cpp([package]
name    = "consumer"
version = "0.1.0"
[dependencies]
mathkit = {{ path = "{0}" }}
[targets.consumer]
kind = "bin"
main = "src/main.cpp"
)cpp", host_path(pkg))}}};
            auto r = c.mcpp({"run"});
            expect(fatal(e2e::succeeded(r))) << "[" << label << "]: a consumer cannot use the stripped package\n" << s::text(r);
            expect(fatal(e2e::contains(s::text(r), "ok=42"))) << "[" << label << "]: wrong answer\n" << s::text(r);
        };
        auto pack = [&](std::vector<std::string> args, std::string_view what) {
            lib.remove("target/dist");
            args.insert(args.begin(), "pack");
            auto r = lib.mcpp(args);
            expect(fatal(e2e::succeeded(r))) << what << "\n" << s::text(r);
            const auto pkg = dist_dir(lib, "mathkit-0.1.0-");
            expect(fatal(pkg.has_value())) << what << ": no package directory";
            return std::pair{s::text(r), *pkg};
        };
        auto shared_of = [](const fs::path& pkg) {
            const auto so = s::find_files(pkg / "lib", R"(libmathkit-shared\.so)");
            expect(fatal(!so.empty())) << "no .so";
            return so.front();
        };
        auto [a_log, pkg_a] = pack({"mathkit"}, "static pack");
        expect(fatal(e2e::contains(a_log, "Stripped"))) << "the static leg was not stripped\n" << a_log;
        consume(pkg_a, "static");
        auto [b_log, pkg_b] = pack({"mathkit-shared"}, "shared pack");
        expect(fatal(e2e::contains(b_log, "Stripped"))) << "the shared leg was not stripped\n" << b_log;
        expect(fatal(!has_symtab(shared_of(pkg_b)))) << "the shared library still carries a symbol/debug table after stripping";
        consume(pkg_b, "shared");
        auto [c_log, pkg_c] = pack({"mathkit-shared", "--no-strip"}, "--no-strip pack");
        expect(fatal(s::lacks(c_log, "Stripped"))) << "--no-strip stripped anyway";
        expect(fatal(has_symtab(shared_of(pkg_c)))) << "--no-strip produced an artifact with no symbols — the flag did nothing";
        const auto saved = lib.read("mcpp.toml");
        lib.write("mcpp.toml", saved + "\n[pack]\nstrip = false\n");
        auto [d_log, pkg_d] = pack({"mathkit-shared"}, "[pack] strip pack");
        expect(fatal(s::lacks(d_log, "Stripped"))) << "[pack] strip = false was ignored";
        lib.write("mcpp.toml", saved);
        auto [e_log, pkg_e] = pack({"mathkit-shared", "--debug-symbols", "dbg"}, "--debug-symbols pack");
        const auto dbg = s::find_files(lib.at("dbg"), R"(libmathkit-shared\.so\.debug)");
        expect(fatal(!dbg.empty())) << "no separated debug file";
        const auto rel = fs::relative(dbg.front(), lib.dir()).generic_string();
        expect(fatal(std::regex_match(rel, std::regex{R"(dbg/[^/]+/libmathkit-shared\.so\.debug)"})))
            << "the debug file is not under a per-triple directory: " << rel;
        expect(fatal(has_symtab(dbg.front()))) << "the separated debug file carries no debug information";
        const auto so_e = shared_of(pkg_e);
        expect(fatal(!has_symtab(so_e))) << "--debug-symbols left the debug information in the shipped artifact too";
        bool debuglink = false;
        for (const auto& sec : s::elf_sections(so_e)) debuglink = debuglink || sec.name == ".gnu_debuglink";
        expect(debuglink) << "no .gnu_debuglink in the stripped artifact";
    };
    "828 a library states its interface"_test[s::unix_shell] = [] {
        // A library's interface is its root module and what it re-exports (#734 E6): without a
        // root the build warns (W1) and the pack names the modules it does not ship (W2) and
        // withholds both units; with a facade both ship; a consumer importing a non-public
        // module is warned (W3) naming the public ones.
        const auto tmp = s::case_dir();
        s::project lib{tmp / "lib", {{"mcpp.toml", R"cpp([package]
namespace = "probe"
name      = "flatlib"
version   = "0.1.0"

[build]
sources = ["src/alpha.cppm", "src/beta.cppm"]

[targets.flatlib]
kind = "lib"
)cpp"},
                                     {"src/alpha.cppm", "export module Alpha;\nexport int alpha() { return 1; }\n"},
                                     {"src/beta.cppm", "export module Beta;\nimport Alpha;\nexport int beta() { return alpha() + 1; }\n"}}};
        auto r = lib.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "I1: the build failed\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "without conventional lib root"))) << "I1: W1 is missing\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "impact: `mcpp pack` publishes this library without a module interface"))) << "I1: W1 has no impact line\n" << s::text(r);
        r = lib.mcpp({"pack", "flatlib"});
        expect(fatal(e2e::succeeded(r))) << "I1: the pack failed\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "exports modules Alpha, Beta that the packed form does not ship")
                     || e2e::contains(s::text(r), "exports modules Beta, Alpha that the packed form does not ship"))) << "I1: W2 does not name both modules\n" << s::text(r);
        expect(fatal(s::has_line(s::text(r), "Withheld.*alpha.cppm") && s::has_line(s::text(r), "Withheld.*beta.cppm"))) << "I1: the Withheld row does not list both units\n" << s::text(r);
        expect(fatal(s::lacks(s::text(r), "Withheld (nothing)"))) << "I1: the Withheld row still reads (nothing)";
        auto m = lib.read("mcpp.toml") + R"cpp(
[lib]
path = "src/flatlib.cppm"
)cpp";
        const std::string from = R"(sources = ["src/alpha.cppm", "src/beta.cppm"])";
        expect(fatal(m.find(from) != std::string::npos)) << "the fixture line is missing";
        m.replace(m.find(from), from.size(), R"(sources = ["src/flatlib.cppm", "src/alpha.cppm", "src/beta.cppm"])");
        lib.write("mcpp.toml", m);
        lib.write("src/flatlib.cppm", "export module probe.flatlib;\nexport import Alpha;\nexport import Beta;\n");
        r = lib.mcpp({"pack", "flatlib"});
        expect(fatal(e2e::succeeded(r))) << "I2: the pack failed\n" << s::text(r);
        expect(fatal(s::lacks(s::text(r), "does not ship"))) << "I2: W2 appeared with a facade";
        expect(fatal(s::has_line(s::text(r), "Interface.*alpha.cppm") && s::has_line(s::text(r), "Interface.*beta.cppm"))) << "I2: the facade's modules are not both shipped\n" << s::text(r);
        lib.write("src/flatlib.cppm", "export module probe.flatlib;\nexport import Alpha;\nimport Beta;\n");
        s::project app{tmp / "app", {{"mcpp.toml", R"cpp([package]
name    = "app828"
version = "0.1.0"

[dependencies]
"probe.flatlib" = { path = "../lib" }
)cpp"}, {"src/main.cpp", "import Alpha;\nint main() { return alpha() == 1 ? 0 : 1; }\n"}}};
        r = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "I3: the build importing a public module failed\n" << s::text(r);
        expect(fatal(s::lacks(s::text(r), "not one of that package's public modules"))) << "I3: a public module was warned about";
        app.write("src/main.cpp", "import Beta;\nint main() { return beta() == 2 ? 0 : 1; }\n");
        r = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "I3: the build importing a non-public module failed\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "imports 'Beta' of 'probe.flatlib', which is not one of that package's public modules"))) << "I3: W3 is missing\n" << s::text(r);
        expect(e2e::contains(s::text(r), "import a public module of 'probe.flatlib': Alpha")) << "I3: W3 does not name the public modules\n" << s::text(r);
    };

    "a library package describes itself to other build systems and to an index entry"_test[s::unix_shell] = [] {
        // Design 2026-11-27 §3.3.2, §3.3.3: a library package carries mcpp-package.json and, per
        // leg, a `.pc` from its own link intent (prefix relative to the file, `-l` of its ldflags
        // as Libs.private, `mcpp_abi`); `mcpp emit xpkg --package` writes its entry (address and
        // digest from the archive, `mcpp = "mcpp.toml"`, the .pc declared into the environment).
        // An archive mcpp pack did not write, one an earlier mcpp wrote without the description,
        // and a library package's directory taken for a source tree are refused by name.
        const auto tmp = s::case_dir();
        s::project lib{tmp / "mathkit", {
            {"src/mathkit.cppm", "export module mathkit;\nexport namespace mk { int add(int a, int b); }\n"},
            {"src/impl.cpp", "module mathkit;\nnamespace mk { int add(int a, int b) { return a + b; } }\n"},
            {"src/capi.c", "int mathkit_add(int a, int b) { return a + b; }\n"},
            {"include/mathkit_c.h", "int mathkit_add(int a, int b);\n"},
            {"LICENCE", "MIT\n"},
            {"NOTICE", "Fixture notice\n"},
            {"mcpp.toml", "[package]\nname    = \"mathkit\"\nversion = \"0.1.0\"\n[build]\n"
                          "sources      = [\"src/*.cppm\", \"src/*.cpp\", \"src/*.c\"]\ninclude_dirs = [\"include\"]\n"
                          "ldflags      = [\"-lm\"]\n[targets.mathkit]\nkind = \"lib\"\n"}}};
        auto r = lib.mcpp({"pack", "mathkit", "--pkg-format", "tar"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        const auto pkg = dist_dir(lib, "mathkit-0.1.0-");
        const auto archive = dist_file(lib, "mathkit-0.1.0-", ".tar.gz");
        expect(fatal(pkg.has_value() && archive.has_value())) << s::text(r);
        const auto pcs = s::find_files(*pkg / "lib", R"(mathkit\.pc)");
        expect(fatal(pcs.size() == 1)) << "one .pc per leg, under lib/<triple>/pkgconfig/";
        const auto pc = s::read_file(pcs.front());
        const std::string leg = pcs.front().parent_path().parent_path().filename().string();
        for (std::string_view line : {"prefix=${pcfiledir}/../../..", "Libs: -L${libdir} -lmathkit", "Libs.private: -lm",
                                      "mcpp_abi="})
            expect(e2e::contains(pc, line)) << "the .pc lacks '" << line << "':\n" << pc;
        // The description's staged shape is the contract a distribution
        // format's rewriter validates: the prefix is relative to the file and
        // libdir names the leg's directory under lib/.
        expect(e2e::contains(pc, "prefix=${pcfiledir}/../../..\n"))
            << "the .pc prefix line is not the staged shape:\n" << pc;
        expect(e2e::contains(pc, "libdir=${prefix}/lib/" + leg + "\n"))
            << "the .pc libdir line is not the staged leg path ('" << leg << "'):\n" << pc;
        const auto description = s::read_file(*pkg / "mcpp-package.json");
        expect(e2e::contains(description, R"("kind": "library")")) << description;
        // SPEC-014 §4.5.1: the package's own license files, the default
        // {LICENSE,LICENCE,COPYING,NOTICE}* selection, are staged under
        // share/licenses/<package>/ and not at the tree root.
        for (std::string_view f : {"share/licenses/mathkit/LICENCE", "share/licenses/mathkit/NOTICE"})
            expect(fatal(fs::is_regular_file(*pkg / f))) << "the library package did not stage " << f;
        expect(!fs::exists(*pkg / "LICENCE") && !fs::exists(*pkg / "NOTICE"))
            << "a license file was staged at the tree root";
        // Design 2026-11-27 §3.12.2 one: beside each leg's `.pc`, its `.cps` under
        // lib/<triple>/cps/<identity>/, the same facts in CPS's words.
        const auto cpss = s::find_files(*pkg / "lib", R"(.*mathkit\.cps)");
        expect(fatal(cpss.size() == 1)) << "one .cps per leg, under lib/<triple>/cps/<identity>/";
        expect(cpss.front().parent_path().parent_path().filename() == "cps"
               && cpss.front().parent_path().parent_path().parent_path() == pcs.front().parent_path().parent_path())
            << "the .cps is not beside the .pc: " << cpss.front();
        const auto cps = s::read_file(cpss.front());
        for (std::string_view word : {R"("cps_version": "0.15.0")", R"("cps_path": "@prefix@/lib/)", R"("isa": )",
                                      R"("type": "archive")", R"("includes": [)", R"("@prefix@/include")",
                                      R"("link_libraries": [)", R"("link_languages": [)", R"("x_mcpp_abi": )",
                                      R"("default_components": [)"})
            expect(e2e::contains(cps, word)) << "the .cps lacks '" << word << "':\n" << cps;
        // The staged CPS paths carry the same leg directory the rewriter
        // validates and replaces: `@prefix@/lib/<triple>/`.
        expect(e2e::contains(cps, std::format(R"("cps_path": "@prefix@/lib/{}/cps/)", leg)))
            << "the .cps cps_path is not the staged leg path ('" << leg << "'):\n" << cps;
        expect(e2e::contains(cps, std::format(R"("location": "@prefix@/lib/{}/)", leg)))
            << "the .cps component location is not the staged leg path ('" << leg << "'):\n" << cps;
        expect(e2e::contains(description, "/cps/") && e2e::contains(description, R"("metadata")")) << description;
        // CMake 4.3 and later reads it: the leg's directory is the prefix it searches.
        if (auto cmake = s::on_path("cmake")) {
            const auto version = s::run(*cmake, {"--version"}).out;
            std::smatch m;
            const std::string v = version;
            if (std::regex_search(v, m, std::regex(R"(cmake version ([0-9]+)\.([0-9]+))"))
                && std::pair{std::stoi(m[1]), std::stoi(m[2])} >= std::pair{4, 3}) {
                s::project cons{tmp / "cmake-consumer", {
                    {"CMakeLists.txt", "cmake_minimum_required(VERSION 4.3)\nproject(cons LANGUAGES C CXX)\n"
                                       "find_package(mathkit REQUIRED)\nadd_executable(cons main.c)\n"
                                       "target_link_libraries(cons mathkit::mathkit)\n"},
                    {"main.c", "#include <stdio.h>\n#include <mathkit_c.h>\n"
                               "int main(void) { printf(\"SUM=%d\\n\", mathkit_add(40, 2)); return 0; }\n"}}};
                const auto legPrefix = pcs.front().parent_path().parent_path().string();
                auto c = s::run(*cmake, {"-S", cons.at("").string(), "-B", cons.at("b").string(),
                                         "-DCMAKE_PREFIX_PATH=" + legPrefix});
                expect(fatal(c.status == 0)) << "CMake did not find the package's .cps:\n" << c.out << c.err;
                c = s::run(*cmake, {"--build", cons.at("b").string()});
                expect(fatal(c.status == 0)) << c.out << c.err;
                const auto exe = s::find_file(cons.at("b"), "cons");
                expect(fatal(exe.has_value()));
                expect(s::has_line(s::run(*exe).out, "^SUM=42$"));
            }
        }
        if (auto tool = s::on_path("pkg-config")) {
            auto read = s::run(*tool, {"--cflags", "--libs", "--static", "mathkit"}, {},
                               {{"PKG_CONFIG_PATH", pcs.front().parent_path().string()}});
            expect(e2e::contains(read.out, "-lmathkit") && e2e::contains(read.out, "-lm")
                   && e2e::contains(read.out, "include")) << "pkg-config read: " << read.out;
        }
        r = lib.mcpp({"emit", "xpkg", "--package", archive->string(), "--url", "https://example.org/v0.1.0"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        const auto entry = r.out;
        for (std::string_view word : {R"(mcpp = "mcpp.toml")", "https://example.org/v0.1.0/",
                                      R"(import("xim.pkgindex.library"))", "return library.install(legs)",
                                      "return library.config(legs)"})
            expect(e2e::contains(entry, word)) << "the entry lacks '" << word << "':\n" << entry;
        expect(s::has_line(entry, std::format(R"(^local legs = \{{ \["(linux|macosx|windows)-[a-z0-9_]+"\] = "lib/{}" \}}$)", leg)))
            << "the entry does not name the leg of its system:\n" << entry;
        expect(!e2e::contains(entry, "pcall")) << entry;
        // The table of the platform the archive was packed on.
        expect(s::has_line(entry, R"(^ *(linux|macosx|windows) = \{)")) << "the entry has no platform table:\n" << entry;

        // An index that knows the package by another name.
        r = lib.mcpp({"emit", "xpkg", "--package", archive->string(), "--url", "https://example.org/v0.1.0",
                      "--name", "mathkit-dev"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(s::has_line(r.out, R"(^ *name = "mathkit-dev",$)")) << r.out;
        e2e::expect_diagnostic("\\[package-name-form\\]");
        r = lib.mcpp({"emit", "xpkg", "--package", archive->string(), "--url", "https://example.org/v0.1.0",
                      "--name", "xim:mathkit"});
        expect(failed(r) && e2e::contains(s::text(r), "beginning with a letter or a digit")) << s::text(r);
        // The source tree's entry takes the name too, as one segment.
        e2e::expect_diagnostic("declares no `namespace`");
        r = lib.mcpp({"emit", "xpkg", "--name", "mathkit-dev"});
        expect(e2e::succeeded(r) && s::has_line(r.out, R"(^ *name *= "mathkit-dev",$)")) << s::text(r);
        e2e::expect_diagnostic("\\[package-name-form\\]");
        r = lib.mcpp({"emit", "xpkg", "--name", "math.kit"});
        expect(failed(r)) << s::text(r);

        // `-o` names the archive and the one directory it holds, so that its entry can be written.
        const auto named = tmp / "mathkit-dev-0.1.0.tar.gz";
        r = lib.mcpp({"pack", "mathkit", "--pkg-format", "tar", "-o", named.string()});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        r = lib.mcpp({"emit", "xpkg", "--package", named.string(), "--url", "https://example.org/v0.1.0"});
        expect(e2e::succeeded(r) && e2e::contains(r.out, "/mathkit-dev-0.1.0.tar.gz")) << s::text(r);

        // Refused by name.
        const auto foreign = tmp / "foreign-0.1.tar.gz";
        s::write_executable(tmp / "make-foreign.sh", std::format(
            "#!/bin/sh\nset -e\nmkdir -p '{0}/foreign-0.1'\necho hi > '{0}/foreign-0.1/README'\n"
            "tar -C '{0}' -czf '{1}' foreign-0.1\n", tmp.string(), foreign.string()));
        expect(fatal(s::run(tmp / "make-foreign.sh").status == 0));
        e2e::expect_diagnostic("\\[not-a-package-of-mcpp-pack\\]");
        r = lib.mcpp({"emit", "xpkg", "--package", foreign.string(), "--url", "https://example.org"});
        expect(failed(r) && e2e::contains(s::text(r), "foreign-0.1.tar.gz")) << s::text(r);
        // A library package an earlier mcpp wrote: its manifest names the writer, and it carries
        // no description.
        const auto earlier = tmp / "earlier-0.1.tar.gz";
        s::write_executable(tmp / "make-earlier.sh", std::format(
            "#!/bin/sh\nset -e\nmkdir -p '{0}/earlier-0.1'\n"
            "printf '# Generated by `2026.11.22.1`. Do not edit.\\n[package]\\nname = \"earlier\"\\nversion = \"0.1\"\\n'"
            " > '{0}/earlier-0.1/mcpp.toml'\ntar -C '{0}' -czf '{1}' earlier-0.1\n", tmp.string(), earlier.string()));
        expect(fatal(s::run(tmp / "make-earlier.sh").status == 0));
        e2e::expect_diagnostic("\\[package-without-description\\]");
        r = lib.mcpp({"emit", "xpkg", "--package", earlier.string(), "--url", "https://example.org"});
        expect(failed(r) && e2e::contains(s::text(r), "is a library package mcpp 2026.11.22.1 wrote")) << s::text(r);
        e2e::expect_diagnostic("\\[emit-inside-a-package\\]");
        r = s::mcpp({"emit", "xpkg"}, *pkg);
        expect(failed(r)) << "emit xpkg in a library package's directory was not refused: " << s::text(r);
    };

    "a library package honors license_files and cleans its stage manifest"_test = [] {
        // SPEC-014 §4.5.1: `[package] license_files` selects the library package's
        // staged licenses under share/licenses/<package>/; the root LICENSE is not
        // staged when the manifest names another file. The sibling stage manifest
        // records `closure = not-walked` with the library reason, and a failed pack
        // removes the previous tree and its sibling manifest.
        const auto tmp = s::case_dir();
        s::project lib{tmp / "mathkit", {
            {"src/mathkit.cppm", "export module mathkit;\nexport int add(int a, int b);\n"},
            {"src/impl.cpp", "module mathkit;\nint add(int a, int b) { return a + b; }\n"},
            {"LICENSE", "root license\n"},
            {"LEGAL/THIRD-PARTY.md", "third party\n"},
            {"mcpp.toml", "[package]\nname = \"mathkit\"\nversion = \"0.1.0\"\n"
                          "license_files = [\"LEGAL/THIRD-PARTY.md\"]\n"
                          "[build]\nsources = [\"src/*.cppm\", \"src/*.cpp\"]\n"
                          "[targets.mathkit]\nkind = \"lib\"\n"}}};
        auto r = lib.mcpp({"pack", "mathkit", "--pkg-format", "tar"});
        expect(fatal(e2e::succeeded(r))) << "pack failed\n" << s::text(r);
        const auto pkg = dist_dir(lib, "mathkit-0.1.0-");
        expect(fatal(pkg.has_value())) << s::text(r);
        // A single selected file keeps its file name under the package's
        // license directory; two selected files sharing a name keep their
        // relative paths (SPEC-014 §4.5.1).
        expect(fatal(fs::is_regular_file(*pkg / "share/licenses/mathkit/THIRD-PARTY.md")))
            << "license_files selection was not staged under share/licenses/mathkit";
        expect(!fs::exists(*pkg / "share/licenses/mathkit/LICENSE")
               && !fs::exists(*pkg / "LICENSE"))
            << "the default/root LICENSE was staged despite license_files";
        const auto manifests = s::find_files(lib.at("target/dist"), R"(mathkit-0\.1\.0.*\.stage-manifest)");
        expect(fatal(manifests.size() == 1)) << "no sibling stage manifest";
        const auto manifest = s::read_file(manifests.front());
        expect(fatal(manifest.starts_with("closure = not-walked\n")))
            << "a library stage manifest must say closure = not-walked:\n" << manifest;
        expect(fatal(e2e::contains(manifest, "\nreason = ")))
            << "a library stage manifest must state why the closure was not walked:\n" << manifest;

        // A declared glob that selects nothing warns and stages no license file.
        auto emptyDecl = lib.read("mcpp.toml");
        const std::string declared = "license_files = [\"LEGAL/THIRD-PARTY.md\"]";
        emptyDecl.replace(emptyDecl.find(declared), declared.size(), "license_files = [\"NO-SUCH*\"]");
        lib.write("mcpp.toml", emptyDecl);
        r = lib.mcpp({"pack", "mathkit", "--pkg-format", "tar"});
        expect(fatal(e2e::succeeded(r))) << "pack with an empty license glob failed\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "license_files selects no file")))
            << "a declared glob selecting nothing was not warned about\n" << s::text(r);
        expect(!fs::exists(*pkg / "share/licenses/mathkit/THIRD-PARTY.md"))
            << "the previous license selection survived the new pack";

        // A failing pack clears the tree and its sibling manifest from the last one.
        lib.write("src/mathkit.cppm",
                  "export module mathkit;\nexport import Alpha;\nexport import Beta;\n");
        lib.write("src/one.cppm", "export module Alpha;\nexport int alpha() { return 1; }\n");
        lib.write("src/dup/one.cppm", "export module Beta;\nexport int beta() { return 2; }\n");
        auto manifestM = lib.read("mcpp.toml");
        manifestM.replace(manifestM.find("sources = [\"src/*.cppm\""),
                          std::string("sources = [\"src/*.cppm\"").size(),
                          "sources = [\"src/*.cppm\", \"src/dup/*.cppm\"");
        lib.write("mcpp.toml", manifestM);
        auto bad = lib.mcpp({"pack", "mathkit", "--pkg-format", "tar"});
        expect(fatal(failed(bad))) << "a duplicate interface basename was packed\n" << s::text(bad);
        expect(fatal(e2e::contains(s::text(bad), "two interface units are both called 'one.cppm'")))
            << "the pack failed for another reason\n" << s::text(bad);
        expect(!fs::exists(manifests.front()))
            << "a failed pack left the previous sibling stage manifest behind";
    };
    "a native package and an openkal package of one library are merged and described for every system"_test[s::llvm] = [] {
        // SPEC-014 §4.6 and §8.1: the library of this machine and the images of openkal, packed apart and
        // merged, are one package; its entry, under the name an index knows it by, serves the three systems,
        // depends on the images' run-time, and names nothing of the machine that packed it.
        // MCPP_E2E_OPENKAL_PLATFORM names a platform to use instead of the engine's.
        if (host_arch.empty()) skip("no ok-image row for this machine");
        const auto target = std::string(host_arch) + "-openkal";
        const auto tmp = s::case_dir();
        const auto given = s::env("MCPP_E2E_OPENKAL_PLATFORM").value_or("");
        s::project lib{tmp / "tiny", {
            {"include/tiny.h", "#ifdef __cplusplus\nextern \"C\" {\n#endif\nchar* tiny_copy(const char* text);\n"
                               "#ifdef __cplusplus\n}\n#endif\n"},
            // It calls the C library, so that its image needs the run-time.
            {"src/tiny.c", "#include \"tiny.h\"\n#include <stdlib.h>\n#include <string.h>\n"
                           "char* tiny_copy(const char* text) {\n    size_t n = strlen(text) + 1;\n"
                           "    char* copy = malloc(n);\n    return copy ? memcpy(copy, text, n) : 0;\n}\n"},
            {"mcpp.toml", "[package]\nname    = \"tiny\"\nversion = \"0.1.0\"\n\n[targets.tiny]\nkind = \"lib\"\n" +
                          (given.empty() ? std::string{} : std::format(
                              "\n[target.'cfg(os = \"openkal\")']\nplatform = {{ path = '{}' }}\n", given))}}};
        const auto images = tmp / "tiny-openkal.tar.gz";
        auto r = lib.mcpp({"pack", "--target", target, "-o", images.string()});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        // An interface is made by the program the platform names (openkal-platform 0.34.0).
        fs::path platform = given;
        if (given.empty()) {
            const auto env = lib.mcpp({"self", "env", "--target", target, "--format", "json"});
            expect(fatal(e2e::succeeded(env))) << s::text(env);
            const auto version = s::json(env.out)["data"]["platform"]["version"].get<std::string>();
            const auto found = s::glob(s::shared_home() / "xpkgs/mcpplibs-x-openkal-platform" / version, "*/mcpp.toml");
            expect(fatal(found.size() == 1)) << "the platform " << version << " is not in the home";
            platform = found.front().parent_path();
        }
        if (!e2e::contains(s::read_file(platform / "mcpp.toml"), "\ninterface "))
            skip("the platform names no program that makes a library's interface");

        const auto native = tmp / "tiny-native.tar.gz";
        r = lib.mcpp({"pack", "-o", native.string()});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        const auto merged = tmp / "tiny-0.1.0.tar.gz";
        r = lib.mcpp({"pack", "--merge", native.string(), "--merge", images.string(), "-o", merged.string()});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        r = lib.mcpp({"emit", "xpkg", "--package", merged.string(), "--url", "https://example.org/v0.1.0",
                      "--name", "tiny-dev"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        const auto entry = r.out;
        expect(s::has_line(entry, R"(^ *name = "tiny-dev",$)")) << entry;
        for (std::string_view system : {"linux", "macosx", "windows"})
            expect(s::has_line(entry, std::format(R"(^ *{} = \{{)", system))) << "no block for " << system << ":\n" << entry;
        for (std::string_view word : {R"(import("xim.pkgindex.library"))", "return library.install(legs)",
                                      "return library.config(legs)", "xim:libokrt@>="})
            expect(e2e::contains(entry, word)) << "the entry lacks '" << word << "':\n" << entry;
        expect(s::has_line(entry, std::format(R"(^local legs = \{{ \["(linux|macosx|windows)-{0}"\] = "lib/{0}-[a-z0-9_-]+" \}}$)",
                                              host_arch)))
            << "the entry does not name the native leg:\n" << entry;
        for (const auto& local : {tmp.string(), s::shared_home().string(), std::string("fnv1a:")})
            expect(!e2e::contains(entry, local)) << "the entry names '" << local << "':\n" << entry;
    };

    "a provider format is refused for a multi-leg library and the format set is the union of every leg"_test[s::gcc][s::musl] = [] {
        // Two legs: a provider activated only on the musl leg still declares `zap`
        // for the plan, so `bogus` lists it and `zap` is recognized. A multi-leg
        // library cannot be handed to a provider (one staged tree, one
        // architecture), so the refusal arrives before compilation and names the
        // way out.
        const auto tmp = s::case_dir();
        s::project lib{tmp / "mathkit", {
            {"src/mathkit.cppm", "export module mathkit;\nexport int add(int a, int b);\n"},
            {"src/impl.cpp", "module mathkit;\nint add(int a, int b) { return a + b; }\n"},
            {"mcpp.toml", "[package]\nname = \"mathkit\"\nversion = \"0.1.0\"\n"
                          "[build]\nsources = [\"src/*.cppm\", \"src/*.cpp\"]\n"
                          "[targets.mathkit]\nkind = \"lib\"\n"},
            {"build.mcpp", R"cpp(import mcpp;
import std;
int main() {
    if (std::string_view(mcpp::target()) == "x86_64-linux-musl")
        mcpp::provides_pack_format("zap");
    return 0;
}
)cpp"}}};
        auto r = lib.mcpp({"pack", "mathkit", "--target", "x86_64-linux-gnu",
                           "--target", "x86_64-linux-musl", "--pkg-format", "bogus"});
        expect(fatal(failed(r) && r.status == 2)) << "unknown format was accepted\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "available in this build: tar, zip, dir, single-file, polyglot, zap")))
            << "the refusal did not include the format declared only on the second leg\n" << s::text(r);
        expect(fatal(s::lacks(s::text(r), "Compiling mathkit"))) << "the refusal arrived after a compile";
        r = lib.mcpp({"pack", "mathkit", "--target", "x86_64-linux-gnu",
                      "--target", "x86_64-linux-musl", "--pkg-format", "zap"});
        expect(fatal(failed(r) && r.status == 2)) << "a multi-leg library was dispatched to a provider\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "cannot package library 'mathkit' for 2 targets")))
            << "the multi-leg refusal does not say why\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "--target <triple> --pkg-format zap")))
            << "the multi-leg refusal does not give the target route\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "tar | zip | dir")))
            << "the multi-leg refusal does not give the built-in route\n" << s::text(r);
        expect(fatal(s::lacks(s::text(r), "Compiling mathkit"))) << "the multi-leg refusal arrived after a compile";
    };
    "a build-dependency package provides a library format, selected by its feature"_test[s::gcc] = [] {
        // The provider a real consumer uses is a package of [build-dependencies], its
        // host module activated by a feature, not an inline build.mcpp in the project
        // root. `[pack] format = ["zap"]` selects it without a CLI flag, and the JSON
        // report carries the resolved format and targets for every artifact.
        const auto tmp = s::case_dir();
        s::project zapper{tmp / "zapper", {
            {"src/zapper.cppm", "export module zapper;\nexport int zapper_marker() { return 0; }\n"},
            {"src/api.cppm", R"cpp(export module zapper.api;
import mcpp;
import std;
export namespace zapper {
inline bool generate() {
    mcpp::provides_pack_format("zap");
    if (std::string_view(mcpp::pack_format()) != "zap") return true;
    auto submit = [](const char* id, const std::string& src, const std::string& dst) {
        mcpp::action a;
        a.id = id;
        a.role = "artifact";
        a.description = "ZAP";
        a.arg("${mcpp.self}").arg("stage").arg("--verify").arg("content")
         .arg("--output").arg(dst.c_str()).arg(src.c_str())
         .input("${mcpp.stage_dir}")
         .output(dst.c_str())
         .submit();
    };
    const std::string out = mcpp::out_dir();
    submit("zap", "${mcpp.stage_dir}/mcpp-package.json", out + "/mathkit.zap");
    submit("zap-info", "${mcpp.stage_dir}/mcpp.toml", out + "/mathkit.zap.info");
    return true;
}
}
)cpp"},
            {"mcpp.toml", "[package]\nname = \"zapper\"\nversion = \"0.1.0\"\n"
                          "[language]\nstandard = \"c++23\"\nmodules = true\nimport_std = true\n"
                          "[build]\nsources = [\"src/zapper.cppm\"]\n"
                          "[features]\ndefault = []\n"
                          "[features.zap]\nsources = [\"src/api.cppm\"]\n"
                          "[targets.zapper]\nkind = \"lib\"\n"}}};
        s::project lib{tmp / "mathkit", {
            {"src/mathkit.cppm", "export module mathkit;\nexport int add(int a, int b);\n"},
            {"src/impl.cpp", "module mathkit;\nint add(int a, int b) { return a + b; }\n"},
            {"LICENSE", "MIT\n"},
            {"README.md", "# mathkit\n"},
            {"mcpp.toml", "[package]\nname = \"mathkit\"\nversion = \"0.1.0\"\n"
                          "[language]\nstandard = \"c++23\"\nmodules = true\nimport_std = true\n"
                          "[build]\nsources = [\"src/*.cppm\", \"src/*.cpp\"]\n"
                          "[pack]\nformat = [\"zap\"]\n"
                          "[build-dependencies]\n"
                          "zapper = { path = \"../zapper\", features = [\"zap\"], host-module = true }\n"
                          "[targets.mathkit]\nkind = \"lib\"\n"},
            {"build.mcpp", "import mcpp;\nimport zapper.api;\nint main() { return zapper::generate() ? 0 : 1; }\n"}}};
        auto r = lib.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "plain build failed\n" << s::text(r);
        expect(fatal(!s::find_file(lib.at("target"), "mathkit.zap").has_value()))
            << "a plain build produced the package";
        r = lib.mcpp({"pack", "mathkit", "--message-format", "json"});
        expect(fatal(e2e::succeeded(r))) << "pack with [pack] format = [\"zap\"] failed\n" << s::text(r);
        const auto envelope = nlohmann::json::parse(r.out);
        const auto& artifacts = envelope["data"]["artifacts"];
        expect(fatal(artifacts.size() == 2u)) << "expected two artifacts, got " << artifacts.size() << "\n" << r.out;
        for (const auto& a : artifacts) {
            expect(fatal(a["format"] == "zap")) << "the JSON report did not use the resolved format\n" << a.dump();
            expect(fatal(a["type"] == "file")) << a.dump();
            expect(fatal(a["targets"].is_array() && a["targets"].size() == 1u))
                << "all artifacts carry the staged leg's targets\n" << a.dump();
        }
        const auto staged = s::find_files(lib.at("target/dist"), R"(mathkit-0\.1\.0.*\.stage-manifest)");
        expect(fatal(staged.size() == 1)) << "no sibling stage manifest";
        const auto m = s::read_file(staged.front());
        expect(fatal(m.starts_with("closure = not-walked\n") && e2e::contains(m, "\nreason = ")))
            << "the library stage manifest must be not-walked with a reason:\n" << m;
        auto manifestText = lib.read("mcpp.toml");
        const std::string oldList = "format = [\"zap\"]";
        manifestText.replace(manifestText.find(oldList), oldList.size(), "format = [\"zap\", \"tar\"]");
        lib.write("mcpp.toml", manifestText);
        r = lib.mcpp({"pack", "mathkit"});
        expect(fatal(failed(r) && r.status == 2)) << "a [pack] format list was accepted for a library\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "[pack] format 'zap,tar' names several containers")))
            << "the refusal does not name the manifest list\n" << s::text(r);
    };
    "a library's staged tree is handed to a format a package provides"_test[s::gcc] = [] {
        // A library package has one staged tree, and a provider format consumes it in the same
        // two passes a program's pack uses: the action is introduced only by the pass that asks
        // for the format, names `${mcpp.stage_dir}`, and the tree carries mcpp-package.json and
        // its stage manifest. Unknown formats are refused before a compile; a list is refused;
        // `-o <directory>/` copies the provider's output.
        const auto tmp = s::case_dir();
        s::project lib{tmp / "mathkit", {
            {"src/mathkit.cppm", "export module mathkit;\nexport int add(int a, int b);\n"},
            {"src/impl.cpp", "module mathkit;\nint add(int a, int b) { return a + b; }\n"},
            {"include/mathkit.h", "int add_c(int a, int b);\n"},
            {"src/capi.c", "int add_c(int a, int b) { return a + b; }\n"},
            {"LICENSE", "MIT\n"},
            {"mcpp.toml", "[package]\nname = \"mathkit\"\nversion = \"0.1.0\"\n"
                          "[build]\nsources = [\"src/*.cppm\", \"src/*.cpp\", \"src/*.c\"]\n"
                          "include_dirs = [\"include\"]\n"
                          "[targets.mathkit]\nkind = \"shared\"\nsoname = \"libmathkit.so.1\"\n"},
            {"build.mcpp", R"cpp(import mcpp;
import std;
int main() {
    mcpp::provides_pack_format("zap");
    if (std::string_view(mcpp::pack_format()) != "zap") return 0;
    const std::string root = mcpp::manifest_dir();
    const std::string out = std::string(mcpp::out_dir()) + "/mathkit.zap";
    mcpp::action a;
    a.id = "zap";
    a.role = "artifact";
    a.description = "ZAP";
    a.arg((root + "/dist.sh").c_str())
     .arg(mcpp::package_version())
     .arg("${mcpp.stage_dir}")
     .arg(out.c_str())
     .input("${mcpp.stage_dir}")
     .output(out.c_str())
     .submit();
    return 0;
}
)cpp"}}};
        s::write_executable(lib.at("dist.sh"), R"cpp(#!/bin/sh
set -e
version="$1"; stage="$2"; out="$3"
{
  echo "version=$version"
  test -f "$stage/mcpp-package.json" && echo "package-json=yes"
  test -f "$stage/interface/mathkit.cppm" && echo "interface=yes"
  test -f "$stage/include/mathkit.h" && echo "header=yes"
  test -f "$stage/share/licenses/mathkit/LICENSE" && echo "license=yes"
  echo "libs:"
  find "$stage/lib" -type f -o -type l | sed "s|$stage/||" | sort
} > "$out"
)cpp");
        auto r = lib.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "plain build failed\n" << s::text(r);
        expect(fatal(!s::find_file(lib.at("target"), "mathkit.zap").has_value())) << "a plain build produced the package";
        r = lib.mcpp({"pack", "mathkit", "--pkg-format", "bogus"});
        expect(fatal(failed(r) && r.status == 2)) << "unknown format was accepted\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "unknown --pkg-format 'bogus'"))) << "the refusal does not name the value\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "available in this build: tar, zip, dir, single-file, polyglot, zap"))) << "the refusal does not list zap\n" << s::text(r);
        expect(fatal(s::lacks(s::text(r), "Compiling mathkit"))) << "the refusal arrived after a compile";
        const auto absent = tmp / "absent";
        r = lib.mcpp({"pack", "mathkit", "--pkg-format", "bogus",
                      "--output", absent.string() + "/"});
        expect(fatal(failed(r) && r.status == 2)) << "unknown format with -o was accepted\n" << s::text(r);
        expect(fatal(!fs::exists(absent)))
            << "a pack refused before writing created the -o directory";
        r = lib.mcpp({"pack", "mathkit", "--pkg-format", "zap,tar"});
        expect(fatal(failed(r) && r.status == 2)) << "a format list was accepted for a library\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "--pkg-format 'zap,tar' names several containers")))
            << "the refusal does not name the whole list\n" << s::text(r);
        r = lib.mcpp({"pack", "mathkit", "--pkg-format", "zap"});
        expect(fatal(e2e::succeeded(r))) << "pack --pkg-format zap failed\n" << s::text(r);
        const auto zap = s::find_file(lib.at("target"), "mathkit.zap");
        expect(fatal(zap.has_value())) << "no artifact was produced\n" << s::text(r);
        const auto content = s::read_file(*zap);
        for (std::string_view line : {"version=0.1.0", "package-json=yes", "interface=yes", "header=yes", "license=yes"})
            expect(e2e::contains(content, line)) << "the provider did not see '" << line << "':\n" << content;
        expect(e2e::contains(content, "lib/x86_64-linux-gnu/libmathkit.so.1"))
            << "the library is not in the staged tree:\n" << content;
        const auto manifests = s::find_files(lib.at("target/dist"), R"(.*\.stage-manifest)");
        expect(fatal(!manifests.empty())) << "the library staged no stage manifest";
        const auto manifest = s::read_file(manifests.front());
        expect(fatal(manifest.starts_with("closure = not-walked\n") && e2e::contains(manifest, "\nreason = ")))
            << "the staged library manifest must be not-walked with a reason:\n" << manifest;
        r = lib.mcpp({"pack", "mathkit", "--pkg-format", "zap", "--output", (tmp / "out").string() + "/"});
        expect(fatal(e2e::succeeded(r))) << "pack -o <dir>/ failed\n" << s::text(r);
        expect(fatal(fs::is_regular_file(tmp / "out" / "mathkit.zap")))
            << "the provider's output was not copied into the output directory\n" << s::text(r);
        r = lib.mcpp({"pack", "mathkit", "--pkg-format", "zap", "--message-format", "json"});
        expect(fatal(e2e::succeeded(r))) << "pack json failed\n" << s::text(r);
        expect(fatal(e2e::contains(r.out, "\"format\": \"zap\""))) << "the JSON report does not name the format\n" << r.out;
        expect(fatal(e2e::contains(r.out, "mathkit.zap"))) << "the JSON report does not list the artifact\n" << r.out;
        const auto env = nlohmann::json::parse(r.out);
        const auto& arts = env["data"]["artifacts"];
        expect(fatal(arts.size() == 1u && arts[0]["targets"].is_array() && arts[0]["targets"].size() == 1u))
            << "the library artifact does not carry its leg's targets\n" << r.out;
        // A provider that exits 0 and writes nothing fails before placement and
        // creates no -o directory.
        s::write_executable(lib.at("dist.sh"), "#!/bin/sh\nexit 0\n");
        const auto noout = tmp / "noout";
        r = lib.mcpp({"pack", "mathkit", "--pkg-format", "zap",
                      "--output", noout.string() + "/"});
        expect(fatal(failed(r))) << "a provider that produced nothing was accepted\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "reported success and produced nothing")))
            << "the failure does not say the provider wrote nothing\n" << s::text(r);
        expect(fatal(!fs::exists(noout)))
            << "a failed pack created the -o directory";
    };
    "a dependency's link flags under a condition on a layer reach the link"_test[s::gcc] = [] {
        // `[target.'cfg(c++-abi = ...)'.build] ldflags` of a dependency is answered once the
        // layers are resolved, after its flags joined the program's link line.
        const auto tmp = s::case_dir();
        s::project dep{tmp / "answer", {{"mcpp.toml", "[package]\nname    = \"answer\"\nversion = \"0.1.0\"\n\n"
                                                      "[targets.answer]\nkind = \"lib\"\n\n"
                                                      "[target.'cfg(c++-abi = \"libstdc++\")'.build]\nldflags = [\"-Wl,--defsym=alias_of_answer=answer\"]\n"},
                                        {"src/answer.cpp", "extern \"C\" int answer() { return 42; }\n"}}};
        s::project app{tmp / "app", {{"mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[dependencies]\nanswer = { path = \"../answer\" }\n"},
                                     {"src/main.cpp", "#include <cstdio>\nextern \"C\" int alias_of_answer();\nint main() { std::printf(\"alias=%d\\n\", alias_of_answer()); }\n"}}};
        const auto r = app.mcpp({"run"});
        expect(fatal(e2e::succeeded(r))) << "the program did not link\n" << s::text(r);
        expect(e2e::contains(s::text(r), "alias=42")) << s::text(r);
    };
    "a fat package gives each C++ library its own and refuses the other"_test[s::gcc][s::llvm] = [] {
        // Two legs of one triple, one per C++ library, selected by a condition on the layer. A
        // consumer links the one of its own; a package whose link line names the other one is
        // refused, although one of its artifacts fits.
        const auto tmp = s::case_dir();
        const s::files sources = {{"src/mathkit.cppm", "export module mathkit;\nimport std;\nexport namespace mk { std::size_t length(const std::string& s); }\n"},
                                  {"src/impl.cpp", "module mathkit;\nnamespace mk { std::size_t length(const std::string& s) { return s.size(); } }\n"}};
        const std::string lib = "[package]\nname    = \"mathkit\"\nversion = \"0.1.0\"\n\n[targets.mathkit]\nkind = \"lib\"\n";
        s::project gnu{tmp / "gnu", sources};
        gnu.write("mcpp.toml", lib);
        s::project clang{tmp / "clang", sources};
        clang.write("mcpp.toml", lib + "\n[toolchain]\ndefault = \"llvm@23.1.3\"\n");
        for (auto* p : {&gnu, &clang}) {
            const auto r = p->mcpp({"pack", "mathkit", "--pkg-format", "dir", "-o", p->at("package").string()});
            expect(fatal(e2e::succeeded(r))) << "pack failed\n" << s::text(r);
        }
        const auto first = s::read_file(gnu.at("package/mcpp.toml"));
        const auto second = s::read_file(clang.at("package/mcpp.toml"));
        const auto triple = s::glob(gnu.at("package/lib"), "*").front().filename().string();
        const auto build = line_of(first, "[target.'cfg(");
        expect(fatal(build.ends_with("))'.build]"))) << first;
        const auto predicate = build.substr(0, build.size() - std::string_view("))'.build]").size());
        const auto runtime = predicate + "))'.runtime]";

        // The fat package: the first package, its leg and the second's side by side.
        const auto fat = tmp / "fat";
        fs::copy(gnu.at("package"), fat, fs::copy_options::recursive);
        const auto legs = fat / "lib" / triple;
        fs::create_directories(legs / "libstdcxx");
        fs::create_directories(legs / "libcxx");
        fs::rename(legs / "libmathkit.a", legs / "libstdcxx/libmathkit.a");
        fs::copy_file(clang.at("package/lib") / triple / "libmathkit.a", legs / "libcxx/libmathkit.a");
        auto relocated = [&](std::string text, std::string_view abi) {
            const auto from = "lib/" + triple;
            const auto to = from + "/" + std::string(abi);
            for (auto at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size()))
                text.replace(at, from.size(), to);
            return text;
        };
        auto artifact = [&](const std::string& manifest) {
            const auto at = manifest.find("[[runtime.artifacts]]");
            return manifest.substr(at, manifest.find("[[runtime.artifacts]]", at + 1) - at);
        };
        auto compose = [&](bool conditioned) {
            std::string out = first.substr(0, first.find(build));
            for (auto const& [manifest, abi, layer] : {std::tuple{first, "libstdcxx", "libstdc++"},
                                                       std::tuple{second, "libcxx", "libc++"}}) {
                if (!conditioned && std::string_view(abi) == "libcxx") break;
                const auto condition = conditioned ? std::format("{}, c++-abi = \"{}\"))'", predicate, layer)
                                                   : predicate + "))'";
                out += condition + ".build]\n" + relocated(table_body(manifest, build), abi) + "\n";
                out += condition + ".runtime]\n" + relocated(table_body(manifest, runtime), abi) + "\n";
            }
            out += relocated(artifact(first), "libstdcxx") + relocated(artifact(second), "libcxx");
            const auto rest = first.find("[[runtime.artifacts]]", first.find("[[runtime.artifacts]]") + 1);
            if (rest != std::string::npos) out += first.substr(rest);
            return out;
        };

        const std::string main = "import std;\nimport mathkit;\nint main() { std::println(\"length={}\", mk::length(\"openkal\")); }\n";
        const std::string user = "[package]\nname    = \"use\"\nversion = \"0.1.0\"\n\n[dependencies]\nmathkit = { path = \"../fat\" }\n";
        s::project by_gnu{tmp / "use-gnu", {{"src/main.cpp", main}}};
        by_gnu.write("mcpp.toml", user);
        s::project by_clang{tmp / "use-clang", {{"src/main.cpp", main}}};
        by_clang.write("mcpp.toml", user + "\n[toolchain]\ndefault = \"llvm@23.1.3\"\n");

        s::project{fat, {{"mcpp.toml", compose(true)}}};
        for (auto const* p : {&by_gnu, &by_clang}) {
            const auto r = p->mcpp({"run"});
            expect(fatal(e2e::succeeded(r))) << "a consumer of the fat package did not build or run\n" << s::text(r) << compose(true);
            expect(e2e::contains(s::text(r), "length=7")) << s::text(r);
        }

        s::project{fat, {{"mcpp.toml", compose(false)}}};
        by_clang.remove("target");
        const auto r = by_clang.mcpp({"build"});
        expect(fatal(failed(r))) << "a build that links the libstdc++ archive under libc++ was accepted\n" << s::text(r);
        expect(e2e::contains(s::text(r), "this build links lib/" + triple + "/libstdcxx/libmathkit.a")) << s::text(r);
    };
    "a library packed in both forms links the one its consumer asks for"_test[s::gcc] = [] {
        // `[pack] linkage` writes both forms in one pack (SPEC-014 §1.4): the archive in the
        // leg's directory, the shared library in its `shared/`. A consumer links the archive,
        // and the shared library when its dependency states `linkage = "shared"`. `--linkage`
        // states over `[pack] linkage`.
        const auto tmp = s::case_dir();
        s::project lib{tmp / "mathkit", {{"mcpp.toml", "[package]\nname    = \"mathkit\"\nversion = \"0.1.0\"\n\n"
                                                      "[targets.mathkit]\nkind = \"lib\"\n\n[pack]\nlinkage = [\"static\", \"shared\"]\n"},
                                         {"src/mathkit.cppm", "export module mathkit;\nexport namespace mk { int add(int a, int b); }\n"},
                                         {"src/impl.cpp", "module mathkit;\nnamespace mk { int add(int a, int b) { return a + b; } }\n"}}};
        auto r = lib.mcpp({"pack", "mathkit", "--pkg-format", "dir", "-o", (tmp / "both").string()});
        expect(fatal(e2e::succeeded(r))) << "pack failed\n" << s::text(r);
        const auto legs = s::glob(tmp / "both/lib", "*");
        expect(fatal(legs.size() == 1u)) << s::text(r);
        expect(fs::is_regular_file(legs.front() / "libmathkit.a")) << s::text(r);
        expect(fs::is_regular_file(legs.front() / "shared/libmathkit.so")) << s::text(r);

        const std::string main = "import std;\nimport mathkit;\nint main() { std::println(\"sum={}\", mk::add(2, 3)); }\n";
        auto uses = [&](std::string_view dir, std::string_view package, std::string_view extra) {
            s::project app{tmp / dir, {{"mcpp.toml", std::format("[package]\nname    = \"use\"\nversion = \"0.1.0\"\n\n"
                                                                 "[dependencies]\nmathkit = {{ path = \"../{}\"{} }}\n", package, extra)},
                                       {"src/main.cpp", main}}};
            const auto built = app.mcpp({"run"});
            expect(fatal(e2e::succeeded(built))) << "the consumer did not build or run\n" << s::text(built);
            expect(e2e::contains(s::text(built), "sum=5")) << s::text(built);
            return std::pair{program_needs(app, "use"), s::text(built)};
        };
        const auto [archive, first] = uses("static", "both", "");
        expect(!std::ranges::contains(archive, std::string("libmathkit.so"))) << first;
        const auto [shared, second] = uses("shared", "both", ", linkage = \"shared\"");
        expect(std::ranges::contains(shared, std::string("libmathkit.so"))) << second;

        r = lib.mcpp({"pack", "mathkit", "--linkage", "static", "--pkg-format", "dir", "-o", (tmp / "only").string()});
        expect(fatal(e2e::succeeded(r))) << "pack --linkage static failed\n" << s::text(r);
        const auto only = s::glob(tmp / "only/lib", "*");
        expect(fatal(only.size() == 1u)) << s::text(r);
        expect(!fs::exists(only.front() / "shared")) << s::text(r);
        const auto [asked, third] = uses("asked", "only", ", linkage = \"shared\"");
        expect(!std::ranges::contains(asked, std::string("libmathkit.so"))) << third;
        expect(e2e::contains(third, "is a packaged library and ships only a static leg")) << third;
    };
    "a library package names its shared library as a build that depends on the package does"_test[s::gcc] = [] {
        // SPEC-014 §4.8: `high`, packed over `low` built in its graph, needs `libacme_low.so`, and
        // the package of `low` holds a file of that name, so a program that takes both packages
        // runs. The archive keeps the target's name; a consumer's `linkage = "shared"` finds the
        // shared library by its own.
        const auto tmp = s::case_dir();
        const auto library = [&](std::string_view name, std::string_view source, std::string_view dependencies) {
            s::project p{tmp / name, {{"mcpp.toml", std::format("[package]\nnamespace = \"acme\"\nname      = \"{0}\"\nversion   = \"0.1.0\"\n\n"
                                                                "[targets.{0}]\nkind = \"lib\"\n{1}", name, dependencies)},
                                      {std::format("src/{}.c", name), std::string(source)},
                                      {std::format("include/{}.h", name), std::format("int {}_value(void);\n", name)}}};
            const auto package = tmp / std::format("{}-pkg", name);
            const auto r = p.mcpp({"pack", std::string(name), "--linkage", "static,shared", "--pkg-format", "dir", "-o", package.string()});
            expect(fatal(e2e::succeeded(r))) << "the pack of " << name << " failed\n" << s::text(r);
            const auto legs = s::glob(package / "lib", "*");
            expect(fatal(legs.size() == 1u)) << s::text(r);
            expect(fs::is_regular_file(legs.front() / std::format("lib{}.a", name))) << s::text(r);
            const auto shared = legs.front() / std::format("shared/libacme_{}.so", name);
            expect(fatal(fs::is_regular_file(shared))) << s::text(r);
            return s::read_header(shared);
        };
        const auto low = library("low", "int low_value(void) { return 40; }\n", "");
        expect(low.soname == "libacme_low.so") << low.soname;
        const auto high = library("high", "#include \"low.h\"\nint high_value(void) { return low_value() + 2; }\n",
                                  "\n[dependencies]\nacme.low = { path = \"../low\", linkage = \"shared\" }\n");
        expect(std::ranges::contains(high.needed, "libacme_low.so")) << "the library over it names another file";

        s::project app{tmp / "app", {{"mcpp.toml", "[package]\nname    = \"use\"\nversion = \"0.1.0\"\n\n"
                                                   "[targets.use]\nkind = \"bin\"\nmain = \"src/main.c\"\n\n[dependencies]\n"
                                                   "acme.low  = { path = \"../low-pkg\", linkage = \"shared\" }\n"
                                                   "acme.high = { path = \"../high-pkg\", linkage = \"shared\" }\n"},
                                     {"src/main.c", "#include \"high.h\"\n#include <stdio.h>\n"
                                                    "int main(void) { printf(\"value=%d\\n\", high_value()); return 0; }\n"}}};
        const auto ran = app.mcpp({"run"});
        expect(fatal(e2e::succeeded(ran))) << s::text(ran);
        expect(e2e::contains(s::text(ran), "value=42")) << s::text(ran);
        expect(std::ranges::contains(program_needs(app, "use"), std::string("libacme_high.so"))) << s::text(ran);
    };
    "each toolchain of a library pack writes the leg of its C++ library"_test[s::gcc][s::llvm] = [] {
        // `--toolchain` repeated, and `[pack] toolchains` when none is given: one leg per C++
        // library under `lib/<triple>/`, selected by a condition on it. Two toolchains of one
        // C++ library are refused.
        const auto tmp = s::case_dir();
        const auto gcc = std::format("gcc@{}", s::gcc_version());
        const auto llvm = std::format("llvm@{}", s::llvm_version());
        const std::string manifest = "[package]\nname    = \"mathkit\"\nversion = \"0.1.0\"\n\n[targets.mathkit]\nkind = \"lib\"\n";
        s::project lib{tmp / "mathkit", {{"src/mathkit.cppm", "export module mathkit;\nimport std;\nexport namespace mk { std::size_t length(const std::string& s); }\n"},
                                         {"src/impl.cpp", "module mathkit;\nnamespace mk { std::size_t length(const std::string& s) { return s.size(); } }\n"}}};
        lib.write("mcpp.toml", manifest + std::format("\n[pack]\ntoolchains = [\"{}\", \"{}\"]\n", gcc, llvm));
        auto r = lib.mcpp({"pack", "mathkit", "--pkg-format", "dir", "-o", (tmp / "fat").string()});
        expect(fatal(e2e::succeeded(r))) << "pack failed\n" << s::text(r);
        const auto triples = s::glob(tmp / "fat/lib", "*");
        expect(fatal(triples.size() == 1u)) << s::text(r);
        expect(fs::is_regular_file(triples.front() / "libstdcxx/libmathkit.a")) << s::text(r);
        expect(fs::is_regular_file(triples.front() / "libcxx/libmathkit.a")) << s::text(r);
        const auto written = s::read_file(tmp / "fat/mcpp.toml");
        expect(e2e::contains(written, "c++-abi = \"libc++\"")) << written;
        expect(e2e::contains(written, "c++-abi = \"libstdc++\"")) << written;

        const std::string main = "import std;\nimport mathkit;\nint main() { std::println(\"length={}\", mk::length(\"openkal\")); }\n";
        const std::string user = "[package]\nname    = \"use\"\nversion = \"0.1.0\"\n\n[dependencies]\nmathkit = { path = \"../fat\" }\n";
        for (auto const& [dir, toolchain] : {std::pair{"by-gcc", gcc}, std::pair{"by-llvm", llvm}}) {
            s::project app{tmp / dir, {{"mcpp.toml", user}, {"src/main.cpp", main}}};
            const auto built = app.mcpp({"run", "--toolchain", toolchain});
            expect(fatal(e2e::succeeded(built))) << toolchain << "\n" << s::text(built);
            expect(e2e::contains(s::text(built), "length=7")) << s::text(built);
        }

        // The command's `--toolchain` states over `[pack] toolchains`.
        r = lib.mcpp({"pack", "mathkit", "--toolchain", llvm, "--pkg-format", "dir", "-o", (tmp / "one").string()});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        const auto one = s::glob(tmp / "one/lib", "*");
        expect(fatal(one.size() == 1u && fs::is_regular_file(one.front() / "libmathkit.a"))) << s::text(r);

        r = lib.mcpp({"pack", "mathkit", "--toolchain", gcc, "--toolchain", "gcc@" + s::gcc_version().substr(0, s::gcc_version().find('.'))});
        expect(fatal(failed(r))) << "two toolchains of one C++ library were packed\n" << s::text(r);
        expect(e2e::contains(s::text(r), "cannot choose between the two libraries")) << s::text(r);
    };
    "the shared form of each C++ library is loaded from the directory of its own leg"_test[s::gcc][s::llvm] = [] {
        // SPEC-014 §4.8: two C++ libraries of one triple give two shared libraries of one file name,
        // so each leg states its own run-time search directory, which is searched before the list
        // of every target. That list keeps both, for an mcpp that reads no other.
        const auto tmp = s::case_dir();
        const auto gcc = std::format("gcc@{}", s::gcc_version());
        const auto llvm = std::format("llvm@{}", s::llvm_version());
        s::project lib{tmp / "mathkit", {{"mcpp.toml", std::format("[package]\nname    = \"mathkit\"\nversion = \"0.1.0\"\n\n"
                                                      "[targets.mathkit]\nkind = \"lib\"\n\n[pack]\nlinkage = [\"static\", \"shared\"]\n"
                                                      "toolchains = [\"{}\", \"{}\"]\n", gcc, llvm)},
                                         {"src/mathkit.cppm", "export module mathkit;\nimport std;\nexport namespace mk { std::size_t length(const std::string& s); }\n"},
                                         {"src/impl.cpp", "module mathkit;\nnamespace mk { std::size_t length(const std::string& s) { return s.size(); } }\n"}}};
        const auto r = lib.mcpp({"pack", "mathkit", "--pkg-format", "dir", "-o", (tmp / "fat").string()});
        expect(fatal(e2e::succeeded(r))) << "pack failed\n" << s::text(r);
        const auto written = s::read_file(tmp / "fat/mcpp.toml");
        expect(e2e::contains(written, "\n[runtime]\nruntime_search_dirs = [")) << written;
        for (auto const* dir : {"libstdcxx", "libcxx"})
            expect(e2e::contains(written, std::format("runtime_search_dirs = [\"lib/x86_64-linux-gnu/{}/shared\"]", dir))) << written;

        const std::string main = "import std;\nimport mathkit;\nint main() { std::println(\"length={}\", mk::length(\"openkal\")); }\n";
        for (auto const& [dir, toolchain] : {std::pair{"by-gcc", gcc}, std::pair{"by-llvm", llvm}}) {
            s::project app{tmp / dir, {{"mcpp.toml", "[package]\nname    = \"use\"\nversion = \"0.1.0\"\n\n[dependencies]\n"
                                                     "mathkit = { path = \"../fat\", linkage = \"shared\" }\n"},
                                       {"src/main.cpp", main}}};
            const auto built = app.mcpp({"run", "--toolchain", toolchain});
            expect(fatal(e2e::succeeded(built))) << toolchain << "\n" << s::text(built);
            expect(e2e::contains(s::text(built), "length=7")) << s::text(built);
            expect(std::ranges::contains(program_needs(app, "use"), std::string("libmathkit.so"))) << s::text(built);
        }
    };
    "[pack] features and targets are the pack's, and its options state over them"_test[s::gcc] = [] {
        const auto tmp = s::case_dir();
        s::project lib{tmp / "answer", {{"mcpp.toml", "[package]\nname    = \"answer\"\nversion = \"0.1.0\"\n\n"
                                                      "[features]\nwide = []\nnarrow = []\n\n[targets.answer]\nkind = \"lib\"\n\n"
                                                      "[pack]\nfeatures = [\"wide\"]\nlinkage = \"shared\"\n"},
                                        {"src/answer.c", "#if defined(MCPP_FEATURE_WIDE)\nint answer_wide(void) { return 64; }\n"
                                                         "#elif defined(MCPP_FEATURE_NARROW)\nint answer_narrow(void) { return 8; }\n#endif\n"},
                                        {"include/answer.h", "int answer_wide(void);\nint answer_narrow(void);\n"}}};
        auto pack = [&](std::string_view dir, std::vector<std::string> more) {
            std::vector<std::string> args{"pack", "answer", "--pkg-format", "dir", "-o", (tmp / dir).string()};
            args.insert(args.end(), more.begin(), more.end());
            const auto r = lib.mcpp(args);
            expect(fatal(e2e::succeeded(r))) << "pack failed\n" << s::text(r);
            const auto legs = s::glob(tmp / dir / "lib", "*");
            expect(fatal(legs.size() == 1u)) << s::text(r);
            return legs.front();
        };
        const auto stated = pack("stated", {});
        expect(fatal(fs::is_regular_file(stated / "libanswer.so"))) << stated.string();
        expect(std::ranges::contains(s::elf_symbols(stated / "libanswer.so", ".dynsym", true), std::string("answer_wide")));
        const auto over = pack("over", {"--features", "narrow", "--linkage", "static"});
        expect(fatal(fs::is_regular_file(over / "libanswer.a"))) << over.string();
        const auto names = s::archive_symbols(over / "libanswer.a");
        expect(std::ranges::contains(names, std::string("answer_narrow")) && !std::ranges::contains(names, std::string("answer_wide")));
    };
    "a library used from source and as a package gives its consumer the same headers, macros and libraries"_test[s::gcc] = [] {
        // V28 (SPEC-014 §4.8): two public header directories whose files collide, one searched
        // after the system's, a system library, and interface macros, one of them decided by the
        // workspace. The source consumer is a member of the workspace; the package's consumer is
        // outside it.
        const auto tmp = s::case_dir();
        const std::string header = "#pragma once\n#include \"detail.h\"\n#include \"mathc_extra.h\"\n"
                                   "#ifndef MATHC_STEP\n#define MATHC_STEP 1\n#endif\n"
                                   "#ifndef MATHC_WIDTH\n#define MATHC_WIDTH 4\n#endif\n"
                                   "double mathc_sine(double x);\nint mathc_step(void);\n";
        const std::string main = "#include <stdio.h>\n#include \"mathc.h\"\n#include \"mathc_after.h\"\n"
                                 "int main(void) {\n    volatile double x = 0.5;\n"
                                 "    printf(\"step=%d/%d width=%d detail=%d extra=%d after=%d sine=%.3f\\n\",\n"
                                 "           MATHC_STEP, mathc_step(), MATHC_WIDTH, MATHC_DETAIL, MATHC_EXTRA, MATHC_AFTER,\n"
                                 "           mathc_sine(x));\n    return 0;\n}\n";
        const std::string expected = "step=3/3 width=4 detail=1 extra=7 after=11 sine=0.479";
        const std::string program = "[targets.app]\nkind = \"bin\"\nmain = \"src/main.c\"\n";
        s::project ws{tmp / "ws",
                      {{"mcpp.toml", "[workspace]\nmembers = [\"mathc\", \"app\"]\n\n[workspace.dependencies]\n"
                                     "mathc = { path = \"mathc\", defines = { MATHC_STEP = 3 } }\n"},
                       {"mathc/mcpp.toml", "[package]\nname    = \"mathc\"\nversion = \"0.1.0\"\n\n"
                                           "[targets.mathc]\nkind = \"lib\"\n\n[build]\nsources            = [\"src/*.c\"]\n"
                                           "include_dirs       = [\"include\", \"extra\"]\n"
                                           "include_dirs_after = [\"after\"]\nldflags            = [\"-lm\"]\n\n"
                                           "[defines.MATHC_STEP]\ntype    = \"integer\"\ndefault = 1\n\n"
                                           "[defines.MATHC_WIDTH]\ntype    = \"integer\"\ndefault = 4\n"},
                       {"mathc/include/mathc.h", header},
                       {"mathc/include/detail.h", "#define MATHC_DETAIL 1\n"},
                       {"mathc/extra/detail.h", "#define MATHC_DETAIL 2\n"},
                       {"mathc/extra/mathc_extra.h", "#define MATHC_EXTRA 7\n"},
                       {"mathc/after/mathc_after.h", "#define MATHC_AFTER 11\n"},
                       {"mathc/src/mathc.c", "#include <math.h>\n#include \"mathc.h\"\n"
                                             "double mathc_sine(double x) { return sin(x); }\n"
                                             "int mathc_step(void) { return MATHC_STEP; }\n"},
                       {"app/mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n" + program
                                         + "\n[dependencies]\nmathc.workspace = true\n"},
                       {"app/src/main.c", main}}};
        const auto from_source = ws.mcpp_in("app", {"run"});
        expect(fatal(e2e::succeeded(from_source))) << s::text(from_source);
        expect(e2e::contains(s::text(from_source), expected)) << s::text(from_source);

        const auto packed = ws.mcpp_in("mathc", {"pack", "mathc", "--pkg-format", "dir", "-o", (tmp / "mathc-pkg").string()});
        expect(fatal(e2e::succeeded(packed))) << "pack failed\n" << s::text(packed);
        const auto manifest = s::read_file(tmp / "mathc-pkg/mcpp.toml");
        for (std::string_view line : {"include_dirs = [\"include\", \"include-2\"]", "include_dirs_after = [\"include-after\"]",
                                      "[defines.MATHC_STEP]", "\"-lm\"", "[distribution]",
                                      "source        = \"mathc@0.1.0\""})
            expect(e2e::contains(manifest, std::string(line))) << line << "\n" << manifest;
        expect(e2e::contains(manifest, "requires = [\"glibc >=2.")) << manifest << s::text(packed);
        expect(!e2e::contains(manifest, "\"libstdc++ >=")) << manifest;

        s::project use{tmp / "use", {{"mcpp.toml", "[package]\nname    = \"use\"\nversion = \"0.1.0\"\n\n" + program
                                                   + "\n[dependencies]\nmathc = { path = \"../mathc-pkg\" }\n"},
                                     {"src/main.c", main}}};
        const auto from_package = use.mcpp({"run"});
        expect(fatal(e2e::succeeded(from_package))) << s::text(from_package);
        expect(e2e::contains(s::text(from_package), expected)) << s::text(from_package);
    };
    "the words of a library's link are carried by its package, or named"_test[s::gcc] = [] {
        // SPEC-014 §4.8, design 2026-12-25 M156: a framework stated in the flags, as compat.abseil states one, is
        // carried as `[runtime] frameworks` is, in the manifest and in the descriptions for other build systems; a
        // word with no place in a package is named. An archive is made without a link, so any system packs it.
        s::project p({{"mcpp.toml", "[package]\nname    = \"clock\"\nversion = \"0.1.0\"\n\n[targets.clock]\nkind = \"lib\"\n\n"
                                    "[build]\nsources      = [\"src/*.c\"]\ninclude_dirs = [\"include\"]\n"
                                    "ldflags      = [\"-framework\", \"CoreFoundation\", \"-lm\", \"-Wl,-framework,IOKit\", \"-ObjC\"]\n\n"
                                    "[runtime]\nframeworks = [\"Security\"]\n"},
                      {"include/clock.h", "int clock_now(void);\n"},
                      {"src/clock.c", "#include \"clock.h\"\nint clock_now(void) { return 7; }\n"}});
        const auto r = p.mcpp({"pack", "clock", "--pkg-format", "dir", "-o", p.at("out").string()});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(e2e::contains(s::text(r), "the package does not carry these words of clock's link: -ObjC\n")) << s::text(r);
        const auto manifest = s::read_file(p.at("out/mcpp.toml"));
        expect(e2e::contains(manifest, "frameworks        = [\"CoreFoundation\", \"IOKit\", \"Security\"]\n")) << manifest;
        expect(e2e::contains(manifest, "\"m\"]\n")) << manifest;
        const auto pc = s::find_files(p.at("out/lib"), R"(clock\.pc)"), cps = s::find_files(p.at("out/lib"), R"(clock\.cps)");
        expect(fatal(pc.size() == 1u && cps.size() == 1u));
        expect(e2e::contains(s::read_file(pc.front()),
                             "Libs.private: -lm -framework CoreFoundation -framework IOKit -framework Security\n")) << s::read_file(pc.front());
        expect(e2e::contains(s::read_file(cps.front()), "-Wl,-framework,CoreFoundation")) << s::read_file(cps.front());
    };
    "the c library range of an archive is read whatever its code"_test[s::gcc] = [] {
        // SPEC-014 §4.9: the range is read from a shared link of the archive's objects. Assembly that is not
        // position independent has no such link (FFmpeg's in OpenCV, R_X86_64_PC32 against its own symbol), and the
        // package stated no glibc for it.
#if !defined(__x86_64__)
        skip("the assembly is x86_64's");
#endif
        s::project p({{"mcpp.toml", "[package]\nname    = \"tables\"\nversion = \"0.1.0\"\n\n[targets.tables]\nkind = \"lib\"\n\n"
                                    "[build]\nsources      = [\"src/*.c\", \"src/*.S\"]\ninclude_dirs = [\"include\"]\n"},
                      {"include/tables.h", "int tables_first(void);\nvoid* tables_copy(void* to, const void* from, unsigned long n);\n"},
                      {"src/data.S", ".section .rodata\n.globl tables_row\ntables_row:\n    .long 7\n.section .note.GNU-stack,\"\",@progbits\n"},
                      {"src/first.S", ".text\n.globl tables_first\ntables_first:\n    movl tables_row(%rip), %eax\n    ret\n"
                                      ".section .note.GNU-stack,\"\",@progbits\n"},
                      {"src/copy.c", "#include <string.h>\n#include \"tables.h\"\n"
                                     "void* tables_copy(void* to, const void* from, unsigned long n) { return memcpy(to, from, n); }\n"}});
        const auto r = p.mcpp({"pack", "tables", "--pkg-format", "dir", "-o", p.at("out").string()});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(s::lacks(s::text(r), "no C library range is read")) << s::text(r);
        const auto manifest = s::read_file(p.at("out/mcpp.toml"));
        expect(e2e::contains(manifest, "requires = [\"glibc >=2.")) << manifest;
    };
    "an archive asks for the glibc that has its names and a shared library for the one it was linked with"_test[s::gcc] = [] {
        // SPEC-014 §4.9: a reference in an archive has no version, and the link of its consumer gives it one. glibc
        // defines `pow` as GLIBC_2.29 and as its first version, so the archive's range is that of the first.
        s::project p({{"mcpp.toml", "[package]\nname    = \"power\"\nversion = \"0.1.0\"\n\n[targets.power]\nkind = \"lib\"\n\n"
                                    "[build]\nsources      = [\"src/*.c\"]\ninclude_dirs = [\"include\"]\nldflags      = [\"-lm\"]\n"},
                      {"include/power.h", "double power_of(double x, double y);\n"},
                      {"src/power.c", "#include <math.h>\n#include \"power.h\"\n"
                                      "double power_of(double x, double y) { return pow(x, y); }\n"}});
#if defined(__x86_64__)
        const std::string first = "2.2.5";
#else
        const std::string first = "2.17";
#endif
        // The two forms of a leg have one range, which is the shared library's.
        for (const auto& [forms, glibc] : {std::pair<std::string, std::string>{"static", first}, {"shared", "2.29"}, {"static,shared", "2.29"}}) {
            const auto out = p.at("out-" + forms);
            const auto r = p.mcpp({"pack", "power", "--linkage", forms, "--pkg-format", "dir", "-o", out.string()});
            expect(fatal(e2e::succeeded(r))) << s::text(r);
            const auto manifest = s::read_file(out / "mcpp.toml");
            expect(e2e::contains(manifest, "requires = [\"glibc >=" + glibc + "\"]")) << forms << "\n" << manifest;
        }
    };
    "a library package states no range of the version nodes of a dependency's library"_test[s::gcc] = [] {
        // SPEC-014 §4.9: `requires` speaks of the platform. A dependency's shared library with
        // version nodes of its own is the dependency's, and `dependencies` states its version.
        const auto tmp = s::case_dir();
        const auto map = (tmp / "ws/dz/dz.map").generic_string();
        s::project ws{tmp / "ws",
                      {{"dz/mcpp.toml", "[package]\nname    = \"dz\"\nversion = \"1.4.0\"\n\n[targets.dz]\nkind = \"shared\"\n\n"
                                        "[build]\nsources      = [\"src/*.c\"]\ninclude_dirs = [\"include\"]\n"
                                        "ldflags      = [\"-Wl,--version-script=" + map + "\"]\n"},
                       {"dz/dz.map", "DZ_1.4 { global: dz_value; local: *; };\n"},
                       {"dz/include/dz.h", "int dz_value(void);\n"},
                       {"dz/src/dz.c", "int dz_value(void) { return 4; }\n"},
                       {"uz/mcpp.toml", "[package]\nname    = \"uz\"\nversion = \"0.1.0\"\n\n[targets.uz]\nkind = \"lib\"\n\n"
                                        "[build]\nsources = [\"src/*.c\"]\nldflags = [\"-lm\"]\n\n"
                                        "[dependencies]\ndz = { path = \"../dz\" }\n"},
                       {"uz/src/uz.c", "#include <math.h>\n#include \"dz.h\"\n"
                                       "double uz(double x) { return sin(x) + dz_value(); }\n"}}};
        const auto packed = ws.mcpp_in("uz", {"pack", "uz", "--pkg-format", "dir", "-o", (tmp / "uz-pkg").string()});
        expect(fatal(e2e::succeeded(packed))) << "pack failed\n" << s::text(packed);
        const auto manifest = s::read_file(tmp / "uz-pkg/mcpp.toml");
        expect(e2e::contains(manifest, "requires = [\"glibc >=2.")) << manifest << s::text(packed);
        expect(!e2e::contains(manifest, "\"dz >=")) << manifest << s::text(packed);
    };
    "a library whose interface is headers asks for the C++ library its consumers have to share"_test[s::gcc][s::llvm] = [] {
        // SPEC-014 §4.9: what a leg requires of C++ comes from what it holds and what its headers name.
        const auto tmp = s::case_dir();
        struct Library { std::string_view name, kind, header, source; bool library, level; };
        const Library libraries[] = {
            // Its headers pass the library's types: both.
            {"text", "lib", "#pragma once\n#include <string>\nstd::string text_of(int n);\n",
             "#include \"text.h\"\nstd::string text_of(int n) { return std::to_string(n); }\n", true, true},
            {"said", "shared", "#pragma once\n#include <string>\nstd::string said_of(int n);\n",
             "#include \"said.h\"\nstd::string said_of(int n) { return std::to_string(n); }\n", true, true},
            // The program's link supplies what its objects use, whatever the headers say.
            {"plain", "lib", "#pragma once\nint plain_of(int n);\n",
             "#include \"plain.h\"\n#include <string>\nint plain_of(int n) { return std::stoi(std::to_string(n)); }\n", true, false},
            // It brings what it uses, and nothing of the library crosses its interface.
            {"door", "shared", "#pragma once\n#ifdef __cplusplus\nextern \"C\"\n#endif\nint door_of(int n);\n",
             "#include \"door.h\"\n#include <string>\nint door_of(int n) { return std::stoi(std::to_string(n)); }\n", false, false},
        };
        for (auto const& l : libraries) {
            const auto name = std::string(l.name);
            s::project one{tmp / name, {{"mcpp.toml", std::format("[package]\nname    = \"{0}\"\nversion = \"0.1.0\"\n\n[targets.{0}]\nkind = \"{1}\"\n\n"
                                                                  "[build]\nsources      = [\"src/*.cpp\"]\ninclude_dirs = [\"include\"]\n", name, l.kind)},
                                        {"include/" + name + ".h", std::string(l.header)},
                                        {"src/" + name + ".cpp", std::string(l.source)}}};
            const auto packed = one.mcpp({"pack", name, "--pkg-format", "dir", "-o", (tmp / (name + "-pkg")).string()});
            expect(fatal(e2e::succeeded(packed))) << name << " was not packed\n" << s::text(packed);
            const auto manifest = s::read_file(tmp / (name + "-pkg/mcpp.toml"));
            expect(eq(manifest.contains("\"libstdc++ >="), l.library)) << name << "\n" << manifest;
            expect(eq(manifest.contains("\"c++ >="), l.level)) << name << "\n" << manifest;
        }
        // A build with the other library links the one that asks for none, and is told of the others.
        const auto user = [&](const std::string& name) {
            s::project use{tmp / ("use-" + name), {{"mcpp.toml", std::format("[package]\nname    = \"use\"\nversion = \"0.1.0\"\n\n[toolchain]\ndefault = \"llvm@{}\"\n\n"
                                                                              "[dependencies]\n{} = {{ path = \"../{}-pkg\" }}\n", s::llvm_version(), name, name)},
                                                    {"src/main.cpp", std::format("#include <{0}.h>\nint main() {{ (void){0}_of(3); }}\n", name)}}};
            return use.mcpp({"run"});
        };
        const auto door = user("door");
        expect(e2e::succeeded(door)) << s::text(door);
        e2e::expect_diagnostic("no prebuilt artifact matches this toolchain");
        for (const auto* name : {"text", "said", "plain"}) {
            const auto r = user(name);
            expect(!e2e::succeeded(r)) << name << "\n" << s::text(r);
            expect(e2e::contains(s::text(r), "no libstdc++")) << name << "\n" << s::text(r);
        }
    };
    "a published dependency of a library gives its headers itself, and its prebuilt package to the entry"_test[s::gcc][s::fresh_sandbox] = [] {
        // V28: a library package names a version dependency in `[dependencies]`, which gives the
        // consumer its headers; the package carries the library's own headers only. The index
        // entry names each dependency's prebuilt package (`mcpp_prebuilt`, SPEC-014 §8.1): at its
        // version where the dependency compiles C++, at that version or later where it compiles C.
        const auto tmp = s::case_dir();
        const s::options inherited{.where = s::home::inherited};
        const auto descriptor = [](std::string_view name, std::string_view version, std::string_view prebuilt,
                                   std::string_view sources) {
            return std::format(R"(package = {{
    spec = "1",
    namespace = "compat",
    name = "compat.{0}",
    description = "a package of the local index",
    licenses = {{"MIT"}},
    type = "package",
    xpm = {{ linux = {{ ["{1}"] = {{ url = "https://example.invalid/{0}.tar.gz", {2}
        sha256 = "0000000000000000000000000000000000000000000000000000000000000000" }} }} }},
    mcpp = {{ import_std = false, sources = {{ "src/*.{3}" }}, include_dirs = {{ "include" }},
             targets = {{ ["{0}"] = {{ kind = "lib" }} }}, deps = {{}} }},
}}
)", name, version, prebuilt, sources);
        };
        s::project index(tmp / "index",
                         {{"pkgs/c/compat.cfg.lua", descriptor("cfg", "1.0.0", R"(mcpp_prebuilt = "xim:cfg@1.0.0",)", "c")},
                          {"pkgs/c/compat.cxx.lua", descriptor("cxx", "2.0.0", R"(mcpp_prebuilt = "xim:cxx-dep@2.0.0",)", "cpp")},
                          {"pkgs/c/compat.bare.lua", descriptor("bare", "3.0.0", "", "c")}});
        const auto uses_cfg = std::format("[indices]\ncompat = {{ path = \"{}\" }}\n\n[dependencies.compat]\ncfg = \"1.0.0\"\n"
                                          "cxx = \"2.0.0\"\nbare = \"3.0.0\"\n",
                                          index.dir().generic_string());
        const std::map<std::string, std::string> payload{
            {".mcpp/.xlings/data/xpkgs/compat.cfg/1.0.0/include/cfg.h", "int cfg_value(void);\n"},
            {".mcpp/.xlings/data/xpkgs/compat.cfg/1.0.0/src/cfg.c", "int cfg_value(void) { return 42; }\n"},
            {".mcpp/.xlings/data/xpkgs/compat.cxx/2.0.0/include/cxx.h", "int cxx_value(void);\n"},
            {".mcpp/.xlings/data/xpkgs/compat.cxx/2.0.0/src/cxx.cpp", "extern \"C\" int cxx_value() { return 2; }\n"},
            {".mcpp/.xlings/data/xpkgs/compat.bare/3.0.0/include/bare.h", "int bare_value(void);\n"},
            {".mcpp/.xlings/data/xpkgs/compat.bare/3.0.0/src/bare.c", "int bare_value(void) { return 3; }\n"}};
        s::project lib{tmp / "outer", {{"mcpp.toml", "[package]\nname    = \"outer\"\nversion = \"0.1.0\"\n\n" + uses_cfg
                                                      + "\n[targets.outer]\nkind = \"lib\"\n"},
                                       {"src/outer.c", "#include \"outer.h\"\nint outer_value(void) { return cfg_value() + 1; }\n"},
                                       {"include/outer.h", "#include \"cfg.h\"\nint outer_value(void);\n"}}};
        for (auto const& [path, text] : payload) lib.write(path, text);
        const auto packed = lib.mcpp({"pack", "outer", "--pkg-format", "dir", "-o", (tmp / "outer-pkg").string()}, inherited);
        expect(fatal(e2e::succeeded(packed))) << "pack failed\n" << s::text(packed);
        const auto manifest = s::read_file(tmp / "outer-pkg/mcpp.toml");
        expect(e2e::contains(manifest, "include_dirs = [\"include\"]")) << manifest;
        expect(e2e::contains(manifest, "\ncompat.cfg = \"1.0.0\"")) << manifest;
        expect(fs::is_regular_file(tmp / "outer-pkg/include/outer.h")) << manifest;
        expect(!s::find_file(tmp / "outer-pkg", "cfg.h")) << manifest;

        const auto tar = lib.mcpp({"pack", "outer", "--pkg-format", "tar"}, inherited);
        expect(fatal(e2e::succeeded(tar))) << "pack failed\n" << s::text(tar);
        const auto archives = s::find_files(lib.at("target/dist"), R"(outer-0\.1\.0.*\.tar\.gz)");
        expect(fatal(archives.size() == 1u)) << s::text(tar);
        const auto emitted = lib.mcpp({"emit", "xpkg", "--package", archives.front().string(),
                                       "--url", "https://example.org/v0.1.0"}, inherited);
        expect(fatal(e2e::succeeded(emitted))) << s::text(emitted);
        for (std::string_view word : {"\"xim:cfg@>=1.0.0\"", "\"xim:cxx-dep@2.0.0\"", "\"xim:glibc@>=2."})
            expect(e2e::contains(emitted.out, word)) << "the entry's deps lack " << word << "\n" << s::text(emitted);
        expect(e2e::contains(s::text(emitted), "whose index entry names no prebuilt package")
               && e2e::contains(s::text(emitted), "compat.bare@3.0.0")) << s::text(emitted);

        // A shared library holds the code of its dependencies. The entry of one without an interface names none of
        // them; of one whose headers show them, all.
        s::project door{tmp / "door", {{"mcpp.toml", "[package]\nname    = \"door\"\nversion = \"0.1.0\"\n\n" + uses_cfg
                                                      + "\n[targets.door]\nkind = \"shared\"\n"},
                                       {"src/door.c", "#include <cfg.h>\n#include <bare.h>\nint door_value(void) { return cfg_value() + bare_value(); }\n"}}};
        for (auto const& [path, text] : payload) door.write(path, text);
        const auto entry_of = [&](std::string& said) {
            const auto packed_door = door.mcpp({"pack", "door", "--pkg-format", "tar"}, inherited);
            expect(fatal(e2e::succeeded(packed_door))) << "pack failed\n" << s::text(packed_door);
            const auto file = s::find_files(door.at("target/dist"), R"(door-0\.1\.0.*\.tar\.gz)");
            expect(fatal(file.size() == 1u)) << s::text(packed_door);
            const auto entry = door.mcpp({"emit", "xpkg", "--package", file.front().string(), "--url", "https://example.org/v0.1.0"}, inherited);
            expect(fatal(e2e::succeeded(entry))) << s::text(entry);
            said = s::text(packed_door) + s::text(entry);
            return entry.out;
        };
        std::string said;
        const auto closed = entry_of(said);
        expect(!e2e::contains(closed, "xim:cfg") && e2e::contains(closed, "\"xim:glibc@>=2.")) << closed;
        expect(!e2e::contains(said, "names no prebuilt package")) << said;
        expect(e2e::contains(said, "door publishes neither headers nor a module") && s::has_line(said, R"(Interface \(none\))")) << said;
        door.write("include/door.h", "#include <cfg.h>\nint door_value(void);\n");
        const auto shown = entry_of(said);
        expect(e2e::contains(shown, "\"xim:cfg@>=1.0.0\"")) << shown;
        expect(e2e::contains(said, "compat.bare@3.0.0") && !e2e::contains(said, "neither headers nor a module")) << said;

        s::project use{tmp / "use", {{"mcpp.toml", "[package]\nname    = \"use\"\nversion = \"0.1.0\"\n\n"
                                                   "[indices]\ncompat = { path = \"../index\" }\n\n"
                                                   "[targets.app]\nkind = \"bin\"\nmain = \"src/main.c\"\n\n"
                                                   "[dependencies]\nouter = { path = \"../outer-pkg\" }\n"},
                                     {"src/main.c", "#include \"outer.h\"\nint main(void) { return outer_value() == 43 ? 0 : 1; }\n"}}};
        for (auto const& [path, text] : payload) use.write(path, text);
        const auto ran = use.mcpp({"run"}, inherited);
        expect(e2e::succeeded(ran)) << s::text(ran);
    };
    "--from packs a package of an index, from its descriptor or its own manifest"_test[s::gcc][s::fresh_sandbox] = [] {
        // SPEC-014 §4.9: the package is resolved in a project of its own, its features are the
        // ones `--features` names, and `[distribution]` states where it came from. `form-b` has no
        // manifest of its own (the descriptor states the build); `form-a` carries one.
        const auto tmp = s::case_dir();
        const s::options inherited{.where = s::home::inherited};
        const std::string digest(64, 'a');
        const auto descriptor = [&](std::string_view name, std::string_view mcpp_segment) {
            return std::format(R"(package = {{
    spec = "1",
    namespace = "compat",
    name = "compat.{0}",
    description = "a package of the local index",
    licenses = {{"MIT"}},
    type = "package",
    xpm = {{ linux = {{ ["1.0.0"] = {{ url = "https://example.invalid/{0}.tar.gz",
        sha256 = "{1}" }} }} }},{2}
}}
)", name, digest, mcpp_segment);
        };
        const auto form_b = descriptor("formb", R"(
    mcpp = { import_std = false, sources = { "src/*.c" }, include_dirs = { "include" },
             features = { wide = { sources = { "wide/*.c" } } },
             targets = { ["formb"] = { kind = "lib" } }, deps = {} },)");
        const auto form_a = descriptor("forma", "");
        s::project index(tmp / "index", {{"pkgs/c/compat.formb.lua", form_b}, {"pkgs/c/compat.forma.lua", form_a}});
        s::project here{tmp / "here", {{"mcpp.toml", "[package]\nname    = \"here\"\nversion = \"0.1.0\"\n\n"
                                                     "[indices]\ncompat = { path = \"../index\" }\n"}}};
        const std::string store = ".mcpp/.xlings/data/xpkgs/";
        here.write(store + "compat.formb/1.0.0/include/formb.h", "int formb(void);\nint formb_wide(void);\n");
        here.write(store + "compat.formb/1.0.0/src/formb.c", "int formb(void) { return 1; }\n");
        here.write(store + "compat.formb/1.0.0/wide/wide.c", "int formb_wide(void) { return 64; }\n");
        here.write(store + "compat.forma/1.0.0/mcpp.toml",
                   "[package]\nnamespace = \"compat\"\nname    = \"forma\"\nversion = \"1.0.0\"\n\n"
                   "[targets.forma]\nkind = \"lib\"\n\n[features]\nwide = []\n");
        here.write(store + "compat.forma/1.0.0/include/forma.h", "int forma(void);\n");
        here.write(store + "compat.forma/1.0.0/src/forma.c",
                   "#if defined(MCPP_FEATURE_WIDE)\nint forma(void) { return 64; }\n#else\nint forma(void) { return 1; }\n#endif\n");
        for (std::string_view form : {"formb", "forma"}) {
            const auto out = tmp / (std::string(form) + "-pkg");
            const auto before = s::listing(here.at(store + "compat." + std::string(form)));
            const auto packed = here.mcpp({"pack", "--from", std::format("compat.{}@1.0.0", form), "--features", "wide",
                                           "--pkg-format", "dir", "-o", out.string()}, inherited);
            expect(fatal(e2e::succeeded(packed))) << "pack failed\n" << s::text(packed);
            expect(s::listing(here.at(store + "compat." + std::string(form))) == before)
                << "the pack wrote into the package's own directory\n" << s::text(packed);
            const auto manifest = s::read_file(out / "mcpp.toml");
            for (auto const& line : {std::format("source        = \"compat.{}@1.0.0\"", form),
                                     std::format("source_sha256 = \"{}\"", digest), std::string("\"wide\"")})
                expect(e2e::contains(manifest, line)) << line << "\n" << manifest;
            s::project use{tmp / ("use-" + std::string(form)),
                           {{"mcpp.toml", std::format("[package]\nname    = \"use\"\nversion = \"0.1.0\"\n\n"
                                                      "[targets.app]\nkind = \"bin\"\nmain = \"src/main.c\"\n\n"
                                                      "[dependencies]\ncompat.{} = {{ path = \"{}\" }}\n", form, out.generic_string())},
                            {"src/main.c", std::format("#include \"{0}.h\"\nint main(void) {{ return {1}() == 64 ? 0 : 1; }}\n",
                                                       form, form == "formb" ? "formb_wide" : "forma")}}};
            const auto ran = use.mcpp({"run"}, inherited);
            expect(e2e::succeeded(ran)) << s::text(ran);
        }
        // The first command of a home that nothing has set up: the pack does, as a build does.
        const auto anew = tmp / "home";
        fs::create_directories(anew);
        std::ofstream(anew / "config.toml") << std::format("[xlings]\nprovider = \"builtin\"\nupstream = [\"{}\"]\n",
                                                           s::shared_home().generic_string());
        const s::options first{.env = {{"MCPP_HOME", anew.string()}}};
        const auto asked = here.mcpp({"emit", "build-database", "--format", "json"}, first);
        expect(failed(asked) && e2e::contains(s::text(asked), "is not set up yet") && e2e::contains(s::text(asked), "mcpp self init"))
            << s::text(asked);
        const auto packed = here.mcpp({"pack", "--from", "compat.formb@1.0.0", "--pkg-format", "dir",
                                       "-o", (tmp / "formb-first").string()}, first);
        expect(e2e::succeeded(packed)) << s::text(packed);
        const auto unversioned = here.mcpp({"pack", "--from", "compat.formb"}, inherited);
        expect(failed(unversioned) && e2e::contains(s::text(unversioned), "@")) << s::text(unversioned);
    };
    "an interface that a build program wrote is packed, and names what a consumer needs beside it"_test[s::gcc] = [] {
        // SPEC-008: a library whose interface root a build program writes, under the file name the
        // convention gives it, is packed with it. Its module imports one of a package reached by a
        // path: the package cannot name that one, and says what a consumer lacks, until a version
        // is stated beside the path; then the package names it by that version.
        const auto tmp = s::case_dir();
        s::project words{tmp / "words", {{"mcpp.toml", "[package]\nnamespace = \"acme\"\nname      = \"words\"\nversion   = \"0.3.0\"\n\n"
                                                       "[targets.words]\nkind = \"lib\"\n"},
                                         {"src/words.cppm", "export module acme.words;\nexport inline const char* word() { return \"hello\"; }\n"}}};
        const auto greet = [](std::string_view dependency) {
            return std::format("[package]\nnamespace = \"acme\"\nname      = \"greet\"\nversion   = \"0.1.0\"\n\n"
                               "[build]\nsources = []\n\n[targets.greet]\nkind = \"lib\"\n\n[dependencies]\nacme.words = {}\n", dependency);
        };
        s::project library{tmp / "greet", {{"mcpp.toml", greet("{ path = \"../words\" }")}, {"build.mcpp", R"cpp(import std;
import mcpp;

int main() {
    const auto file = std::filesystem::path(mcpp::out_dir()) / "greet.cppm";
    std::ofstream(file) << "export module acme.greet;\nimport acme.words;\nexport inline const char* greeting() { return word(); }\n";
    mcpp::generated(file.string().c_str());
}
)cpp"}}};
        const auto pack = [&](std::string_view into) {
            const auto r = library.mcpp({"pack", "greet", "--pkg-format", "dir", "-o", (tmp / into).string()});
            expect(fatal(e2e::succeeded(r))) << s::text(r);
            expect(fs::is_regular_file(tmp / into / "interface/greet.cppm")) << s::text(r);
            expect(!e2e::contains(s::text(r), "without conventional lib root")) << s::text(r);
            return s::text(r);
        };
        const auto unnamed = pack("unnamed");
        expect(e2e::contains(unnamed, "the package does not name acme.words")) << unnamed;
        expect(e2e::contains(unnamed, "lacks its modules and its code")) << unnamed;
        library.write("mcpp.toml", greet("{ path = \"../words\", version = \"0.3.0\" }"));
        const auto named = pack("named");
        expect(!e2e::contains(named, "does not name")) << named;
        const auto manifest = s::read_file(tmp / "named/mcpp.toml");
        expect(std::regex_search(manifest, std::regex(R"("?acme\.words"? *= *"0\.3\.0")"))) << manifest;

        // Where the consumer states the other package itself, the first of the two serves as well.
        s::project app{tmp / "app", {{"mcpp.toml", "[package]\nname    = \"use\"\nversion = \"0.1.0\"\n\n"
                                                   "[targets.use]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n\n[dependencies]\n"
                                                   "acme.words = { path = \"../words\" }\nacme.greet = { path = \"../unnamed\" }\n"},
                                     {"src/main.cpp", "import std;\nimport acme.greet;\nint main() { std::println(\"{}\", greeting()); }\n"}}};
        const auto ran = app.mcpp({"run"});
        expect(fatal(e2e::succeeded(ran))) << s::text(ran);
        expect(e2e::contains(s::text(ran), "hello")) << s::text(ran);
    };
    "a header directory that is the source root gives its headers and no translation unit"_test[s::gcc] = [] {
        const auto tmp = s::case_dir();
        s::project lib{tmp / "flat", {{"mcpp.toml", "[package]\nname    = \"flat\"\nversion = \"0.1.0\"\n\n"
                                                    "[targets.flat]\nkind = \"lib\"\n\n[build]\nsources      = [\"flat.c\"]\n"
                                                    "include_dirs = [\".\"]\n"},
                                      {"flat.h", "#pragma once\n#include \"table.c\"\nint flat(void);\n"},
                                      {"table.c", "static const int flat_table[] = {1, 2};\n"},
                                      {"flat.c", "#include \"flat.h\"\nint flat(void) { return flat_table[1]; }\n"}}};
        const auto packed = lib.mcpp({"pack", "flat", "--pkg-format", "dir", "-o", (tmp / "flat-pkg").string()});
        expect(fatal(e2e::succeeded(packed))) << "pack failed\n" << s::text(packed);
        expect(fs::is_regular_file(tmp / "flat-pkg/include/flat.h")) << s::text(packed);
        expect(fs::is_regular_file(tmp / "flat-pkg/include/table.c")) << s::text(packed);
        expect(!fs::exists(tmp / "flat-pkg/include/flat.c")) << s::text(packed);
        expect(!fs::exists(tmp / "flat-pkg/include/mcpp.toml")) << s::text(packed);
    };
}};

}  // namespace
