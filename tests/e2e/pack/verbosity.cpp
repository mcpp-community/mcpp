// mcpp#1052: a cold pack exposes the actual compile command only under --verbose,
// for both the program and library pipelines. A fresh project prevents a no-op
// build, and the source plus compile switch distinguishes a command from a path
// mentioned in planning diagnostics.
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;

namespace {

bool shows_compile(std::string_view text, std::string_view source) {
    std::istringstream lines{std::string(text)};
    for (std::string line; std::getline(lines, line);) {
        if (line.find(source) != std::string::npos
            && (line.find(" -c ") != std::string::npos || line.find(" /c ") != std::string::npos))
            return true;
    }
    return false;
}

void cold_pack(bool library, bool verbose) {
    s::own_home();
    const std::string source = library ? "pack_verbose_interface.cppm" : "pack_verbose_translation.cpp";
    s::project p{s::files{
        {"mcpp.toml", std::string("[package]\nname = \"packverbosity\"\nversion = \"0.1.0\"\n")
            + (library ? "[lib]\npath = \"src/pack_verbose_interface.cppm\"\n[targets.packverbosity]\nkind = \"lib\"\n"
                       : "[targets.packverbosity]\nkind = \"bin\"\nmain = \"src/pack_verbose_translation.cpp\"\n")},
        {"src/" + source, library ? "export module packverbosity;\nexport int value() { return 42; }\n"
                                  : "int main() { return 0; }\n"}}};
    std::vector<std::string> args{"pack"};
    if (!library) args.insert(args.end(), {"--mode", "system"});
    if (verbose) args.emplace_back("--verbose");
    const auto r = p.mcpp(std::move(args));
    expect(fatal(e2e::succeeded(r))) << s::text(r);
    expect(fatal(e2e::contains(s::text(r), "Packed"))) << s::text(r);
    expect(eq(shows_compile(s::text(r), source), verbose)) << s::text(r);
}

E2E verbosity{"verbosity", s::home_fixture, [] {
    "program verbose"_test = [] { cold_pack(false, true); };
    "program default"_test = [] { cold_pack(false, false); };
    "library verbose"_test = [] { cold_pack(true, true); };
    "library default"_test = [] { cold_pack(true, false); };
}};

} // namespace
