import std;
import mcpplibs.mtest;
import mcpp.build.flags;
import mcpp.build.plan;
import mcpp.toolchain.hostflags;
import mcpp.toolchain.linkmodel;
import mcpp.toolchain.model;

using namespace mcpplibs::mtest;
namespace tc = mcpp::toolchain;

namespace {
tc::Toolchain stated() {
    tc::Toolchain t; t.compiler = tc::CompilerId::Clang;
    t.targetTriple = "x86_64-pc-windows-msvc";
    t.toolOverrides.push_back({"ld", std::filesystem::absolute("chosen tree/custom linker.exe")});
    return t;
}
void exact_selector(const std::vector<std::string>& words, const tc::Toolchain& t) {
    const auto at = std::ranges::find(words, "-B");
    expect(fatal(at != words.end() && words.end() - at >= 3));
    expect((at + 1)->empty());
    expect(eq(*(at + 2), "-fuse-ld=" + t.tool_override("ld")->string()));
}
}

UTest project_c_and_cxx_render_the_exact_selector{"ClangLinkerOverrideFlags/ProjectCAndCxxKeepEmptyArgument", [] {
    mcpp::build::BuildPlan plan; plan.toolchain = stated();
    const auto flags = mcpp::build::compute_flags(plan);
    exact_selector(mcpp::build::rendered_words(flags.ld), plan.toolchain);
    exact_selector(mcpp::build::rendered_words(flags.ldC), plan.toolchain);
    expect(eq(flags.cc.find("-fuse-ld="), std::string::npos));
    expect(eq(flags.cxx.find("-fuse-ld="), std::string::npos));
}};

UTest build_program_argv_keeps_the_same_empty_argument{"ClangLinkerOverrideFlags/BuildProgramArgvKeepsEmptyArgument", [] {
    const auto t = stated();
    exact_selector(tc::host_link_tokens(t, tc::HostFlagOptions{}, tc::no_escape), t);
}};

UTest build_contract_links_keep_the_exact_selector{"ClangLinkerOverrideFlags/BuildContractKeepsExactSelector", [] {
    mcpp::build::BuildPlan plan; plan.toolchain = stated();
    const auto flags = mcpp::build::compute_build_contract_flags(plan);
    exact_selector(mcpp::build::rendered_words(flags.ld), plan.toolchain);
    exact_selector(mcpp::build::rendered_words(flags.ldC), plan.toolchain);
}};
