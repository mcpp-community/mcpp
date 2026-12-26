// Which payload of a store a path or a command names (mcpp.provider.select, mcpp#1140): the packaging revision of that
// payload is part of what the path names.
import std;
import mcpplibs.mtest;
import mcpp.provider.select;

using namespace mcpplibs::mtest;
namespace fs = std::filesystem;
namespace provider = mcpp::provider;

namespace {
const fs::path store = "/h/registry/data/xpkgs";
}

UTest a_path_names_its_payload{"PayloadRevisions/APathOfAStoreNamesItsPayload", [] {
    const auto holding = [](const fs::path& p) { return provider::payload_holding(p).value_or(fs::path{}).generic_string(); };
    expect(eq(holding(store / "xim-x-gcc/16.2.0/bin/g++"), std::string("/h/registry/data/xpkgs/xim-x-gcc/16.2.0")));
    expect(eq(holding(store / "compat-x-zlib/1.3.1"), std::string("/h/registry/data/xpkgs/compat-x-zlib/1.3.1")));
    expect(eq(holding(store / "xim-x-gcc"), std::string{})) << "a package without a version is no payload";
    expect(eq(holding("/usr/bin/g++"), std::string{}));
}};

UTest a_command_names_its_payloads{"PayloadRevisions/ACommandNamesThePayloadsItReads", [] {
    const std::vector<fs::path> stores{store, "/p/.mcpp/data/xpkgs"};
    const auto named = [&](std::string_view text) {
        std::vector<std::string> out;
        for (auto const& p : provider::payloads_named(text, stores)) out.push_back(p.generic_string());
        return out;
    };
    using Names = std::vector<std::string>;
    expect(eq(named("--sysroot=/h/registry/subos/default\n-isystem/h/registry/data/xpkgs/xim-x-glibc/2.43/include\n"
                    "-isystem/h/registry/data/xpkgs/xim-x-glibc/2.43/include/x\n-B/h/registry/data/xpkgs/xim-x-binutils/2.45"),
              Names{"/h/registry/data/xpkgs/xim-x-binutils/2.45", "/h/registry/data/xpkgs/xim-x-glibc/2.43"}));
    expect(eq(named("\"-I/p/.mcpp/data/xpkgs/compat-x-a/1.0\" -DX"), Names{"/p/.mcpp/data/xpkgs/compat-x-a/1.0"}));
    expect(eq(named("-I/h/registry/data/xpkgs/compat-x-a -I/usr/include"), Names{}));
    expect(eq(named("-I\\p\\.mcpp\\data\\xpkgs\\compat-x-a\\1.0\\include"), Names{"/p/.mcpp/data/xpkgs/compat-x-a/1.0"}));
}};
