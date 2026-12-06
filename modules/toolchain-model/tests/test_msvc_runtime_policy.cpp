import std;
import mcpplibs.mtest;
import mcpp.toolchain.model;
import mcpp.toolchain.msvc_runtime_policy;

using namespace mcpplibs::mtest;
namespace tc = mcpp::toolchain;

namespace {
tc::Toolchain clang_msvc() {
    tc::Toolchain t;
    t.compiler = tc::CompilerId::Clang;
    t.targetTriple = "x86_64-pc-windows-msvc";
    return t;
}
}

UTest exact_nostdlib_omits_injected_defaults{"MsvcRuntimePolicy/ExactNoStdlibOmitsInjectedDefaults", [] {
    const std::vector<std::string> words {"-nostdlib", "-Wl,/entry:mainCRTStartup"};
    expect(tc::omit_clang_msvc_default_libraries(clang_msvc(), words));
}};

UTest only_exact_nostdlib_requests_omission{"MsvcRuntimePolicy/OnlyExactNoStdlibRequestsOmission", [] {
    for (const std::string word : {"-nostdlib++", "-nodefaultlibs", "-Wl,-nostdlib",
                                   "prefix-nostdlib", "-nostdlib=suffix"}) {
        const std::vector<std::string> words {word};
        expect(!tc::omit_clang_msvc_default_libraries(clang_msvc(), words)) << word;
    }
    expect(!tc::omit_clang_msvc_default_libraries(clang_msvc(), {}));
}};

UTest other_compilers_and_abis_are_unchanged{"MsvcRuntimePolicy/OtherCompilersAndAbisAreUnchanged", [] {
    const std::vector<std::string> words {"-nostdlib"};
    auto t = clang_msvc(); t.compiler = tc::CompilerId::GCC;
    expect(!tc::omit_clang_msvc_default_libraries(t, words));
    t = clang_msvc(); t.compiler = tc::CompilerId::MSVC;
    expect(!tc::omit_clang_msvc_default_libraries(t, words));
    t = clang_msvc(); t.targetTriple = "x86_64-linux-gnu";
    expect(!tc::omit_clang_msvc_default_libraries(t, words));
    t = clang_msvc(); t.targetTriple = "x86_64-w64-windows-gnu";
    expect(!tc::omit_clang_msvc_default_libraries(t, words));
}};
