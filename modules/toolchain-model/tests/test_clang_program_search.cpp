import std;
import mcpplibs.mtest;
import mcpplibs.os.platform;
import mcpp.toolchain.model;
import mcpp.toolchain.clang_program_search;

using namespace mcpplibs::mtest;
namespace fs = std::filesystem;
namespace tc = mcpp::toolchain;

namespace {
struct Tree {
    fs::path root = fs::temp_directory_path() / std::format("mcpp clang search-{}", std::random_device{}());
    Tree() { fs::create_directories(root / "bin"); }
    ~Tree() { std::error_code ec; fs::remove_all(root, ec); }
    void linker() { std::ofstream(root / "bin" / ("lld-link" + std::string(mcpplibs::os::exe_suffix))) << "fixture"; }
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

UTest clang_local_msvc_tree_keeps_its_given_program_prefix{"ClangProgramSearch/LocalMsvcTreeKeepsGivenPrefix", [] {
    Tree tree; tree.linker();
    expect(tc::clang_link_program_prefix(tree.value()) == tree.root / "bin");
}};

UTest absent_lld_does_not_change_program_search{"ClangProgramSearch/NoLldLeavesSearchUnchanged", [] {
    Tree tree;
    expect(tc::clang_link_program_prefix(tree.value()).empty());
}};

UTest explicit_linker_is_not_replaced_by_local_search{"ClangProgramSearch/ExplicitLinkerIsNotReplaced", [] {
    Tree tree; tree.linker(); auto t = tree.value();
    t.toolOverrides.push_back({"ld", tree.root / "custom-linker"});
    expect(tc::clang_link_program_prefix(t).empty());
}};

UTest managed_compilers_and_other_target_abis_are_unchanged{"ClangProgramSearch/UnrelatedToolchainsAreUnchanged", [] {
    Tree tree; tree.linker(); auto t = tree.value();
    t.localRoot.clear(); expect(tc::clang_link_program_prefix(t).empty());
    t = tree.value(); t.compiler = tc::CompilerId::GCC;
    expect(tc::clang_link_program_prefix(t).empty());
    t = tree.value(); t.targetTriple = "x86_64-linux-gnu";
    expect(tc::clang_link_program_prefix(t).empty());
}};

UTest supplied_driver_siblings_are_the_second_local_location{"ClangProgramSearch/DriverSiblingsAreSecondLocation", [] {
    Tree tree; tree.linker(); auto t = tree.value();
    t.localRoot = tree.root / "other-layout";
    expect(tc::clang_link_program_prefix(t) == tree.root / "bin");
}};

UTest supplied_layout_wins_over_driver_siblings{"ClangProgramSearch/SuppliedLayoutWinsOverDriverSibling", [] {
    Tree tree; tree.linker(); auto t = tree.value();
    t.binaryPath = tree.root / "alternate" / "clang++";
    fs::create_directories(t.binaryPath.parent_path());
    std::ofstream(t.binaryPath.parent_path() / ("lld-link" + std::string(mcpplibs::os::exe_suffix))) << "fixture";
    expect(tc::clang_link_program_prefix(t) == tree.root / "bin");
}};

UTest linker_directory_is_not_an_executable_leaf{"ClangProgramSearch/LinkerDirectoryDoesNotEnablePrefix", [] {
    Tree tree;
    fs::create_directories(tree.root / "bin" / ("lld-link" + std::string(mcpplibs::os::exe_suffix)));
    expect(tc::clang_link_program_prefix(tree.value()).empty());
}};
