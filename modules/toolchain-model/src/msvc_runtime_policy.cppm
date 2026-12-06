// Default-library policy for a project's explicitly library-free link.
export module mcpp.toolchain.msvc_runtime_policy;

import std;
import mcpp.toolchain.model;

export namespace mcpp::toolchain {

// linkWords are parsed project link words, not a rendered command. Omitting
// the compiler's CRT defaults does not suppress other objects' directives.
bool omit_clang_msvc_default_libraries(const Toolchain& tc,
                                      std::span<const std::string> linkWords);

} // namespace mcpp::toolchain

module :private;

namespace mcpp::toolchain {

bool omit_clang_msvc_default_libraries(const Toolchain& tc,
                                      std::span<const std::string> linkWords) {
    return tc.compiler == CompilerId::Clang && is_msvc_target(tc)
        && std::ranges::contains(linkWords, std::string("-nostdlib"));
}

} // namespace mcpp::toolchain
