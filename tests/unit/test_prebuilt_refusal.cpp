import std;
import mcpplibs.mtest;
import mcpp.manifest;
import mcpp.pack.abi_tag;
import mcpp.pack.prebuilt;

using namespace mcpplibs::mtest;
namespace fs = std::filesystem;

// The refusal of a prebuilt library lists what the package publishes. A leg holds an archive and a shared library with
// one tag, and the tag is said once; two device builds of one tag are two lines.

namespace {

std::size_t times(std::string_view text, std::string_view word) {
    std::size_t n = 0;
    for (auto at = text.find(word); at != std::string_view::npos; at = text.find(word, at + word.size())) ++n;
    return n;
}

} // namespace

UTest a_published_tag_is_listed_once{"PrebuiltRefusal/APublishedTagIsListedOnce", [] {
    const auto root = fs::temp_directory_path() / "mcpp-prebuilt-refusal";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root / "lib");
    mcpp::manifest::Manifest manifest;
    const auto publish = [&](std::string file, std::string_view role, std::string_view abi, std::string_view accel = {}) {
        std::ofstream(root / "lib" / file) << "x";
        mcpp::manifest::RuntimeArtifact artifact;
        artifact.role = role;
        artifact.path = fs::path("lib") / file;
        artifact.provenance = std::string(mcpp::pack::kPackProvenancePrefix);
        artifact.abi = abi;
        artifact.accel = accel;
        manifest.runtimeConfig.artifacts.push_back(std::move(artifact));
    };
    publish("libx.a", "static-library", "x86_64-linux-gnu-clang23-libcxx23-c++23");
    publish("libx.so", "shared-library", "x86_64-linux-gnu-clang23-libcxx23-c++23");
    publish("liby.a", "static-library", "aarch64-linux-gnu-clang23-libcxx23-c++23", "cuda12.8+{sm_80}");
    publish("libz.a", "static-library", "aarch64-linux-gnu-clang23-libcxx23-c++23", "cuda12.8+{sm_90}");

    const auto current = mcpp::pack::parse_abi_tag("riscv64-linux-gnu-gcc16-libstdcxx16-c++23");
    expect(fatal(current.has_value()));
    mcpp::pack::PrebuiltCheck check;
    check.packageRoot = root;
    check.packageLabel = "x@0.1.0";
    check.current = *current;
    const auto answer = mcpp::pack::check_prebuilt(manifest, check);
    fs::remove_all(root, ec);
    expect(fatal(!answer.has_value()));
    const auto& said = answer.error();
    const auto list = said.substr(0, said.find("closest is"));
    expect(eq(times(list, "x86_64-linux-gnu-clang23-libcxx23-c++23\n"), 1u)) << said;
    expect(eq(times(list, "aarch64-linux-gnu-clang23-libcxx23-c++23  accel="), 2u)) << said;
}};
