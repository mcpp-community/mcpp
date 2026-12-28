import std;
import mcpplibs.mtest;
import mcpplibs.os;
import mcpp.build.build_program;
import mcpp.manifest;
import mcpp.toolchain.dialect;
import mcpp.toolchain.model;

using namespace mcpplibs::mtest;
namespace fs = std::filesystem;

// `define`, `link_lib` and `link_search` of a build program are spelled for the toolchain that compiles and links what
// they are for, whichever compiler the program itself was compiled with. The two differ where the build machine's
// default is cl.exe and the target's is not, and the other way round. The program is a script, so no compiler is needed.

namespace {

struct Stated {
    std::vector<std::string> cxxflags;
    std::vector<std::string> ldflags;
};

Stated stated(std::string_view name, mcpp::toolchain::CompilerId programs, const mcpp::toolchain::CommandDialect* dialect) {
    const auto root = fs::temp_directory_path() / std::format("mcpp-directive-dialect-{}", name);
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root);
    std::ofstream(root / "build.mcpp") << "int main() {}\n";
    const auto program = root / "program.sh";
    std::ofstream(program) << "#!/bin/sh\necho mcpp:cfg=A=1\necho mcpp:link-lib=z\necho mcpp:link-search=/opt/lib\n";
    fs::permissions(program, fs::perms::owner_all);

    mcpp::manifest::Manifest manifest;
    manifest.package.name = "directives";
    mcpp::toolchain::Toolchain host;
    host.compiler = programs;
    mcpp::build::BuildProgramEnv env;
    env.programBinary = program;
    env.programIdentity = "directives";
    env.dialect = dialect;
    auto ran = mcpp::build::run_build_program(manifest, root, {}, host, manifest.cppStandard, env);
    expect(fatal(ran.has_value())) << (ran ? std::string{} : ran.error());
    fs::remove_all(root, ec);
    return {manifest.buildConfig.cxxflags, manifest.buildConfig.ldflags};
}

bool holds(const std::vector<std::string>& words, std::string_view word) {
    return std::ranges::find(words, word) != words.end();
}

} // namespace

UTest the_target_s_toolchain_spells_the_directives{"DirectiveDialect/TheTargetsToolchainSpellsTheDirectives", [] {
    if constexpr (mcpplibs::os::is_windows) skip("the program is a shell script");
    using mcpp::toolchain::CompilerId;
    const auto beside_cl = stated("gnu", CompilerId::MSVC, &mcpp::toolchain::gnu_dialect());
    expect(holds(beside_cl.cxxflags, "-DA=1")) << beside_cl.cxxflags;
    expect(holds(beside_cl.ldflags, "-lz") && holds(beside_cl.ldflags, "-L/opt/lib")) << beside_cl.ldflags;
    const auto for_cl = stated("msvc", CompilerId::Clang, &mcpp::toolchain::msvc_dialect());
    expect(holds(for_cl.cxxflags, "/DA=1")) << for_cl.cxxflags;
    expect(holds(for_cl.ldflags, "z.lib") && !holds(for_cl.ldflags, "-lz")) << for_cl.ldflags;
}};

UTest without_a_target_toolchain_the_program_s_own_does{"DirectiveDialect/WithoutATargetToolchainTheProgramsOwnDoes", [] {
    if constexpr (mcpplibs::os::is_windows) skip("the program is a shell script");
    const auto own = stated("own", mcpp::toolchain::CompilerId::MSVC, nullptr);
    expect(holds(own.cxxflags, "/DA=1")) << own.cxxflags;
}};
