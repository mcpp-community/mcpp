import std;
import mcpplibs.mtest;
import mcpp.build.linked_files;
import mcpp.build.plan;
import mcpp.manifest;

using namespace mcpplibs::mtest;
namespace fs = std::filesystem;

// A shared library is named by its package wherever another package links it
// (mcpp#975, SPEC-004 §14 item 8), and a library package keeps that name
// (SPEC-014 §4.8); what links it is found from the file.

namespace {

std::string word(std::string_view ns, std::string_view package, std::string_view target) {
    mcpp::manifest::Manifest m;
    m.package.namespace_ = ns;
    m.package.name = package;
    mcpp::manifest::Target t{};
    t.name = target;
    t.kind = mcpp::manifest::Target::SharedLibrary;
    return mcpp::build::library_word(m, t);
}

UTest a_package_names_its_library{"LibraryNames/APackageNamesItsLibrary", [] {
    expect(eq(word("compat", "sdl3", "sdl3"), "compat_sdl3"));
    expect(eq(word("compat", "compat.sdl3", "compat.sdl3"), "compat_sdl3"));
    expect(eq(word("mcpplibs.mwrap", "sdl3", "sdl3"), "mcpplibs_mwrap_sdl3"));
    expect(eq(word("compat", "sdl3", "extra"), "compat_sdl3_extra"));
    expect(eq(word("mcpplibs", "depShared", "depShared"), "depShared"));
    expect(eq(word("", "dep", "depshared"), "dep_depshared"));
}};

UTest a_file_is_linked_by_what_finds_it{"LibraryNames/AFileIsLinkedByWhatFindsIt", [] {
    const auto dir = fs::temp_directory_path() / std::format("mcpp-library-names-{}", std::random_device{}());
    fs::create_directories(dir);
    const auto file = [&](const char* name) { std::ofstream(dir / name) << 'x'; return dir / name; };
    expect(eq(mcpp::build::link_word(file("libx.so")), "x"));
    expect(eq(mcpp::build::link_word(file("libx.dylib")), "x"));
    expect(eq(mcpp::build::link_word(file("libx.okso")), ":libx.okso"));
    expect(eq(mcpp::build::link_word(file("libx.dll")), ":libx.dll"));
    file("curl.lib"), file("libcurl.lib");
    expect(eq(mcpp::build::link_word(file("curl.dll")), "curl"));
    expect(eq(mcpp::build::link_word(file("libcurl.dll")), "libcurl"));
    std::error_code ec;
    fs::remove_all(dir, ec);
}};

} // namespace
