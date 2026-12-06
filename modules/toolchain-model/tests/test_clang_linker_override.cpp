import std;
import mcpplibs.mtest;
import mcpp.toolchain.model;
import mcpp.toolchain.linkmodel;
import mcpp.toolchain.clang_linker_override;

using namespace mcpplibs::mtest;
namespace tc = mcpp::toolchain;

namespace {
tc::Toolchain stated(std::string triple = "x86_64-pc-windows-msvc") {
    tc::Toolchain t;
    t.compiler = tc::CompilerId::Clang;
    t.targetTriple = std::move(triple);
    t.toolOverrides.push_back({"ld", std::filesystem::path("/chosen tree/custom linker.exe")});
    return t;
}
}

UTest msvc_selects_the_exact_executable_with_an_empty_prefix{"ClangLinkerOverride/MsvcSelectsExactExecutable", [] {
    const auto t = stated();
    const auto words = tc::clang_linker_override_tokens(t, tc::no_escape);
    expect(fatal(eq(words.size(), std::size_t{3})));
    expect(eq(words[0], std::string("-B")));
    expect(words[1].empty());
    expect(eq(words[2], "-fuse-ld=" + t.tool_override("ld")->string()));
}};

UTest a_rendered_channel_preserves_the_empty_argument{"ClangLinkerOverride/RenderedChannelPreservesEmptyArgument", [] {
    const auto words = tc::clang_linker_override_tokens(stated(), [](const auto& p) {
        return "\"" + p.generic_string() + "\"";
    });
    expect(eq(words[1], std::string("\"\"")));
    expect(eq(words[2], std::string("-fuse-ld=\"/chosen tree/custom linker.exe\"")));
}};

UTest other_clang_target_routes_keep_their_ld_path_selector{"ClangLinkerOverride/OtherAbisKeepLdPath", [] {
    for (const auto* triple : {"x86_64-linux-gnu", "aarch64-apple-darwin", "x86_64-windows-gnu"}) {
        const auto t = stated(triple);
        const auto words = tc::clang_linker_override_tokens(t, tc::no_escape);
        expect(eq(words.size(), std::size_t{1}));
        expect(eq(words[0], "--ld-path=" + t.tool_override("ld")->string()));
    }
}};

UTest an_absent_override_or_other_compiler_changes_nothing{"ClangLinkerOverride/UnstatedAndOtherCompilersUnchanged", [] {
    auto t = stated(); t.toolOverrides.clear();
    expect(tc::clang_linker_override_tokens(t, tc::no_escape).empty());
    t = stated(); t.compiler = tc::CompilerId::GCC;
    expect(tc::clang_linker_override_tokens(t, tc::no_escape).empty());
    t.compiler = tc::CompilerId::MSVC;
    expect(tc::clang_linker_override_tokens(t, tc::no_escape).empty());
}};
