import std;
import mcpplibs.mtest;
import mcpplibs.os.platform;
import mcpp.build.flags;
import mcpp.build.plan;
import mcpp.toolchain.hostflags;
import mcpp.toolchain.linkmodel;
import mcpp.toolchain.model;

using namespace mcpplibs::mtest;
namespace fs = std::filesystem;
namespace tc = mcpp::toolchain;

namespace {
struct Tree {
    fs::path root = fs::temp_directory_path() / std::format("mcpp clang search flags-{}", std::random_device{}());
    Tree() {
        fs::create_directories(root / "bin");
        std::ofstream(root / "bin" / ("lld-link" + std::string(mcpplibs::os::exe_suffix))) << "fixture";
    }
    ~Tree() { std::error_code ec; fs::remove_all(root, ec); }
    tc::Toolchain value() const {
        tc::Toolchain t;
        t.compiler = tc::CompilerId::Clang;
        t.targetTriple = "x86_64-pc-windows-msvc";
        t.localRoot = root;
        t.binaryPath = root / "bin" / "clang++";
        return t;
    }
};
}

UTest project_c_and_cxx_links_carry_the_local_search_prefix{"ClangProgramSearchFlags/ProjectCAndCxxCarryPrefix", [] {
    Tree tree;
    mcpp::build::BuildPlan plan;
    plan.toolchain = tree.value();
    const auto flags = mcpp::build::compute_flags(plan);
    expect(ne(flags.ld.find(" -B"), std::string::npos));
    expect(ne(flags.ldC.find(" -B"), std::string::npos));
    expect(eq(flags.cxx.find(" -B"), std::string::npos));
    expect(eq(flags.cc.find(" -B"), std::string::npos));
}};

UTest build_program_links_use_the_same_given_prefix{"ClangProgramSearchFlags/BuildProgramUsesSamePrefix", [] {
    Tree tree;
    const auto words = tc::host_link_tokens(tree.value(), tc::HostFlagOptions{}, tc::no_escape);
    expect(std::ranges::contains(words, "-B" + (tree.root / "bin").string()));
}};

UTest explicit_linkers_do_not_get_automatic_prefixes{"ClangProgramSearchFlags/ExplicitLinkerKeepsPrecedence", [] {
    Tree tree; auto t = tree.value();
    t.toolOverrides.push_back({"ld", tree.root / "chosen linker"});
    mcpp::build::BuildPlan plan; plan.toolchain = t;
    const auto flags = mcpp::build::compute_flags(plan);
    const auto automaticPrefix = "-B" + (tree.root / "bin").string();
    expect(!std::ranges::contains(mcpp::build::rendered_words(flags.ld), automaticPrefix));
    expect(!std::ranges::contains(mcpp::build::rendered_words(flags.ldC), automaticPrefix));
    const auto words = tc::host_link_tokens(t, tc::HostFlagOptions{}, tc::no_escape);
    expect(!std::ranges::contains(words, automaticPrefix));
}};
