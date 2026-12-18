// A home's provider (design 2026-12-18 D22, D25, §5.13): decided at initialization, recorded in
// config.toml, checked on every run, and, when it is the machine's xlings, the owner of its home's
// mirror; a failure of it ends with the check and the way out. The machine's xlings is a stand-in
// that answers its handshake and its home (`interface --version`, `interface env`) and every
// capability, so the case's outcome does not depend on an xlings release.
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

using env_list = std::vector<std::pair<std::string, std::optional<std::string>>>;

// `xlings` at `dir`: a handshake meeting mcpp's requirement table (`current`) or one before it, the
// home above `dir` as the one it uses, ninja and patchelf placed by an install, gcc failed
// (FAKE_GCC=fail) or reported installed with nothing placed.
void stand_in(const fs::path& dir, bool current) {
    fs::create_directories(dir);
    const std::string features = current
        ? R"("index_dir","index_store","payload_status","sync_index","payload_currency","binding_state","network_diagnostics","download_socket_budgets","read_only_queries","store_roots","step_outcomes","hook_notices","capability_records","environment_info","index_status","index_mirror","store_bundle","install_keep_selection")"
        : R"("index_dir","index_store","payload_status")";
    const std::string script = std::string(R"SH(#!/bin/sh
here=$(cd "$(dirname "$0")/.." && pwd)
case "$1 $2" in
  "interface --version")
    printf '%s\n' '{"version":"2099.1.1","protocol_version":"1.23","capabilities":["install_packages","payload_status","sync_index","environment_info","index_status","index_mirror","system_status","network_endpoints","probe_url"],"features":[)SH")
        + features + R"SH(],"home_layouts":[1]}'
    exit 0 ;;
  "interface env")
    printf '{"kind":"data","dataKind":"env","payload":{"xlingsHome":"%s"}}\n{"kind":"result","exitCode":0}\n' "$here"
    exit 0 ;;
  "interface install_packages")
    target=$(printf '%s' "$4" | sed -n 's/.*"targets":\["\([^"]*\)".*/\1/p')
    name=${target#*:}; version=${name#*@}; name=${name%@*}
    case "$name" in
      ninja|patchelf)
        d="$here/data/xpkgs/xim-x-$name/$version"
        mkdir -p "$d/bin"
        for f in "$d/$name" "$d/bin/$name"; do printf '#!/bin/sh\necho 1.13.2\n' > "$f"; chmod +x "$f"; done
        printf '%s\n' '{"kind":"result","exitCode":0}'; exit 0 ;;
    esac
    if [ "$FAKE_GCC" = fail ]; then
      printf '%s\n' '{"kind":"error","code":"E_INTERNAL","message":"the home configuration cannot be read","recoverable":false,"hint":"xlings self doctor --fix"}' '{"kind":"result","exitCode":1}'
      exit 1
    fi
    printf '%s\n' '{"kind":"result","exitCode":0}'; exit 0 ;;
  "interface "*)
    printf '%s\n' '{"kind":"result","exitCode":0}'; exit 0 ;;
esac
exit 0
)SH";
    const auto file = dir / "xlings";
    std::ofstream(file, std::ios::binary) << script;
    fs::permissions(file, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec
                              | fs::perms::others_read | fs::perms::others_exec);
}

// A home of the stand-in: its entry and its default environment, as an xlings home has them.
fs::path xlings_home(const fs::path& root) {
    stand_in(root / "bin", /*current=*/true);
    fs::create_directories(root / "subos/default");
    std::ofstream(root / "subos/default/.xlings.json") << "{}";
    fs::create_directories(root / "data/xpkgs");
    return root;
}

std::string config_line(const fs::path& home, std::string_view key) {
    std::smatch m;
    const auto text = s::read_file(home / "config.toml");
    const std::regex line{std::format(R"RE((^|\n){} *= *"([^"]*)")RE", key)};
    return std::regex_search(text, m, line) ? m[2].str() : std::string("absent");
}

E2E provider{"provider", s::home_fixture, [] {
    "a home's provider is decided at initialization and checked on every run"_test[s::unix_shell] = [] {
        const auto root = s::case_dir();
        const auto path = s::env("PATH").value_or("");
        // The stand-in places no toolchain, so a home it serves stays without a build's tools; the
        // refusals are this case's subject.
        e2e::expect_diagnostic("init incomplete: ninja missing from sandbox");
        for (const auto* reason : {"provider-not-owned", "provider-home-problem", "provider-payload-unusable",
                                   "provider-unavailable"})
            e2e::expect_diagnostic(std::format("\\[{}\\]", reason));

        // A: an xlings on PATH whose handshake misses an entry of the requirement table is not
        // reused; the home records the builtin registry and says once why.
        const auto old = root / "old";
        stand_in(old, /*current=*/false);
        const auto a = root / "a-home";
        const env_list detect{{"MCPP_HOME", a.string()}, {"MCPP_XLINGS_PROVIDER", std::nullopt},
                              {"MCPP_OFFLINE", "1"}, {"PATH", old.string() + ":" + path}};
        auto r = s::mcpp({"self", "init"}, root, {.env = detect});
        expect(fatal(e2e::contains(s::text(r), "this home uses mcpp's own registry"))) << "A: " << s::text(r);
        expect(eq(config_line(a, "provider"), std::string("builtin"))) << s::read_file(a / "config.toml");

        // B: `self init --provider xlings --xlings-home` reuses the stand-in's home and records both keys.
        const auto home = xlings_home(root / "xlings-home");
        const auto b = root / "b-home";
        const env_list reuse{{"MCPP_HOME", b.string()}, {"MCPP_XLINGS_PROVIDER", std::nullopt},
                             {"MCPP_OFFLINE", "1"}, {"PATH", path}};
        r = s::mcpp({"self", "init", "--provider", "xlings", "--xlings-home", home.string()}, root, {.env = reuse});
        expect(fatal(e2e::contains(s::text(r), "the machine's xlings, home"))) << "B: " << s::text(r);
        expect(eq(config_line(b, "provider"), std::string("xlings")));
        expect(eq(fs::path(config_line(b, "home")).lexically_normal(), home.lexically_normal()));
        expect(fatal(fs::is_regular_file(b / "scope/xlings.toml"))) << "B: mcpp's scope was not declared";

        // C: the mirror is that xlings'.
        r = s::mcpp({"self", "config", "--mirror", "CN"}, root, {.env = reuse});
        expect(fatal(r.status != 0)) << "C: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "[provider-not-owned]"))) << "C: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "xlings config --mirror CN"))) << "C: " << s::text(r);

        // D: an install the xlings fails in its home, and one it reports done with nothing placed, end
        // with its words, the check and the way out.
        env_list online = reuse;
        std::erase_if(online, [](const auto& kv) { return kv.first == "MCPP_OFFLINE"; });
        online.emplace_back("MCPP_OFFLINE", std::nullopt);
        auto failing = online;
        failing.emplace_back("FAKE_GCC", "fail");
        r = s::mcpp({"toolchain", "install", "gcc@16.2.0"}, root, {.env = failing});
        expect(fatal(r.status != 0)) << "D: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "the home configuration cannot be read [provider-home-problem]"))) << "D: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "help: xlings self doctor --fix"))) << "D: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "mcpp self init --provider builtin"))) << "D: " << s::text(r);
        r = s::mcpp({"toolchain", "install", "gcc@16.2.0"}, root, {.env = online});
        expect(fatal(r.status != 0)) << "E: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "its payload is not complete [provider-payload-unusable]"))) << "E: " << s::text(r);

        // F: the xlings gone, every run refuses with the two ways out, and the builtin registry is one
        // command away that asks nothing of it.
        fs::remove(home / "bin/xlings");
        r = s::mcpp({"self", "env"}, root, {.env = reuse});
        expect(fatal(r.status != 0)) << "F: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "[provider-unavailable]"))) << "F: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "mcpp self init --provider builtin"))) << "F: " << s::text(r);
        r = s::mcpp({"self", "init", "--provider", "builtin"}, root, {.env = reuse});
        expect(eq(config_line(b, "provider"), std::string("builtin"))) << "F: " << s::text(r);
        expect(eq(config_line(b, "home"), std::string(""))) << "F: " << s::text(r);
    };
}};

}  // namespace
