import std;
import mcpplibs.mtest;
import mcpp.build.flags;
import mcpp.build.plan;
import mcpp.toolchain.clang;
import mcpp.toolchain.dialect;
import mcpp.toolchain.hostflags;
import mcpp.toolchain.linkmodel;
import mcpp.toolchain.model;

using namespace mcpplibs::mtest;

namespace {
mcpp::build::BuildPlan project() {
    mcpp::build::BuildPlan p;
    p.toolchain.compiler = mcpp::toolchain::CompilerId::Clang;
    p.toolchain.targetTriple = "x86_64-pc-windows-msvc";
    p.manifest.buildConfig.ldflags = {"-nostdlib"};
    return p;
}

void expect_project_omission(const mcpp::build::BuildPlan& p, std::string_view crt) {
    const auto flags = mcpp::build::compute_flags(p);
    for (const auto* compile : {&flags.cxx, &flags.cc}) {
        expect(ne(compile->find(crt), std::string::npos));
        expect(ne(compile->find("-fms-omit-default-lib"), std::string::npos));
    }
    for (const auto* link : {&flags.ld, &flags.ldC}) {
        expect(ne(link->find("-nostdlib"), std::string::npos));
        expect(eq(link->find("nodefaultlib"), std::string::npos));
        expect(eq(link->find("-fms-omit-default-lib"), std::string::npos));
    }
}

void expect_std_commands_keep_crt(std::span<const std::string> commands,
                                  std::string_view crt) {
    expect(eq(commands.size(), 2u));
    for (const auto& command : commands) {
        expect(ne(command.find(crt), std::string::npos));
        expect(eq(command.find("-fms-omit-default-lib"), std::string::npos));
    }
}
}

// mcpp#1051: a driver-level library omission cannot erase directives already
// embedded in objects by the compiler's explicit CRT selection.
UTest project_keeps_abi_omits_injected_defaults{"MsvcRuntimePolicyFlags/ProjectKeepsAbiOmitsInjectedDefaults", [] {
    expect_project_omission(project(), "-fms-runtime-lib=dll");
}};

UTest static_crt_keeps_abi_omits_injected_defaults{"MsvcRuntimePolicyFlags/StaticCrtKeepsAbiOmitsInjectedDefaults", [] {
    auto p = project(); p.manifest.buildConfig.linkage = "static";
    expect_project_omission(p, "-fms-runtime-lib=static");
    p = project(); p.manifest.buildConfig.cxxRuntime = "self-contained";
    expect_project_omission(p, "-fms-runtime-lib=static");
}};

UTest project_flags_are_parsed_before_policy{"MsvcRuntimePolicyFlags/ProjectFlagsAreParsedBeforePolicy", [] {
    auto p = project();
    p.manifest.buildConfig.ldflags = {"-Wl,/entry:mainCRTStartup \"-nostdlib\""};
    expect_project_omission(p, "-fms-runtime-lib=dll");
}};

UTest contract_and_host_do_not_inherit_omission{"MsvcRuntimePolicyFlags/ContractAndHostDoNotInheritOmission", [] {
    const auto p = project();
    const auto contract = mcpp::build::compute_build_contract_flags(p);
    for (const auto* compile : {&contract.cxx, &contract.cc}) {
        expect(ne(compile->find("-fms-runtime-lib=dll"), std::string::npos));
        expect(eq(compile->find("-fms-omit-default-lib"), std::string::npos));
    }
    const auto host = mcpp::toolchain::host_compile_tokens(p.toolchain,
        mcpp::toolchain::HostFlagOptions{}, mcpp::toolchain::no_escape);
    expect(!std::ranges::contains(host, std::string("-fms-omit-default-lib")));
}};

UTest std_commands_keep_the_crt_defaults{"MsvcRuntimePolicyFlags/StdCommandsKeepCrtDefaults", [] {
    auto p = project();
    const auto cache = std::filesystem::temp_directory_path() / "mcpp-runtime-policy-std";
    p.toolchain.stdModuleSource = cache / "std.cppm";
    p.toolchain.stdCompatSource = cache / "std.compat.cppm";
    for (const bool staticCrt : {false, true}) {
        // The standard-library builder takes the ABI word, not project flags.
        const auto crt = mcpp::toolchain::msvc_abi_crt_word(p.toolchain, staticCrt);
        const auto standard = mcpp::toolchain::clang::std_module_build_commands(
            p.toolchain, cache, cache / "std.pcm", "", "-std=c++23", crt);
        const auto compat = mcpp::toolchain::clang::std_compat_build_commands(
            p.toolchain, cache, cache / "std.compat.pcm", cache / "std.pcm",
            "", "-std=c++23", crt);
        expect_std_commands_keep_crt(standard, crt);
        expect_std_commands_keep_crt(compat, crt);
    }
}};

UTest other_link_words_leave_defaults_unchanged{"MsvcRuntimePolicyFlags/OtherLinkWordsLeaveDefaultsUnchanged", [] {
    for (const std::string word : {"", "-nostdlib++", "-nodefaultlibs", "-Wl,-nostdlib",
                                   "prefix-nostdlib", "-nostdlib=suffix"}) {
        auto p = project(); p.manifest.buildConfig.ldflags = {word};
        const auto flags = mcpp::build::compute_flags(p);
        expect(eq(flags.cxx.find("-fms-omit-default-lib"), std::string::npos)) << word;
        expect(eq(flags.cc.find("-fms-omit-default-lib"), std::string::npos)) << word;
    }
}};
