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

// `xlings` at `dir`, before mcpp's requirement table: its handshake names three features.
void old_xlings(const fs::path& dir) {
    s::write_executable(dir / "xlings", R"SH(#!/bin/sh
case "$1 $2" in
  "interface --version")
    printf '%s\n' '{"version":"2099.1.1","protocol_version":"1.23","capabilities":["install_packages"],"features":["index_dir","index_store","payload_status"],"home_layouts":[1]}'
    exit 0 ;;
esac
exit 0
)SH");
}

// A home of the stand-in xlings that meets the table (`s::stand_in_xlings`): ninja and patchelf
// placed by an install, gcc failed (FAKE_GCC=fail) or reported installed with nothing placed.
fs::path xlings_home(const fs::path& root) {
    s::stand_in_xlings(root, R"SH(here=$(cd "$(dirname "$0")/.." && pwd)
case "$1 $2" in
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
    if [ "$FAKE_SCOPE" = rebuilt ]; then
      printf '%s\n' '{"kind":"data","dataKind":"diagnostic","payload":{"level":"note","code":"scope.state_rebuilt","summary":"scope/.xlings/.xlings.json could not be read; it is kept as .xlings.json.unreadable and rebuilt as installs register their packages again","source":"scope/.xlings/.xlings.json","facts":[],"actions":[]}}'
    fi
    printf '%s\n' '{"kind":"result","exitCode":0}'; exit 0 ;;
  "interface set_index_mirror")
    if [ "$FAKE_MIRROR" = fail ]; then
      printf '%s\n' '{"kind":"error","code":"E_INTERNAL","message":"the home is read-only","recoverable":false}' '{"kind":"result","exitCode":1}'
      exit 1
    fi
    printf '%s\n' "$4" >> "$here/mirror.asked"
    printf '%s\n' '{"kind":"data","dataKind":"index_mirror","payload":{"mirror":"CN"}}' '{"kind":"result","exitCode":0}'; exit 0 ;;
  "interface "*)
    printf '%s\n' '{"kind":"result","exitCode":0}'; exit 0 ;;
esac
exit 0
)SH");
    return root;
}

// `mcpp self config --mirror <value>` on a terminal, `typed` answered at its prompt: the status and
// what the terminal showed.
std::pair<int, std::string> config_on_a_terminal(const fs::path& cwd, const env_list& env, std::string_view typed) {
    auto c = s::mcpp_command({"self", "config", "--mirror", "CN"}, cwd, {.env = env});
    s::spawn sp{.argv = c.argv, .cwd = cwd, .env = c.env};
    sp.in = sp.out = sp.err = s::stream::terminal;
    sp.session = true;
    auto proc = s::process::start(sp);
    if (!proc.wait_for(R"(Change it\? \[y/N\]:)", std::chrono::minutes{1})) return {-1, proc.terminal()};
    proc.send(typed);
    const int status = proc.wait(std::chrono::minutes{1});
    return {status, s::strip_escapes(proc.terminal())};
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
        // The refusals are this case's subject.
        e2e::expect_diagnostic("it is kept as .xlings.json.unreadable and rebuilt");
        for (const auto* reason : {"provider-not-owned", "provider-home-problem", "provider-payload-unusable",
                                   "provider-unavailable"})
            e2e::expect_diagnostic(std::format("\\[{}\\]", reason));

        // A: an xlings on PATH whose handshake misses an entry of the requirement table is not
        // reused; the home records the builtin registry and says once why.
        const auto old = root / "old";
        old_xlings(old);
        const auto a = root / "a-home";
        const env_list detect{{"MCPP_HOME", a.string()}, s::reusing,
                              {"MCPP_OFFLINE", "1"}, {"PATH", old.string() + ":" + path}};
        auto r = s::mcpp({"self", "init"}, root, {.env = detect});
        expect(fatal(e2e::contains(s::text(r), "this home uses mcpp's own registry"))) << "A: " << s::text(r);
        expect(eq(config_line(a, "provider"), std::string("builtin"))) << s::read_file(a / "config.toml");

        // B: `self init --provider xlings --xlings-home` reuses the stand-in's home and records both keys.
        const auto home = xlings_home(root / "xlings-home");
        const auto b = root / "b-home";
        const env_list reuse{{"MCPP_HOME", b.string()}, s::reusing,
                             {"MCPP_OFFLINE", "1"}, {"PATH", path}};
        r = s::mcpp({"self", "init", "--provider", "xlings", "--xlings-home", home.string()}, root, {.env = reuse});
        expect(fatal(e2e::contains(s::text(r), "the machine's xlings, home"))) << "B: " << s::text(r);
        expect(eq(config_line(b, "provider"), std::string("xlings")));
        expect(eq(fs::path(config_line(b, "home")).lexically_normal(), home.lexically_normal()));
        expect(fatal(fs::is_regular_file(b / "scope/xlings.toml"))) << "B: mcpp's scope was not declared";
        // ... which the document of the environment names, with its program; mcpp's own registry has none.
        const auto environment = [&](const env_list& env) {
            return s::json(s::mcpp({"self", "env", "--format", "json"}, root, {.env = env}).out);
        };
        auto told = environment(reuse);
        expect(eq(fs::path(told["data"].value("xlingsHome", "")).lexically_normal(), home.lexically_normal())) << told.dump();
        expect(eq(fs::path(told["data"].value("xlingsBinary", "")).lexically_normal(), (home / "bin/xlings").lexically_normal())) << told.dump();
        told = environment(detect);
        expect(eq(told["data"].value("xlingsHome", ""), told["data"].value("registry", "-"))) << told.dump();
        expect(eq(told["data"].value("xlingsBinary", "-"), std::string{})) << told.dump();

        // C: the mirror is that xlings', and a run without a terminal does not change it unasked.
        r = s::mcpp({"self", "config", "--mirror", "CN"}, root, {.env = reuse});
        expect(fatal(r.status != 0)) << "C: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "[provider-not-owned]"))) << "C: " << s::text(r);
        expect(eq(r.status, 2)) << "C: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "mcpp self config --mirror CN -y"))) << "C: " << s::text(r);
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
        // E: ... and the state of mcpp's scope the provider could not read, kept aside and rebuilt, is
        // said in the provider's words.
        auto rebuilt = online;
        rebuilt.emplace_back("FAKE_SCOPE", "rebuilt");
        r = s::mcpp({"toolchain", "install", "gcc@16.2.0"}, root, {.env = rebuilt});
        expect(fatal(r.status != 0)) << "E: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "its payload is not complete [provider-payload-unusable]"))) << "E: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "it is kept as .xlings.json.unreadable and rebuilt"))) << "E: " << s::text(r);

        // F: the xlings gone, every run refuses with the two ways out, and the builtin registry is one
        // command away that asks nothing of it.
        // The home is a real xlings home, whose configuration names xlings' own indices: the switch
        // does not read the reused home as a place of the registry.
        std::ofstream(home / ".xlings.json", std::ios::binary) << "{}\n";
        fs::remove(home / "bin/xlings");
        r = s::mcpp({"self", "env"}, root, {.env = reuse});
        expect(fatal(r.status != 0)) << "F: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "[provider-unavailable]"))) << "F: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "mcpp self init --provider builtin"))) << "F: " << s::text(r);
        told = environment(reuse);
        expect(eq(told["data"].value("xlingsHome", "-"), std::string{})) << told.dump();
        expect(eq(told["data"].value("mcppHome", "-"), b.string())) << told.dump();
        expect(fatal(eq(told["diagnostics"].size(), std::size_t{1}))) << told.dump();
        expect(eq(told["diagnostics"][0].value("code", ""), std::string("MCPP_CONFIGURATION_FAILED"))) << told.dump();
        expect(e2e::contains(told["diagnostics"][0].value("message", ""), "[provider-unavailable]")) << told.dump();
        auto oneRun = reuse;
        std::erase_if(oneRun, [](const auto& kv) { return kv.first == "MCPP_XLINGS_PROVIDER"; });
        oneRun.emplace_back("MCPP_XLINGS_PROVIDER", "builtin");
        r = s::mcpp({"self", "env"}, root, {.env = oneRun});
        expect(fatal(r.status == 0)) << "F: MCPP_XLINGS_PROVIDER=builtin for one run: " << s::text(r);
        r = s::mcpp({"self", "init", "--provider", "builtin"}, root, {.env = reuse});
        expect(eq(config_line(b, "provider"), std::string("builtin"))) << "F: " << s::text(r);
        expect(eq(config_line(b, "home"), std::string(""))) << "F: " << s::text(r);
    };

    "the mirror of a reused xlings changes when the user agrees"_test[s::unix_shell] = [] {
        // Design 2026-12-22 §5.1: the value it has already, `-y`, the prompt's three answers, a failure
        // in the xlings' words, and `-y` where the registry is mcpp's own.
        const auto root = s::case_dir();
        const auto home = xlings_home(root / "xlings-home");
        const auto asked = home / "mirror.asked";
        const env_list env{{"MCPP_HOME", (root / "home").string()}, s::reusing, {"MCPP_OFFLINE", "1"}};
        auto r = s::mcpp({"self", "init", "--provider", "xlings", "--xlings-home", home.string()}, root, {.env = env});
        expect(fatal(e2e::contains(s::text(r), "the machine's xlings, home"))) << s::text(r);

        r = s::mcpp({"self", "config", "--mirror", "GLOBAL"}, root, {.env = env});
        expect(eq(r.status, 0)) << s::text(r);
        expect(e2e::contains(s::text(r), "is GLOBAL already")) << s::text(r);
        expect(!fs::exists(asked)) << "a value it has already was set again";

        // Declined: Enter, and any answer but yes.
        for (const auto* typed : {"\n", "n\n", "\x04"}) {
            const auto [status, text] = config_on_a_terminal(root, env, typed);
            expect(eq(status, 1)) << text;
            expect(e2e::contains(text, "GLOBAL -> CN")) << text;
            expect(e2e::contains(text, "Unchanged")) << text;
        }
        expect(!fs::exists(asked)) << "a declined change was made";

        const auto [status, text] = config_on_a_terminal(root, env, "y\n");
        expect(eq(status, 0)) << text;
        expect(e2e::contains(text, home.filename().string())) << text;
        expect(fatal(fs::exists(asked))) << text;
        expect(e2e::contains(s::read_file(asked), "\"mirror\":\"CN\"")) << s::read_file(asked);

        fs::remove(asked);
        r = s::mcpp({"self", "config", "--mirror", "CN", "-y"}, root, {.env = env});
        expect(eq(r.status, 0)) << s::text(r);
        expect(e2e::contains(s::text(r), "the mirror of the machine's xlings")) << s::text(r);
        expect(fs::exists(asked)) << s::text(r);

        auto failing = env;
        failing.emplace_back("FAKE_MIRROR", "fail");
        e2e::expect_diagnostic("did not take the mirror CN");
        r = s::mcpp({"self", "config", "--mirror", "CN", "--yes"}, root, {.env = failing});
        expect(eq(r.status, 1)) << s::text(r);
        expect(e2e::contains(s::text(r), "the home is read-only")) << s::text(r);

        // mcpp's own registry asks nothing, with `-y` or without.
        const env_list own{{"MCPP_HOME", (root / "own").string()}, {"MCPP_OFFLINE", "1"}};
        for (const auto& args : {std::vector<std::string>{"self", "config", "--mirror", "CN"},
                                 std::vector<std::string>{"self", "config", "--mirror", "GLOBAL", "-y"}}) {
            r = s::mcpp(args, root, {.env = own});
            expect(eq(r.status, 0)) << s::text(r);
            expect(e2e::contains(s::text(r), std::format("xlings mirror = {}", args[3]))) << s::text(r);
        }
    };

    "the registry vendors no xlings, and what named one is ignored"_test = [] {
        // Design 2026-12-18 D4 (formerly 687's subject): the registry is written by the libxlings mcpp
        // links, so initializing a home places no xlings program in it. MCPP_VENDORED_XLINGS and
        // `[xlings] binary`, which named the program mcpp ran, are each said once, as deprecated and
        // ignored, with the way to reuse the machine's xlings instead.
        const auto root = s::case_dir();
        const auto home = root / "home";
        e2e::expect_diagnostic("MCPP_VENDORED_XLINGS is deprecated since");
        e2e::expect_diagnostic(R"(\[xlings\] binary = ".*" is deprecated since)");
        e2e::expect_diagnostic("init incomplete");
        const env_list env{{"MCPP_HOME", home.string()}, {"MCPP_OFFLINE", "1"},
                           {"MCPP_VENDORED_XLINGS", (root / "elsewhere" / s::exe("xlings")).string()}};
        auto r = s::mcpp({"self", "init"}, root, {.env = env});
        expect(fatal(s::count_lines(r.err, "MCPP_VENDORED_XLINGS is deprecated since") == 1u)) << "A: " << s::text(r);
        expect(e2e::contains(r.err, "and is ignored. To use this machine's xlings and its home")) << "A: " << s::text(r);
        expect(!fs::exists(home / "registry/bin" / s::exe("xlings"))) << "A: initializing the home placed an xlings program";

        const auto named = (root / "elsewhere" / s::exe("xlings")).generic_string();
        s::project(home, {{"config.toml", std::format("[xlings]\nprovider = \"builtin\"\nbinary = \"{}\"\n", named)}});
        r = s::mcpp({"self", "env"}, root, {.env = {{"MCPP_HOME", home.string()}, {"MCPP_OFFLINE", "1"}}});
        expect(fatal(s::count_lines(r.err, std::format(R"([xlings] binary = "{}" is deprecated since)", named)) == 1u)) << "B: " << s::text(r);
        expect(e2e::contains(r.err, "is ignored: the registry is mcpp's own")) << "B: " << s::text(r);
    };
}};

}  // namespace
