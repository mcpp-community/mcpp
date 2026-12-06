// Explicit Clang linker selection, shared by project and build-program links.
export module mcpp.toolchain.clang_linker_override;

import std;
import mcpp.toolchain.model;

export namespace mcpp::toolchain {

// esc renders a path for the consumer's channel. Its empty path is an empty
// argument, not an omitted optional value; no_escape is correct for argv.
std::vector<std::string> clang_linker_override_tokens(
    const Toolchain& tc,
    const std::function<std::string(const std::filesystem::path&)>& esc);

}  // namespace mcpp::toolchain

module :private;

namespace mcpp::toolchain {

std::vector<std::string> clang_linker_override_tokens(
    const Toolchain& tc,
    const std::function<std::string(const std::filesystem::path&)>& esc) {
    if (tc.compiler != CompilerId::Clang) return {};
    const auto* linker = tc.tool_override("ld");
    if (!linker) return {};
    if (!is_msvc_target(tc)) return {"--ld-path=" + esc(*linker)};

    // LLVM's MSVC route uses GetProgramPath, not the --ld-path consumer.
    // Its empty -B prefix tests this exact name before its installation/PATH
    // search, whereas -fuse-ld=<absolute> alone can acquire a triple prefix.
    // Keep the full name: selecting a basename in a directory can silently
    // fall back to another same-named executable when that file disappears.
    return {"-B", esc({}), "-fuse-ld=" + esc(*linker)};
}

}  // namespace mcpp::toolchain
