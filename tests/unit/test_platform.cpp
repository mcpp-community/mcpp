
import std;
import mcpplibs.mtest;
import mcpp.manifest;
import mcpp.platform;
import mcpp.build.prepare_inputs;
import mcpp.toolchain.triple;
import mcpp.toolchain.target_rows;
import mcpp.toolchain.platform;
import mcpp.toolchain.payloads;
import mcpp.toolchain.target_schema;

using namespace mcpplibs::mtest;

// SPEC-013 (design 2026-10-28): what a platform states, how it is read in its
// three places, which platform a graph selects, how the tiers merge, and the
// two templates of the link (artifact names, seal steps). Tables, so each rule
// is one row.

namespace mm = mcpp::manifest;
namespace mp = mcpp::manifest::platform;
namespace pf = mcpp::platform;
namespace cfgpred = mcpp::build::cfgpred;

namespace {

mm::Manifest parse(std::string_view text) {
    auto m = mm::parse_string(text);
    if (!m) expect(false) << m.error().format();
    return m ? *m : mm::Manifest{};
}

std::string parse_error(std::string_view text) {
    auto m = mm::parse_string(text);
    return m ? std::string{} : m.error().message;
}

pf::Matches matcher(std::string_view triple, std::string_view platformPackage = {}) {
    auto c = cfgpred::context_for(triple, platformPackage);
    return [c](std::string_view sel) { return cfgpred::matches(std::string(sel), c); };
}

constexpr std::string_view kPlatform = R"(
[package]
name = "board-platform"
version = "1.2.0"

[platform]
targets   = ["x86_64-openkal", "aarch64-openkal"]
toolchain = "llvm@23.1.3"
runner    = { cmd = ["okrun", "{}"], host = "same-arch" }
carrier   = { package = "openkal-run@0.1.1", section = ".oke", main = "carrier/main.cpp" }

[platform.layers]
"c++-abi"        = "openkal-llvm-runtime@0.16.3"
c-abi            = { name = "openkal-musl", version = "0.22.3", default-features = false, features = ["posix"] }
kernel-abi       = false

[platform.tools]
okld  = "openkal-tools@0.1.1"
probe = { program = "probe-rs" }

[platform.build]
cxxflags = ["-fPIC"]
[platform.build.'cfg(arch = "aarch64")']
cxxflags = ["-ffixed-x18"]

[platform.link]
driver = "lld"
start  = "ok_main"
flags  = ["-shared"]
inputs = [{ from = ["okld", "note-source"], as = "ok-notes.S" }, { file = "crt/x.o" }]
exe    = "{name}.oke"
shared = "lib{name}.okso"
seal   = [["okld", "note", "{}"], ["okld", "check", "{}", "--with", "{needed}"]]

[platform.hosted]
toolchain = "llvm@23.1.3"
[platform.hosted.layers]
c-abi = "openkal-musl@0.22.3"

[platform.versions]
openkal-musl = "0.22.3"
)";

} // namespace

// ── The reader ──────────────────────────────────────────────────────────────

UTest every_group_is_read{"PlatformManifest/EveryGroupIsRead", [] {
    auto m = parse(kPlatform);
    expect(fatal(bool(m.platformDeclared)));
    auto const& p = m.platform;
    expect(eq(p.targets.value, (std::vector<std::string>{"x86_64-openkal", "aarch64-openkal"})));
    expect(eq(p.toolchain.value, "llvm@23.1.3"));
    expect(eq(p.runner.cmd, (std::vector<std::string>{"okrun", "{}"})));
    expect(eq(p.runner.host, "same-arch"));
    expect(eq(p.carriers.at(0).package.spec.shortName, "openkal-run"));
    expect(eq(p.carriers.at(0).section, ".oke"));
    expect(p.carriers.at(0).main.ends_with("carrier/main.cpp"));
    expect(fatal(p.layers.contains("c++-abi")));
    expect(eq(p.layers.at("c++-abi").ref.spec.version, "0.16.3"));
    expect(eq(p.layers.at("c-abi").ref.spec.shortName, "openkal-musl"));
    expect(!(p.layers.at("c-abi").ref.spec.defaultFeatures));
    expect(eq(p.layers.at("c-abi").ref.spec.features, (std::vector<std::string>{"posix"})));
    expect(bool(p.layers.at("kernel-abi").ref.off));
    expect(eq(p.tools.at("okld").ref.spec.shortName, "openkal-tools"));
    expect(eq(p.tools.at("probe").ref.program, "probe-rs"));
    expect(eq(p.build.cxxflags, (std::vector<std::string>{"-fPIC"})));
    expect(fatal(eq(p.buildCfg.size(), 1u)));
    expect(eq(p.link.driver.value, "lld"));
    expect(eq(p.link.start.value, "ok_main"));
    expect(fatal(eq(p.link.inputs.size(), 2u)));
    expect(eq(p.link.inputs[0].as, "ok-notes.S"));
    expect(p.link.inputs[1].file.ends_with("crt/x.o"));
    expect(eq(p.link.seal.size(), 2u));
    expect(eq(p.hosted.toolchain.value, "llvm@23.1.3"));
    expect(p.hosted.layers.contains("c-abi"));
    expect(eq(p.versions.at("openkal-musl"), "0.22.3"));
    expect(eq(p.runner.origin.tier, mp::Tier::Platform));
    expect(gt(p.runner.origin.line, 0));
}};

// A platform names the systems of the rows it defines (SPEC-016 §2.3): the manifest
// accepts the array of tables the platform reader reads (refused before 2026.11.17.1).
UTest a_system_is_read{"PlatformManifest/ASystemIsRead", [] {
    auto m = parse(R"([package]
name    = "rows"
version = "0.1.0"

[[platform.system]]
name  = "netbsd"
uname = "NetBSD"

[[platform.system]]
name          = "quux"
object-format = "pe"
exe-suffix    = ".app"
shared-suffix = ".mod"

[[platform.define]]
triple       = "x86_64-netbsd"
clang-triple = "x86_64-unknown-netbsd10.2"
execution    = "netbsd"

[[platform.provider]]
serves = ["x86_64-netbsd"]
)");
    expect(fatal(bool(m.platformDeclared)));
    expect(fatal(eq(m.platform.systems.size(), 2u)));
    expect(eq(m.platform.systems[0].name, "netbsd"));
    expect(eq(m.platform.systems[0].uname, "NetBSD"));
    expect(eq(m.platform.systems[0].objectFormat, "")) << "unstated: the row's, then ELF";
    // What a system's rows share (2026.11.18.1): read before the format's convention.
    expect(eq(m.platform.systems[1].objectFormat, "pe"));
    expect(eq(m.platform.systems[1].exeSuffix, ".app"));
    expect(eq(m.platform.systems[1].sharedSuffix, ".mod"));
    expect(fatal(eq(m.platform.defines.size(), 1u)));
    expect(eq(m.platform.defines[0].objectFormat, "")) << "a row that states no format is its system's";
}};

UTest refusals_name_the_key{"PlatformManifest/RefusalsNameTheKey", [] {
    const std::string head = "[package]\nname = \"p\"\nversion = \"1.0.0\"\n";
    struct Row { std::string body; std::string_view says; };
    const Row rows[] = {
        { "[platform]\ntoolchain = \"llvm@23.1.3\"\n", "names the targets it serves" },
        { "[platform]\ntargets = [\"x86_64-openkal\"]\n[platform.layers]\nc-lib = \"x@1\"\n",
          "not a target-side layer" },
        { "[platform]\ntargets = [\"x86_64-openkal\"]\n[platform.link]\ndriver = \"gold\"\n",
          "\"compiler\"" },
        { "[platform]\ntargets = [\"x86_64-openkal\"]\n[platform.link]\nexe = \"x.oke\"\n",
          "{name}" },
        { "[platform]\ntargets = [\"x86_64-openkal\"]\n[platform.link]\nexe = \"lib{name}.oke\"\n",
          "begins with the target's name" },
        { "[platform]\ntargets = [\"x86_64-openkal\"]\nrunner = []\n", "empty command" },
        { "[platform]\ntargets = [\"x86_64-openkal\"]\nrunner = { cmd = [\"x\"], host = \"far\" }\n",
          "same-arch" },
        { "[platform]\ntargets = [\"x86_64-openkal\"]\n[platform.layers]\nc-abi = { version = \"1\" }\n",
          "names the package too" },
        { "[platform]\ntargets = [\"x86_64-openkal\"]\n[platform.layers]\nc-abi = { program = \"x\" }\n",
          "for a tool only" },
        { "[platform]\ntargets = [\"x86_64-openkal\"]\n[platform.link]\nshared = \"{name}{name}\"\n",
          "exactly once" },
        { "[platform]\ntargets = [\"x86_64-openkal\"]\n[platform.link]\nshared = \"lib/{name}.okso\"\n",
          "names no directory" },
        { "[platform]\ntargets = [\"x86_64-openkal\"]\nplugin = \"gen.mcpp\"\n",
          "must be \"build.mcpp\"" },
        { "[platform]\ntargets = [\"x86_64-openkal\"]\n[platform.layers]\n"
          "c-abi = { git = \"https://x/y.git\", tag = \"v1\" }\n",
          "a git source names the package too" },
        { "[target.'cfg(platform = \"openkal\")']\nplatform = \"x@1.0.0\"\n",
          "cannot be selected under a selector" },
        { "[target.x86_64-openkal]\nlayers = \"x\"\n", "must be a table" },
        { "[platform]\ntargets = [\"x86_64-openkal\"]\n[platform.layers]\n"
          "c-abi = { path = \"../c\", published = \"xim:c@1.0.0\" }\n", "accepted in `tools` only" },
        { "[platform]\ntargets = [\"x86_64-openkal\"]\n[platform.tools]\n"
          "okld = { path = \"../t\", published = \"okld\" }\n", "must be an ecosystem payload" },
    };
    for (auto const& r : rows) {
        auto e = parse_error(head + r.body);
        expect(ne(e.find(r.says), std::string::npos)) << r.body << "\n=> " << e;
    }
}};

// An unknown key, in `[platform]`, its tables or `[host]`, is a warning: a
// manifest written for a later mcpp still reads (SPEC-013 §18.1).
UTest unknown_keys_warn{"PlatformManifest/UnknownKeysWarn", [] {
    auto m = parse(R"(
[package]
name = "p"
version = "1.0.0"

[platform]
targets = ["x86_64-openkal"]
runner  = { cmd = ["okrun", "{}"], later = true }
[platform.hosted]
runner = ["x"]
[platform.link]
exe   = "{name}.oke"
later = "x"
[platform.build]
rustflags = ["-x"]

[host]
runner = ["x"]
)");
    std::string all;
    for (auto const& w : m.schemaWarnings) all += w + "\n";
    for (std::string_view key : { "'later' is not a key of a runner", "[platform.hosted] has unsupported key 'runner'",
                                  "[platform.link] has unsupported key 'later'",
                                  "[platform.build] has unsupported key 'rustflags'",
                                  "[host] has unsupported key 'runner'" })
        expect(ne(all.find(key), std::string::npos)) << key << "\n=> " << all;
    expect(eq(m.platform.link.exe.value, "{name}.oke"));
}};

UTest overrides_and_host_are_read{"PlatformManifest/OverridesAndHostAreRead", [] {
    auto m = parse(R"(
[package]
name = "app"
version = "0.1.0"

[host]
platform = "openkal-platform@0.17.1"

[target.'cfg(platform = "openkal")']
runner = { cmd = ["my-okrun", "{}"], exclusive = true }
[target.'cfg(platform = "openkal")'.layers]
c-abi = { path = "../openkal-musl" }
[target.'cfg(platform = "openkal")'.tools]
okld = { path = "../openkal-image/tools" }
[target.'cfg(platform = "openkal")'.link]
flags = ["--build-id"]

[target.x86_64-openkal]
platform = "none"
)");
    for (auto const& w : m.schemaWarnings) expect(false) << "unexpected warning: " << w;
    expect(bool(m.hostPlatform.platformSet));
    expect(eq(m.hostPlatform.platform.spec.shortName, "openkal-platform"));
    expect(fatal(eq(m.platformOverrides.size(), 2u)));
    auto const& o = m.platformOverrides[0];
    expect(eq(o.fields.runner.cmd.front(), "my-okrun"));
    expect(bool(o.fields.runner.exclusive));
    expect(o.fields.layers.at("c-abi").ref.spec.path.ends_with("openkal-musl"));
    expect(o.fields.tools.at("okld").ref.spec.path.ends_with("openkal-image/tools"));
    expect(eq(o.fields.link.flags.value, (std::vector<std::string>{"--build-id"})));
    expect(eq(o.fields.runner.origin.tier, mp::Tier::Manifest));
    expect(bool(m.platformOverrides[1].platformNone));
    // The runner's command is the row's template as well.
    expect(eq(m.targetOverrides.at("cfg(platform = \"openkal\")").runner.front(), "my-okrun"));
}};

UTest references_in_every_form{"PlatformManifest/ReferencesInEveryForm", [] {
    struct Row { std::string_view text; std::string_view ns, name, version; };
    const Row rows[] = {
        { "openkal-platform@0.17.1",          "mcpplibs", "openkal-platform", "0.17.1" },
        { "mcpplibs.openkal-platform@0.17.1", "mcpplibs", "openkal-platform", "0.17.1" },
        { "acme.board@1.0.0",                 "acme",     "board",            "1.0.0" },
    };
    for (auto const& r : rows) {
        auto ref = mp::parse_ref_text(r.text);
        expect(fatal(bool(ref))) << r.text;
        expect(eq(ref->spec.namespace_, r.ns));
        expect(eq(ref->spec.shortName, r.name));
        expect(eq(ref->spec.version, r.version));
    }
    expect(!mp::parse_ref_text("openkal-platform"));
    expect(!mp::parse_ref_text("@1.0"));
    expect(eq(mp::platform_name("openkal-platform"), "openkal"));
    expect(eq(mp::platform_name("stm32-bsp"), "stm32-bsp"));
}};

// SPEC-013 §4.3: a tool's published program is stated beside its source, and taken where the host starts images
// itself; every other host builds the tool, and one named by its program is found everywhere.
UTest a_tools_published_program_is_read_and_chosen_by_the_host{"PlatformSelect/AToolsPublishedProgramIsChosenByTheHost", [] {
    auto m = parse("[package]\nname = \"p\"\nversion = \"1.0.0\"\n[platform]\ntargets = [\"x86_64-openkal\"]\n"
                   "[platform.tools]\n"
                   "okld = { name = \"mcpplibs.openkal-tools\", version = \"0.10.5\", published = \"xim:okld@0.10.9\" }\n"
                   "okdos = \"openkal-tools@0.10.5\"\n"
                   "probe = { program = \"probe-rs\" }\n");
    auto const& tools = m.platform.tools;
    expect(fatal(eq(tools.size(), 3u)));
    auto const& published = tools.at("okld").ref;
    expect(eq(published.published, "xim:okld@0.10.9"));
    expect(eq(published.spec.version, "0.10.5")) << "the source stays beside it";
    const auto linux_ = *mcpp::toolchain::triple::parse("x86_64-linux-gnu");
    const auto openkal = *mcpp::toolchain::triple::parse("x86_64-openkal");
    using Route = pf::ToolRoute;
    expect(pf::tool_route(published, linux_) == Route::built);
    expect(pf::tool_route(published, openkal) == Route::published);
    expect(pf::tool_route(tools.at("okdos").ref, linux_) == Route::built);
    expect(pf::tool_route(tools.at("okdos").ref, openkal) == Route::absent);
    expect(pf::tool_route(tools.at("probe").ref, linux_) == Route::found);
    expect(pf::tool_route(tools.at("probe").ref, openkal) == Route::found);
}};

// ── Selection: the first tier that answers decides ─────────────────────────

UTest the_tiers_in_order{"PlatformSelect/TheTiersInOrder", [] {
    auto m = parse(R"(
[package]
name = "app"
version = "0.1.0"
[target.'cfg(os = "openkal")']
platform = "project-platform@1.0.0"
)");
    auto cfg = parse(R"(
[package]
name = "cfg"
version = "0.1.0"
[target.x86_64-openkal]
platform = "machine-platform@1.0.0"
)");
    auto t = matcher("x86_64-openkal");
    auto pick = [&](std::string_view flag, std::string_view env, bool project, bool config,
                    std::string_view column) {
        pf::ChoiceInputs in{ flag, env, "MCPP_TARGET_X86_64_OPENKAL_PLATFORM",
                             project ? std::span<const mp::Override>(m.platformOverrides)
                                     : std::span<const mp::Override>{},
                             config ? std::span<const mp::Override>(cfg.platformOverrides)
                                    : std::span<const mp::Override>{},
                             column };
        auto s = pf::select_target(in, t);
        if (auto&& failed = expect(bool(s)); !failed) failed << (s ? "" : s.error());
        return s ? (s->none ? std::string("none") : s->ref.spec.shortName) + "|"
                       + std::string(mp::tier_name(s->origin.tier))
                 : std::string("error");
    };
    expect(eq(pick("flag-platform@1.0.0", "env-platform@1.0.0", true, true, "row-platform@1.0.0"), "flag-platform|flag"));
    expect(eq(pick("", "env-platform@1.0.0", true, true, "row-platform@1.0.0"), "env-platform|env"));
    expect(eq(pick("", "", true, true, "row-platform@1.0.0"), "project-platform|mcpp.toml"));
    expect(eq(pick("", "", false, true, "row-platform@1.0.0"), "machine-platform|mcpp.toml"));
    expect(eq(pick("", "", false, false, "row-platform@1.0.0"), "row-platform|built-in"));
    expect(eq(pick("", "", false, false, ""), "none|built-in"));
    expect(eq(pick("none", "", true, true, "row-platform@1.0.0"), "none|flag"));
    // The column answered by the index (design 2026-11-16 §6.2): the same place, its own source.
    pf::ChoiceInputs indexed{ "", "", "", {}, {}, "acme.row-platform@*" };
    indexed.columnFromIndex = true;
    auto s = pf::select_target(indexed, t);
    expect(fatal(bool(s)));
    expect(eq(s->ref.spec.shortName, "row-platform"));
    expect(eq(std::string(mp::tier_name(s->origin.tier)), "index"));
    indexed.project = m.platformOverrides;
    s = pf::select_target(indexed, t);
    expect(fatal(bool(s)));
    expect(eq(s->ref.spec.shortName, "project-platform")) << "the project's statement comes before the index";
}};

UTest the_most_specific_selector_decides{"PlatformSelect/TheMostSpecificSelectorDecides", [] {
    auto m = parse(R"(
[package]
name = "app"
version = "0.1.0"
[target.x86_64-openkal]
platform = "triple@1.0.0"
[target.'cfg(arch = "x86_64")']
platform = "arch@1.0.0"
)");
    pf::ChoiceInputs in{ "", "", "", m.platformOverrides, {}, "" };
    auto s = pf::select_target(in, matcher("x86_64-openkal"));
    expect(fatal(bool(s)));
    expect(eq(s->ref.spec.shortName, "triple"));
    auto a = pf::select_target(in, matcher("aarch64-openkal"));
    expect(fatal(bool(a)));
    expect(bool(a->none));
}};

UTest the_host_graph{"PlatformSelect/TheHostGraph", [] {
    mp::Override project, config;
    config.platformSet = true;
    config.platform = *mp::parse_ref_text("machine@1.0.0");
    auto s = pf::select_host("", false, project, config);
    expect(fatal(bool(s)));
    expect(eq(s->ref.spec.shortName, "machine"));
    project.platformSet = true;
    project.platformNone = true;
    s = pf::select_host("", false, project, config);
    expect(fatal(bool(s)));
    expect(bool(s->none));
    s = pf::select_host("flag@2.0.0", true, project, config);
    expect(fatal(bool(s)));
    expect(eq(s->ref.spec.shortName, "flag"));
    expect(eq(s->origin.tier, mp::Tier::Flag));
}};

UTest a_directory_is_a_path{"PlatformSelect/ADirectoryIsAPath", [] {
    auto s = pf::parse_choice("path:/opt/board", {});
    expect(fatal(bool(s)));
    // Absolute on this machine: `D:/opt/board` on a Windows one.
    expect(s->ref.spec.path.ends_with("/opt/board")) << s->ref.spec.path;
    s = pf::parse_choice("../board", {});
    expect(fatal(bool(s)));
    expect(!(s->ref.spec.path.empty()));
    expect(!pf::parse_choice("not-a-reference", {}));
}};

// ── Merge: per field, flags appended, sequences replaced ───────────────────

UTest the_rules_of_section45{"PlatformMerge/TheRulesOfSection45", [] {
    auto base = parse(kPlatform).platform;
    mp::Statement over;
    over.runner.cmd = {"my-okrun", "{}"};
    over.runner.set = true;                      // argv form: keeps host
    over.build.cxxflags = {"-DUSER"};
    over.link.flags = { {"--build-id"}, {}, true };
    over.link.seal = { {"sign", "{}"} };
    over.link.sealSet = true;
    over.layers["c-abi"] = { mp::PackageRef{ .off = true }, {} };
    pf::merge(base, over);
    expect(eq(base.runner.cmd.front(), "my-okrun"));
    expect(eq(base.runner.host, "same-arch"));
    expect(eq(base.build.cxxflags, (std::vector<std::string>{"-fPIC", "-DUSER"})));
    expect(eq(base.link.flags.value, (std::vector<std::string>{"-shared", "--build-id"})));
    expect(fatal(eq(base.link.seal.size(), 1u)));
    expect(eq(base.link.seal.front().front(), "sign"));
    expect(eq(base.link.inputs.size(), 2u));      // not stated: kept
    expect(bool(base.layers.at("c-abi").ref.off));
    expect(!(base.layers.at("c++-abi").ref.off));
    expect(eq(base.link.start.value, "ok_main"));
}};

UTest enabled_belongs_to_the_command{"PlatformMerge/EnabledBelongsToTheCommand", [] {
    // R1, R2: `cmd`, `requires` and `enabled` are one statement; a table without `cmd`
    // adjusts the runner below it; `longlived` stands until a nearer statement writes it.
    mp::Statement base;
    base.runner.cmd = {"dirun", "{}"};
    base.runner.requires_ = {"xim:dirun@0.4.0"};
    base.runner.enabled = false;
    base.runner.enabledSet = true;
    base.runner.set = true;
    base.runners["web"].cmd = {"emrun", "{}"};
    base.runners["web"].longlived = base.runners["web"].longlivedSet = true;
    base.runners["web"].set = true;

    mp::Statement enable;                        // `runner = { enabled = true }`
    enable.runner.enabled = true;
    enable.runner.enabledSet = true;
    enable.runners["web"].enabled = false;       // `runners.web = { enabled = false }`
    enable.runners["web"].enabledSet = true;
    auto a = base;
    pf::merge(a, enable);
    expect(bool(a.runner.enabled));
    expect(eq(a.runner.cmd.front(), "dirun"));
    expect(eq(a.runner.requires_.size(), 1u));
    expect(!a.runners.at("web").enabled);
    expect(eq(a.runners.at("web").cmd.front(), "emrun"));
    expect(bool(a.runners.at("web").longlived));

    mp::Statement replace;                       // `runner = ["wine", "{}"]`: a new statement
    replace.runner.cmd = {"wine", "{}"};
    replace.runner.set = true;
    auto b = base;
    pf::merge(b, replace);
    expect(bool(b.runner.enabled));
    expect(b.runner.requires_.empty());
}};

UTest a_runner_table_states_enabled_and_longlived{"PlatformManifest/ARunnerTableStatesEnabledAndLonglived", [] {
    auto m = parse(R"(
[package]
name = "app"
version = "0.1.0"

[target.x86_64-freebsd]
runner = { enabled = true }

[target.wasm32-emscripten.runners]
web = { cmd = ["emrun", "{}"], longlived = true, enabled = false }
)");
    for (auto const& w : m.schemaWarnings) expect(false) << "unexpected warning: " << w;
    expect(fatal(eq(m.platformOverrides.size(), 2u)));
    auto of = [&](std::string_view selector) -> const mp::Statement& {
        for (auto const& o : m.platformOverrides)
            if (o.selector == selector) return o.fields;
        expect(fatal(false)) << "no override for " << selector;
        return m.platformOverrides.front().fields;
    };
    auto const& f = of("x86_64-freebsd").runner;
    expect(!f.set);
    expect(bool(f.enabledSet) && bool(f.enabled));
    auto const& web = of("wasm32-emscripten").runners.at("web");
    expect(bool(web.set) && bool(web.longlived) && !web.enabled);
    expect(eq(m.targetOverrides.at("wasm32-emscripten").namedRunners.at("web").front(), "emrun"));
}};

// mcpp#1090: a runner states the words that tell the artifact the name it was
// started under; they belong to the command and are replaced with it, and a
// word list that does not place the name is refused.
UTest a_runner_states_its_argv0_words{"PlatformManifest/ARunnerStatesItsArgv0Words", [] {
    auto m = parse(R"(
[package]
name = "app"
version = "0.1.0"

[target.x86_64-openkal]
runner = { cmd = ["okrun", "{}"], argv0 = ["--argv0={}"] }
)");
    for (auto const& w : m.schemaWarnings) expect(false) << "unexpected warning: " << w;
    expect(fatal(eq(m.platformOverrides.size(), 1u)));
    auto const& r = m.platformOverrides.front().fields.runner;
    expect(eq(r.argv0, (std::vector<std::string>{"--argv0={}"})));
    mp::Statement base;
    base.runner = r;
    mp::Statement replace;
    replace.runner.cmd = {"wine", "{}"};
    replace.runner.set = true;
    pf::merge(base, replace);
    expect(base.runner.argv0.empty()) << "argv0 outlived the command it belonged to";
    const auto e = parse_error(R"(
[package]
name = "app"
version = "0.1.0"

[target.x86_64-openkal]
runner = { cmd = ["okrun", "{}"], argv0 = ["--argv0"] }
)");
    expect(ne(e.find("must place the name with `{}`"), std::string::npos)) << e;
}};

// A runner states the package a machine has it from and the command that says which release an artifact needs; both
// belong to the command.
UTest a_runner_states_its_package_and_floor{"PlatformManifest/ARunnerStatesItsPackageAndFloor", [] {
    const auto stated = [](std::string_view keys) {
        return std::format("[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n[target.x86_64-openkal]\n"
                           "runner = {{ cmd = [\"okrun\", \"{{}}\"], {} }}\n", keys);
    };
    auto m = parse(stated(R"(package = "xim:okrun", floor = ["okld", "inspect", "{}"])"));
    for (auto const& w : m.schemaWarnings) expect(false) << "unexpected warning: " << w;
    mp::Statement base;
    base.runner = m.platformOverrides.front().fields.runner;
    expect(eq(base.runner.package, std::string("xim:okrun")));
    expect(eq(base.runner.floor, (std::vector<std::string>{"okld", "inspect", "{}"})));
    mp::Statement replace;
    replace.runner.cmd = {"wine", "{}"};
    replace.runner.set = true;
    pf::merge(base, replace);
    expect(base.runner.package.empty() && base.runner.floor.empty()) << "they outlived the command they belonged to";
    expect(ne(parse_error(stated(R"(package = "xim:okrun@0.9.0")")).find("must name the runner's package"), std::string::npos));
    expect(ne(parse_error(stated(R"(floor = ["okld", "inspect"])")).find("with the artifact as `{}`"), std::string::npos));
}};

UTest a_host_triple_takes_the_hosted_part_only{"PlatformMerge/AHostTripleTakesTheHostedPartOnly", [] {
    auto p = parse(kPlatform).platform;
    auto h = pf::hosted_view(p);
    expect(eq(h.toolchain.value, "llvm@23.1.3"));
    expect(h.layers.contains("c-abi"));
    expect(!h.layers.contains("c++-abi"));
    expect(!h.runner.set);
    expect(!h.link.driver.set);
    expect(h.build.empty());
    auto served = pf::serves(p, "board-platform", *mcpp::toolchain::triple::parse("x86_64-linux-gnu"));
    expect(fatal(bool(served)));
    expect(bool(*served));
    auto target = pf::serves(p, "board-platform", *mcpp::toolchain::triple::parse("x86_64-openkal"));
    expect(fatal(bool(target)));
    expect(!(*target));
    p.hosted = {};
    auto refused = pf::serves(p, "board-platform", *mcpp::toolchain::triple::parse("x86_64-linux-gnu"));
    expect(fatal(!refused));
    expect(ne(refused.error().find("[platform.hosted]"), std::string::npos));
}};

UTest cfg_tables_follow_the_target{"PlatformMerge/CfgTablesFollowTheTarget", [] {
    auto p = parse(kPlatform).platform;
    auto x = pf::evaluate_flags(p, matcher("x86_64-openkal"));
    auto a = pf::evaluate_flags(p, matcher("aarch64-openkal"));
    expect(eq(x.cxxflags, (std::vector<std::string>{"-fPIC"})));
    expect(eq(a.cxxflags, (std::vector<std::string>{"-fPIC", "-ffixed-x18"})));
}};

UTest cfg_platform_matches_the_name_or_the_package{"PlatformMerge/CfgPlatformMatchesTheNameOrThePackage", [] {
    expect(cfgpred::matches("cfg(platform = \"openkal\")",
                                 cfgpred::context_for("x86_64-openkal", "openkal-platform")));
    expect(cfgpred::matches("cfg(platform = \"openkal-platform\")",
                                 cfgpred::context_for("x86_64-openkal", "openkal-platform")));
    expect(!(cfgpred::matches("cfg(platform = \"openkal\")",
                                  cfgpred::context_for("x86_64-openkal"))));
    expect(gt(mcpp::manifest::cfg::specificity("cfg(os = \"openkal\")"), mcpp::manifest::cfg::specificity("cfg(platform = \"openkal\")")));
}};

// ── The link's templates ────────────────────────────────────────────────────

UTest name_patterns{"PlatformLink/NamePatterns", [] {
    auto e = pf::split_name_pattern("{name}.oke");
    expect(fatal(bool(e)));
    expect(eq(e->first, ""));
    expect(eq(e->second, ".oke"));
    auto s = pf::split_name_pattern("lib{name}.okso");
    expect(fatal(bool(s)));
    expect(eq(s->first, "lib"));
    expect(eq(s->second, ".okso"));
    expect(!pf::split_name_pattern("name.oke"));
    expect(!pf::split_name_pattern("{name}{name}"));
    expect(!pf::split_name_pattern("bin/{name}"));
}};

UTest seal_steps{"PlatformLink/SealSteps", [] {
    const std::vector<std::string> check{"okld", "check", "{}", "--with", "{needed}"};
    const std::vector<std::string> two{"a.okso", "b.okso"};
    expect(eq(pf::expand_step(check, "x.oke.tmp", two), (std::vector<std::string>{"okld", "check", "x.oke.tmp", "--with", "a.okso",
                                        "--with", "b.okso"})));
    expect(eq(pf::expand_step(check, "x.oke.tmp", {}), (std::vector<std::string>{"okld", "check", "x.oke.tmp"})));
    expect(eq(pf::expand_step({"sign", "--image={}", "{needed}"}, "x", two), (std::vector<std::string>{"sign", "--image=x", "a.okso", "b.okso"})));
}};

// ── The run (§10) ───────────────────────────────────────────────────────────

// A `same-arch` runner runs an artifact on a machine of its architecture:
// this one when they agree; the execution host, with that architecture's
// program, when one is named; refused otherwise. `--no-runner` and every
// other runner are this machine's.
UTest the_runner_reaches_the_artifacts_architecture{"PlatformRun/TheRunnerReachesTheArtifactsArchitecture", [] {
    using R = pf::RunnerReach;
    mp::Runner same;
    same.set = true;
    same.cmd = {"okrun", "{}"};
    same.host = "same-arch";
    mp::Runner any = same;
    any.host = "any";
    mp::Runner bare = same;
    bare.host.clear();
    mp::Runner none;
    struct Row { const mp::Runner* runner; const char* target; bool executionHost; bool noRunner; R want; };
    const Row rows[] = {
        { &same, "x86_64",  false, false, R::Here },
        { &same, "x86_64",  true,  false, R::Here },
        { &same, "aarch64", false, false, R::Refused },
        { &same, "aarch64", true,  false, R::TargetArchitecture },
        { &same, "aarch64", true,  true,  R::Here },
        { &same, "aarch64", false, true,  R::Here },
        { &any,  "aarch64", true,  false, R::Here },
        { &any,  "aarch64", false, false, R::Here },
        { &bare, "aarch64", true,  false, R::Here },
        { &none, "aarch64", true,  false, R::Here },
    };
    for (auto const& r : rows)
        expect(eq(pf::runner_reach(*r.runner, r.target, "x86_64", r.executionHost, r.noRunner), r.want))
            << r.runner->host << " " << r.target << " executionHost=" << r.executionHost
            << " noRunner=" << r.noRunner;
    // N23: an x86_64 Linux machine executes i686, and so does an x86_64 Windows machine (WOW64);
    // the execution table states both, so a same-arch runner is built for i686 and started here.
    // Elsewhere the table states nothing and it is refused.
    const std::string_view system = mcpp::toolchain::platform::name();
    const bool executesI686 = system == "linux" || system == "windows";
    expect(eq(pf::runner_reach(same, "i686", "x86_64", false, false),
              executesI686 ? R::TargetArchitecture : R::Refused));
    // mcpp#1085: only where the platform states the runner for `<system>-i686`. A runner stated
    // for other pairs only is refused here (built, not run), unless an execution host is named.
    mp::Runner stated = same;
    stated.hostsSet = true;
    stated.hosts = {std::format("{}-i686", system), "linux-x86_64"};
    mp::Runner elsewhere = same;
    elsewhere.hostsSet = true;
    elsewhere.hosts = {"freebsd-i686", "linux-x86_64", "windows-x86_64"};
    expect(eq(pf::runner_reach(stated, "i686", "x86_64", false, false),
              executesI686 ? R::TargetArchitecture : R::Refused));
    expect(eq(pf::runner_reach(elsewhere, "i686", "x86_64", false, false), R::Refused));
    expect(eq(pf::runner_reach(elsewhere, "i686", "x86_64", true, false), R::TargetArchitecture));
}};

UTest the_execution_table_states_measured_relations{"PlatformRun/TheExecutionTableStatesMeasuredRelations", [] {
    namespace tt = mcpp::toolchain::target;
    expect(tt::executes("linux-x86_64", "i686"));
    expect(tt::executes("linux-x86_64", "x86_64"));       // its own architecture
    expect(tt::executes("windows-x86_64", "i686"));       // WOW64
    expect(!tt::executes("linux-aarch64", "i686"));
    expect(!tt::executes("macos-aarch64", "x86_64"));     // not stated: not measured
    expect(!tt::execution_relations().empty());
}};

UTest the_system_table_states_which_systems_read_resources{"PlatformRun/TheSystemTableStatesWhichSystemsReadResources", [] {
    // N16: `[resources]` compile for the programs of a system whose loader reads them, a key of
    // the system table; a PE image another system loads (a UEFI application) has none.
    namespace tt = mcpp::toolchain::target;
    auto const* windows = tt::find_system("windows");
    expect(fatal(windows != nullptr));
    expect(windows->resources);
    auto const* linux_ = tt::find_system("linux");
    expect(fatal(linux_ != nullptr));
    expect(!linux_->resources);
    auto const* uefi = tt::find_system("uefi");
    expect(uefi == nullptr || !uefi->resources);
}};

UTest the_android_row_runs_in_the_emulator_on_request{"PlatformRun/TheAndroidRowRunsInTheEmulatorOnRequest", [] {
    // G7, R1: an x86_64 Android program runs through dirun and the API 34 image's profile, on a
    // machine of its architecture, one run at a time, once enabled. The aarch64 row states none:
    // the emulator package serves no aarch64 machine.
    namespace tt = mcpp::toolchain::target;
    using provider = decltype(tt::providers())::value_type;
    provider x86 = nullptr;
    provider arm = nullptr;
    for (auto const* p : tt::providers()) {
        if (p->name != "android-ndk") continue;
        for (auto sv : p->serves) {
            if (sv == "x86_64-linux-android") x86 = p;
            if (sv == "aarch64-linux-android") arm = p;
        }
    }
    expect(fatal(x86 != nullptr && arm != nullptr));
    expect(fatal(!x86->runner.empty()));
    expect(eq(x86->runner.front(), std::string_view("dirun")));
    expect(eq(x86->runnerHost, std::string_view("same-arch")));
    expect(!x86->runnerEnabled) << "a runner that boots an emulator is enabled by default";
    expect(x86->runnerExclusive) << "two runs would start two devices at one console port";
    expect(std::ranges::find(x86->runnerRequires, std::string_view("xim:android-system-image@34-default-x86_64"))
           != x86->runnerRequires.end());
    expect(arm->runner.empty()) << "the aarch64 row names a runner no machine can install";
}};

// ── The report ──────────────────────────────────────────────────────────────

UTest sources_and_json{"PlatformReport/SourcesAndJson", [] {
    pf::Resolved r;
    r.active = true;
    r.package = "mcpplibs.openkal-platform";
    r.version = "0.17.1";
    r.fields = parse(kPlatform).platform;
    r.selection.origin = { mp::Tier::BuiltIn, {}, 0, "the target table" };
    r.layers["c-abi"] = { "openkal-musl@0.22.3", mp::Tier::Platform };
    r.layers["c++-abi"] = { "acme-runtime@1.0.0", mp::Tier::Graph };
    expect(eq(r.display(), "openkal-platform 0.17.1"));
    expect(eq(r.identity(), "mcpplibs.openkal-platform@0.17.1"));
    auto rows = pf::report_rows(r);
    expect(fatal(!rows.empty()));
    bool graph = false;
    for (auto const& [k, v] : rows)
        if (k == "c++-abi") graph = v.find("(graph)") != std::string::npos;
    expect(bool(graph));
    auto json = pf::to_json(r);
    expect(ne(json.find("\"name\":\"mcpplibs.openkal-platform\""), std::string::npos));
    expect(ne(json.find("\"source\":\"built-in\""), std::string::npos));
    expect(ne(json.find("\"layers.c++-abi\""), std::string::npos));
    expect(eq(pf::to_json(pf::Resolved{}), "null"));
}};

// What a reference asks of its package is asked by the project generated from it: the features of a carrier's
// package were read and not written, so a program over the carrier was built without them.
UTest a_reference_is_written_as_the_entry_it_was_read_from{"PlatformManifest/AReferenceIsWrittenAsTheEntryItWasReadFrom", [] {
    auto entry = [](std::string_view package) {
        auto m = parse(std::format(R"(
[package]
name = "p"
version = "0.1.0"

[platform]
targets = ["x86_64-openkal"]
carrier = {{ package = {}, section = ".oke", main = "carrier/main.cpp" }}
)", package));
        return mp::dependency_entry(m.platform.carriers.at(0).package);
    };
    expect(eq(entry(R"("openkal-run@0.10.1")"), "[dependencies.mcpplibs]\nopenkal-run = { version = \"0.10.1\" }\n"));
    expect(eq(entry(R"({ name = "acme.run", version = "0.10.1", features = ["program", "sealed"], default-features = false })"),
              "[dependencies.acme]\nrun = { version = \"0.10.1\", features = [\"program\", \"sealed\"], default-features = false }\n"));
    expect(eq(entry(R"({ name = "openkal-run", git = "https://example.org/run", tag = "0.10.1", features = ["program"] })"),
              "[dependencies.mcpplibs]\nopenkal-run = { git = \"https://example.org/run\", tag = \"0.10.1\", features = [\"program\"] }\n"));
}};

// ── Runner hosts, carrier entries, descriptor keys (design 2026-10-29) ──────

UTest runner_hosts_carrier_entries_and_descriptor_keys_are_read{"PlatformManifest/RunnerHostsCarrierEntriesAndDescriptorKeysAreRead", [] {
    auto m = parse(R"(
[package]
name = "p"
version = "1.0.0"

[platform]
targets = ["x86_64-openkal"]
runner  = { cmd = ["okrun", "{}"], host = "same-arch", hosts = ["linux-x86_64", "macos-aarch64"] }
carrier = [
  { package = "openkal-run@0.1.3", section = ".oke", main = "carrier/main.cpp", hosts = ["linux-x86_64"] },
  { package = "openkal-run@0.1.3", section = ".oke", main = "carrier/main.cpp" },
  { package = "openkal-cosmo@0.1.0", section = ".oke", main = "carrier/ape.cpp", build = "ape" },
]
descriptor_keys = ["openkal", "linux"]
)");
    auto const& p = m.platform;
    expect(bool(p.runner.hostsSet));
    expect(eq(p.runner.hosts, (std::vector<std::string>{"linux-x86_64", "macos-aarch64"})));
    // The entry of a model this mcpp does not build is skipped, not refused.
    expect(fatal(eq(p.carriers.size(), 2u)));
    expect(eq(p.carriers[0].hosts, (std::vector<std::string>{"linux-x86_64"})));
    expect(eq(p.carriers[0].build, "row"));
    expect(eq(p.descriptorKeys.value, (std::vector<std::string>{"openkal", "linux"})));
    // The entry naming the pair serves it; another pair takes the open entry.
    expect(eq(mp::carrier_for(p, "linux-x86_64"), &p.carriers[0]));
    expect(eq(mp::carrier_for(p, "windows-x86_64"), &p.carriers[1]));
}};

UTest a_carrier_without_hosts_serves_every_pair_and_none_serves_nothing{"PlatformManifest/ACarrierWithoutHostsServesEveryPairAndNoneServesNothing", [] {
    auto m = parse(kPlatform);
    expect(eq(mp::carrier_for(m.platform, "macos-aarch64"), &m.platform.carriers.at(0)));
    mp::Statement none;
    expect(eq(mp::carrier_for(none, "linux-x86_64"), nullptr));
}};

// A host pair and a descriptor key are words: a platform's rows may name a
// system and read descriptor blocks of their own (SPEC-016 §7).
UTest host_pairs_and_descriptor_keys_are_words{"PlatformManifest/HostPairsAndDescriptorKeysAreWords", [] {
    const auto base = std::string(R"(
[package]
name = "p"
version = "1.0.0"
[platform]
targets = ["x86_64-openkal"]
)");
    expect(ne(parse_error(base + R"(runner = { cmd = ["okrun"], hosts = ["linux"] })" "\n"), ""));
    // A system a platform defines is a host's system as well (mcpp#911 G10).
    expect(eq(parse_error(base + R"(runner = { cmd = ["okrun"], hosts = ["freebsd-x86_64"] })" "\n"), ""));
    expect(ne(parse_error(base + R"(runner = { cmd = ["okrun"], hosts = ["Linux-x86_64"] })" "\n"), ""));
    expect(ne(parse_error(base + R"(descriptor_keys = ["mac os"])" "\n").find("macosx"), std::string::npos));
    expect(eq(parse_error(base + R"(descriptor_keys = ["freebsd", "linux"])" "\n"), ""));
    expect(ne(parse_error(base + R"(descriptor_keys = [])" "\n"), ""));
    expect(eq(parse_error(base + R"(descriptor_keys = ["openkal", "linux"])" "\n"), ""));
}};

UTest an_override_replaces_hosts_carriers_and_descriptor_keys{"PlatformMerge/AnOverrideReplacesHostsCarriersAndDescriptorKeys", [] {
    auto m = parse(kPlatform);
    mp::Statement over;
    over.runner.hosts = {"windows-x86_64"};
    over.runner.hostsSet = true;
    over.descriptorKeys = mp::Words{{"openkal"}, {}, true};
    mp::Carrier c;
    c.section = ".x";
    c.set = true;
    over.carriers = {c};
    auto merged = m.platform;
    pf::merge(merged, over);
    expect(eq(merged.runner.hosts, (std::vector<std::string>{"windows-x86_64"})));
    expect(eq(merged.runner.cmd, m.platform.runner.cmd));
    expect(fatal(eq(merged.carriers.size(), 1u)));
    expect(eq(merged.carriers[0].section, ".x"));
    expect(eq(merged.descriptorKeys.value, (std::vector<std::string>{"openkal"})));
}};

// D20 (design 2026-11-07 §4.10): the target table's default is one release; a
// failed build names a newer one in the index with the line to write, and says
// nothing when the project, the configuration or the command line chose.
UTest a_newer_release_is_named_only_for_the_default{"PlatformDefault/ANewerReleaseIsNamedOnlyForTheDefault", [] {
    namespace mp = mcpp::manifest::platform;
    mp::Origin builtIn{}; builtIn.tier = mp::Tier::BuiltIn;
    auto tip = mcpp::platform::newer_release_tip(builtIn, "openkal-platform", "0.24.3", "0.24.4", "2026.11.7.2");
    expect(fatal(tip.has_value()));
    if (auto&& failed = expect(ne(tip->find("openkal-platform 0.24.3, mcpp 2026.11.7.2's default"), std::string::npos)); !failed) failed << *tip;
    if (auto&& failed = expect(ne(tip->find("platform = \"openkal-platform@0.24.4\""), std::string::npos)); !failed) failed << *tip;
    for (auto tier : {mp::Tier::Manifest, mp::Tier::Config, mp::Tier::Env, mp::Tier::Flag}) {
        mp::Origin chosen{}; chosen.tier = tier;
        expect(!mcpp::platform::newer_release_tip(chosen, "openkal-platform", "0.24.3", "0.24.4", "x"));
    }
    expect(!mcpp::platform::newer_release_tip(builtIn, "openkal-platform", "0.24.3", "0.24.3", "x"));
    expect(!mcpp::platform::newer_release_tip(builtIn, "openkal-platform", "0.24.3", "", "x"));
}};

// THE STRING FORM OF A REPOSITORY (SPEC-016 §8): `git+<url>` with at most one of
// tag, rev, branch after `#`; none is the remote's default branch.
UTest a_repository_reference_has_a_string_form{"PlatformManifest/ARepositoryReferenceHasAStringForm", [] {
    auto tagged = mp::parse_ref_text("git+https://example.org/acme/toy-platform.git#tag=v1");
    expect(fatal(tagged.has_value()));
    expect(eq(tagged->spec.git, "https://example.org/acme/toy-platform.git"));
    expect(eq(tagged->spec.gitRefKind, "tag"));
    expect(eq(tagged->spec.gitRev, "v1"));
    auto deflt = mp::parse_ref_text("git+git@example.org:acme/toy.git");
    expect(fatal(deflt.has_value()));
    expect(eq(deflt->spec.gitRefKind, "branch"));
    expect(deflt->spec.gitRev.empty());
    expect(!mp::parse_ref_text("git+https://example.org/x.git#sha=1").has_value());
    expect(!mp::parse_ref_text("git+").has_value());
    // The directory form a provider of a path platform names its package by.
    auto dir = mp::parse_ref_text("path:/srv/raw-platform");
    expect(fatal(dir.has_value()));
    expect(eq(dir->spec.path, "/srv/raw-platform"));
    expect(dir->payload.empty());
    expect(!mp::parse_ref_text("path:").has_value());
}};

// A PLATFORM'S STATEMENT IS CHECKED AGAINST THE ROWS AS IT IS READ (SPEC-016 §5):
// a definition of a built-in row and a row defined twice are errors; a provider
// that serves no row and a tie of priorities are warnings; the served
// identities are ordered by identity, then priority, then provider.
UTest a_platform_statement_is_checked_against_the_rows{"PlatformManifest/AStatementIsCheckedAgainstTheRows", [] {
    constexpr std::string_view kHead = R"(
[package]
name = "toy-platform"
version = "0.1.0"

[platform]
toolchain = "llvm@23.1.3"
)";
    auto redefined = parse_error(std::string(kHead) + R"(
[[platform.define]]
triple = "x86_64-linux-gnu"

[[platform.provider]]
serves = ["x86_64-linux-gnu"]
)");
    if (auto&& failed = expect(ne(redefined.find("'x86_64-linux-gnu' is a built-in row"), std::string::npos)); !failed)
        failed << redefined;
    auto twice = parse_error(std::string(kHead) + R"(
[[platform.define]]
triple = "x86_64-toy"

[[platform.define]]
triple = "x86_64-toy"

[[platform.provider]]
serves = ["x86_64-toy"]
)");
    if (auto&& failed = expect(ne(twice.find("'x86_64-toy' is defined twice"), std::string::npos)); !failed)
        failed << twice;

    auto m = parse(std::string(kHead) + R"(
[[platform.define]]
triple = "x86_64-toy"

[[platform.provider]]
serves = ["x86_64-toy"]

[[platform.provider]]
name   = "second"
serves = ["*-toy"]

[[platform.provider]]
name   = "nothing"
serves = ["riscv64-nosuch"]
)");
    auto has = [&](std::string_view s) {
        return std::ranges::any_of(m.schemaWarnings, [&](auto const& w) { return w.find(s) != std::string::npos; });
    };
    expect(has("'nothing' serves no row"));
    expect(has("'x86_64-toy' is served by 'second' and 'toy' at priority 100"));
    auto served = mp::served_identities(m.platform, "toy");
    expect(fatal(eq(served.size(), std::size_t{2})));
    expect(eq(served[0].identity, "x86_64-toy"));
    expect(eq(served[0].provider, "second"));
    expect(eq(served[1].provider, "toy"));
}};

// A planned row is served by a platform whose statement lists it with a
// toolchain (2026.11.14.1): `[platform] targets` with its `toolchain`, or a
// provider that names one. A row it lists nowhere, or lists with no toolchain,
// is not served.
UTest a_planned_row_is_served_by_a_statement_with_a_toolchain{"PlatformManifest/APlannedRowIsServedByAStatementWithAToolchain", [] {
    auto with = parse(R"(
[package]
name = "toy-platform"
version = "0.1.0"

[platform]
targets   = ["x86_64-openkal", "i686-openkal"]
toolchain = "llvm@23.1.3"
)");
    expect(mp::serves_with_toolchain(with.platform, "toy-platform", "i686-openkal"));
    expect(!mp::serves_with_toolchain(with.platform, "toy-platform", "riscv64-linux-musl"));

    auto without = parse(R"(
[package]
name = "toy-platform"
version = "0.1.0"

[platform]
targets = ["i686-openkal"]
)");
    expect(!mp::serves_with_toolchain(without.platform, "toy-platform", "i686-openkal"));
}};

// A provider states the link and the runner of the identities it serves, over
// either base: one platform states rows whose conventions differ (2026.11.13.1).
UTest a_provider_states_its_link_and_runner{"PlatformMerge/AProviderStatesItsLinkAndRunner", [] {
    auto m = parse(R"(
[package]
name = "toy-platform"
version = "0.1.0"

[platform]
targets   = ["x86_64-toy"]
toolchain = "llvm@23.1.3"
runner    = ["toyrun", "{}"]

[platform.build]
cflags = ["-fPIC"]

[platform.link]
driver = "lld"
flags  = ["-shared"]
exe    = "{name}.toy"
seal   = [["toyseal", "{}"]]

[[platform.define]]
triple = "x86_64-toy"

[[platform.define]]
triple        = "x86_64-fw"
object-format = "pe"
exe-suffix    = ".efi"

[[platform.provider]]
serves = ["x86_64-fw"]
base   = "none"
hosted = true
link   = { driver = "lld", flags = ["--subsystem", "efi_application"], exe = "{name}.efi", seal = [] }
runner = { cmd = ["fwrun", "{}"] }
)");
    auto fw = pf::provider_view(m.platform, "x86_64-fw");
    expect(eq(fw.link.flags.value, std::vector<std::string>{"--subsystem", "efi_application"}));
    expect(eq(fw.link.exe.value, "{name}.efi"));
    expect(fw.link.sealSet && fw.link.seal.empty()) << "the provider's empty seal replaces the platform's";
    expect(eq(fw.runner.cmd, std::vector<std::string>{"fwrun", "{}"}));
    expect(fw.build.cflags.empty()) << "base none takes none of the platform's compile";
    auto toy = pf::provider_view(m.platform, "x86_64-toy");
    expect(eq(toy.runner.cmd, std::vector<std::string>{"toyrun", "{}"}));
    expect(eq(toy.link.flags.value, std::vector<std::string>{"-shared"}));
}};

// The platform's tools a view carries (2026.11.13.1): a provider with `base =
// "none"` carries those its own conventions name; the platform's own rows carry
// every tool but those only such a provider names.
UTest a_row_carries_the_tools_its_conventions_name{"PlatformMerge/ARowCarriesTheToolsItsConventionsName", [] {
    auto m = parse(R"(
[package]
name = "toy-platform"
version = "0.1.0"

[platform]
targets   = ["x86_64-toy"]
toolchain = "llvm@23.1.3"
runner    = ["toyrun", "{}"]

[platform.tools]
toyseal = "toy-tools@1.0.0"
toyrun  = "toy-tools@1.0.0"
toyprof = "toy-tools@1.0.0"
dosseal = "dos-tools@1.0.0"

[platform.link]
driver = "lld"
seal   = [["toyseal", "{}"]]

[[platform.define]]
triple = "x86_64-toy"

[[platform.define]]
triple = "i686-dos"

[[platform.define]]
triple = "x86_64-fw"

[[platform.provider]]
serves = ["i686-dos"]
base   = "none"
link   = { driver = "lld", seal = [["dosseal", "{}"]] }
runner = { cmd = ["dosrun", "{}"] }

[[platform.provider]]
serves = ["x86_64-fw"]
base   = "none"
link   = { driver = "lld", seal = [] }
)");
    auto names = [](const mcpp::manifest::platform::Statement& s) {
        std::vector<std::string> out;
        for (auto const& [k, _] : s.tools) out.push_back(k);
        return out;
    };
    auto dos = pf::provider_view(m.platform, "i686-dos");
    expect(eq(names(dos), std::vector<std::string>{"dosseal"})) << "its seal's program, and no other";
    auto fw = pf::provider_view(m.platform, "x86_64-fw");
    expect(fw.tools.empty()) << "a provider whose conventions run no tool carries none";
    auto toy = pf::provider_view(m.platform, "x86_64-toy");
    expect(eq(names(toy), std::vector<std::string>{"toyprof", "toyrun", "toyseal"}))
        << "the platform's rows keep every tool but another row's seal";
    // What a build of each row reads (2026.11.13.1): a row of the platform's own
    // conventions is a view too, not the whole statement.
    expect(eq(names(pf::view_of(m.platform, "x86_64-toy", false)),
              std::vector<std::string>{"toyprof", "toyrun", "toyseal"}))
        << "a build of the platform's own row provisions no other row's tool";
    expect(eq(names(pf::view_of(m.platform, "i686-dos", false)), std::vector<std::string>{"dosseal"}));
}};

// A PLATFORM STATES A TOOLCHAIN PAYLOAD (SPEC-016 §5, 2026.12.20.1): the keys of
// the engine's own `[[toolchain.payload]]` table, read into the statement. A key
// of no payload is warned of; one that names no package, no family of the three,
// no target or no frontend is refused, naming the key.
UTest a_payload_is_read{"PlatformManifest/APayloadIsRead", [] {
    constexpr std::string_view kHead = R"(
[package]
name = "toy-gcc-platform"
version = "0.1.0"

[platform]
toolchain = "gcc@17.0.0-2026.12.19"

[[platform.provider]]
serves = ["aarch64-windows-gnu"]
pairs  = ["gcc"]
)";
    auto m = parse(std::string(kHead) + R"(
[[platform.payload]]
name       = "toy-mingw-gcc"
aliases    = ["toy-gcc"]
family     = "gcc"
serves     = ["aarch64-windows-gnu"]
hosts      = ["linux-aarch64"]
frontends  = ["aarch64-w64-mingw32-g++"]
builds-for = "aarch64-windows-gnu"
later      = 1
)");
    expect(fatal(bool(m.platformDeclared)));
    expect(fatal(eq(m.platform.payloads.size(), 1u)));
    auto const& p = m.platform.payloads[0];
    expect(eq(p.name, "toy-mingw-gcc"));
    expect(eq(p.aliases, std::vector<std::string>{"toy-gcc"}));
    expect(eq(p.family, "gcc"));
    expect(eq(p.serves, std::vector<std::string>{"aarch64-windows-gnu"}));
    expect(eq(p.hosts, std::vector<std::string>{"linux-aarch64"}));
    expect(eq(p.frontends, std::vector<std::string>{"aarch64-w64-mingw32-g++"}));
    expect(eq(p.buildsFor, "aarch64-windows-gnu"));
    expect(p.familyVersion);
    std::string all;
    for (auto const& w : m.schemaWarnings) all += w + "\n";
    if (auto&& failed = expect(ne(all.find("'later' is not a key of a payload"), std::string::npos)); !failed)
        failed << all;

    struct Row { std::string_view body; std::string_view says; };
    const Row rows[] = {
        { "family = \"gcc\"\nserves = [\"x\"]\nfrontends = [\"g++\"]\n", "names no package" },
        { "name = \"p\"\nfamily = \"cc\"\nserves = [\"x\"]\nfrontends = [\"g++\"]\n", "family is gcc, llvm or msvc" },
        { "name = \"p\"\nfamily = \"gcc\"\nfrontends = [\"g++\"]\n", "serves nothing" },
        { "name = \"p\"\nfamily = \"gcc\"\nserves = [\"x\"]\n", "names no frontend" },
        { "name = \"p\"\nfamily = \"gcc\"\nserves = [\"x\"]\nfrontends = [\"g++\"]\nfamily-version = \"no\"\n",
          "family-version must be true or false" },
    };
    for (auto const& r : rows) {
        auto e = parse_error(std::string(kHead) + "\n[[platform.payload]]\n" + std::string(r.body));
        if (auto&& failed = expect(ne(e.find(r.says), std::string::npos)); !failed) failed << r.says << "\n=> " << e;
    }
}};

// A PLATFORM'S PAYLOAD IS READ BEFORE THE ENGINE'S TABLE (SPEC-016 §5): the
// platform is the package's tier, above the engine's data, and the table ends
// in entries that serve every identity. A request the platform's entry does not
// serve is answered by the table as before; a request naming the entry, or its
// alias, is the family for its target; an installed package of its name is read
// back as it. A row of its own keeps the definition from reaching other cases.
UTest a_platforms_payload_is_read_before_the_table{"PlatformMerge/APlatformsPayloadIsReadBeforeTheTable", [] {
    namespace tg = mcpp::toolchain::target;
    namespace pl = mcpp::toolchain::payloads;
    const pl::Host linuxArm{ "linux", "aarch64", "" };
    auto woa = mcpp::toolchain::triple::parse("aarch64-windows-gnu");
    expect(fatal(woa.has_value()));
    const auto before = pl::choose("gcc", "", *woa, linuxArm);
    expect(fatal(before.has_value()));

    tg::DefinitionSet set;
    set.source = "test:a-platforms-payload";
    tg::Row r{};
    r.triple = set.keep("aarch64-toypayload");
    r.arch = set.keep("aarch64");
    r.os = set.keep("toypayload");
    r.objectFormat = set.keep("elf");
    r.execution = set.keep("toypayload");
    r.defined = true;
    set.rows.push_back(r);
    set.payloads.push_back({ .name = set.keep("toy-payload-gcc"), .aliases = set.keep(std::vector<std::string>{"toy-gcc"}),
                             .family = set.keep("gcc"), .serves = set.keep(std::vector<std::string>{"aarch64-toypayload"}),
                             .hosts = set.keep(std::vector<std::string>{"linux-aarch64"}),
                             .frontends = set.keep(std::vector<std::string>{"aarch64-toypayload-g++"}),
                             .buildsFor = set.keep("aarch64-toypayload") });
    tg::define(std::move(set));

    auto toy = mcpp::toolchain::triple::parse("aarch64-toypayload");
    expect(fatal(toy.has_value()));
    auto chosen = pl::choose("gcc", "", *toy, linuxArm);
    expect(fatal(chosen.has_value()));
    expect(eq(chosen->name, "toy-payload-gcc")) << "before the table's entry that serves every identity";
    expect(eq(chosen->frontends, std::vector<std::string>{"aarch64-toypayload-g++"}));
    // Not on a host the entry does not name: the table answers.
    auto elsewhere = pl::choose("gcc", "", *toy, pl::Host{ "linux", "x86_64", "" });
    expect(fatal(elsewhere.has_value()));
    expect(ne(elsewhere->name, "toy-payload-gcc"));
    // A request the entry does not serve is answered as before.
    auto again = pl::choose("gcc", "", *woa, linuxArm);
    expect(fatal(again.has_value()));
    expect(eq(again->name, before->name));
    for (std::string_view n : { "toy-payload-gcc", "toy-gcc" }) {
        auto id = pl::named(n, linuxArm);
        expect(fatal(id.has_value())) << n;
        expect(eq(id->family, "gcc"));
        expect(eq(id->target.str(), "aarch64-toypayload"));
    }
    auto installed = pl::identify("toy-payload-gcc", linuxArm);
    expect(fatal(installed.has_value()));
    expect(eq(installed->target.str(), "aarch64-toypayload"));
}};
