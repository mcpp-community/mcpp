// The supplied search prefix of a local Clang tree's MSVC linker.
export module mcpp.toolchain.clang_program_search;

import std;
import mcpp.toolchain.model;

export namespace mcpp::toolchain {

// Empty leaves managed toolchains, other targets and explicit linkers unchanged.
std::filesystem::path clang_link_program_prefix(const Toolchain& tc);

}  // namespace mcpp::toolchain

module :private;

import mcpplibs.os.platform;

namespace mcpp::toolchain {

std::filesystem::path clang_link_program_prefix(const Toolchain& tc) {
    if (tc.compiler != CompilerId::Clang || !is_msvc_target(tc)
        || tc.localRoot.empty() || tc.tool_override("ld")) return {};
    std::error_code ec;
    // LLVM's MSVC linker route searches -B before its physical installation.
    // Keep the supplied spelling: the backing directory can be outside a grant.
    for (const auto& bin : {tc.localRoot / "bin", tc.binaryPath.parent_path()}) {
        if (bin.empty()) continue;
        const auto linker = bin / ("lld-link" + std::string(mcpplibs::os::exe_suffix));
        if (std::filesystem::is_regular_file(linker, ec)) return bin;
        ec.clear();
    }
    return {};
}

}  // namespace mcpp::toolchain
