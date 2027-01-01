// mcpp.build.execute — drives a prepared BuildContext: ninja execution,
// build cache + fast-path rebuilds, and the run/test/clean pipelines.
// Bodies moved verbatim from the CLI layer. Zero behavior change.

export module mcpp.build.execute;

import std;
import mcpplibs.mwrap.libc;
import mcpp.build.advice;
import mcpp.build.build_program;   // #359 glob inputs the mtime sweep cannot see
import mcpp.build.compile_commands; // C1: the fast path restores a deleted root CDB
import mcpp.build.prepare;
import mcpp.pack;                  // #622 A10: mcpp::pack::Options / Format
import mcpp.pack.pipeline;         // #622 A10: build_and_pack, for `run --format`
import mcpp.pack.compress;         // the test archive's tar (SPEC-015 §4)
import mcpp.pack.distribution;     // its writer and reader
import mcpp.build.test_targets;
import mcpp.build.test_protocol;   // the runner's side of the test protocol (docs/08 "Cases")
import mcpp.build.test_fixture;    // the run fixtures it serves (SPEC-017 P11)
import mcpp.build.test_impact;     // the tests a change affects (docs/08)
import mcpp.build.test_schedule;   // the order, division and shards of a run (docs/08)
import mcpp.build.test_select;     // the patterns that select tests (SPEC-017 P4.4)
import mcpp.diag;
import mcpp.build.plan;
import mcpp.toolchain.triple;
import mcpp.build.source_digest;   // named_sources, named_header_directories
import mcpp.build.refusal;         // a set member its platform does not serve; the circle of a joint plan
import mcpp.libs.path_identity;
import mcpp.freestanding.runner;
import mcpp.platform;
import nlohmann.json;   // the plan event's platform objects
import mcpp.libs.json_fields;      // the --message-format json records' strings
import mcpp.build.runner_lookup;    // #544: where the runner's program is
import mcpp.home;                   // config.toml, for the machine's default toolchain
import mcpp.libs.toml;
import mcpp.toolchain.registry;     // a payload's own runner (PayloadDescriptor::runner)
import mcpp.build.directives;      // the device-slot table: run / flash / monitor / debug
import mcpp.freestanding.linkline;
import mcpp.build.graph_shape;    // #407: which mode wrote this build.ninja
import mcpp.build.backend;
import mcpp.build.ninja;
import mcpp.buildopt.keep;
import mcpp.build.dirlock;     // the build directory's lock (mcpp#839)
import mcpp.build.graph_engine; // the engine a graph names (2026-11-12 §17)
import mcpp.build.stopped;      // a machine that stopped during a build (mcpp#1132)
import mcpplibs.os.process;      // the identity of this invocation (its protocol directory)
import mcpplibs.os.fs;           // the budget's slot locks (SPEC-017 O11)
import mcpplibs.os.machine;      // the machine a run records (SPEC-017 P12.4)
import mcpp.build.record;        // the run's builds (SPEC-017 B4 `builds.ndjson`)
import mcpp.build.products;    // the products of a build, placed (design 2026-12-28 §2.4)
import mcpp.build.reproducibility;
import mcpp.build.target_layout;
import mcpp.build.result;      // the result record and the event stream (design 2026-10-26 §5)
import mcpp.wire;              // the mcpp.launch envelope
import mcpp.build.cxx_runtime; // the island, verified after the link (design 2026-10-26 §6.3)
import mcpp.build.flags;       // profile_descriptor — one answer for the level (#694)
import mcpp.build.runtime_validation;
import mcpp.bmi_cache;
import mcpp.bmi_cache.maintenance;  // dir_size + human_bytes, for `clean --stale`
import mcpp.manifest;
import mcpp.config;               // a project's path index, which the fast path sweeps
import mcpp.source_kind;
import mcpp.modgraph.scanner;
import mcpp.toolchain.post_install;
import mcpp.toolchain.stdmod;
import mcpp.version;               // MCPP_VERSION — the engine a build record names
import mcpp.provider;
import mcpp.provider.select;
import mcpp.provider.roots;
import mcpp.runtime.binding;
import mcpp.log;
import mcpplibs.os.platform;
import mcpp.toolchain.platform;
import mcpp.invocation;
import mcpp.effects;
import mcpp.runtime.launch_env;
import mcpp.run;
import mcpp.home.files;
import mcpp.build.schedule.policy;   // resolve_jobs — one answer to "how many at once"
import mcpp.build.schedule.detach_codegen;
import mcpp.fetcher.progress;
import mcpp.project;
import mcpp.ui;
import mcpplibs.cliui;
import mcpp.ui.terminal;   // a streamed launch envelope is the protocol stream's last line
import mcpp.toolchain.msvc_coroutines;
import mcpp.build.progress;
import mcpp.build.graph_run;
import mcpp.libs.contents;
import mcpp.libs.copy;

namespace libc = mcpplibs::mwrap::libc::macros;

// THE TEST ARCHIVE — tests built once and run elsewhere (SPEC-015 §4).
//
// `mcpp test --no-run --archive <file>` builds the tests of every leg and
// writes them as one archive; `mcpp test --archive <file>`, in a checkout of
// the same project on another machine, runs the tests that machine reaches
// without building anything. An ok image is the same bytes on every system
// (openkal), and a native cross build is the same bytes as a build on the
// target's own system, so a CI that builds once on one machine and runs on the
// others measures the bytes it ships rather than a rebuild of them.
//
// THE ARCHIVE is the engine's own tar (written by the packer's writer, the same
// bytes on every host), with one top-level directory holding:
//
//   mcpp-tests.json                       what follows, and how to run it
//   legs/<triple>/tests/<test>/<program>  each test program, and beside it the
//                                         files it loads from its own directory
//                                         (the runtime files `mcpp run` hands a
//                                         runner: shared libraries, deployed
//                                         files)
//   legs/<triple>/programs/<program>      the package's own programs, which a
//                                         test finds as MCPP_BIN_<NAME> (L5)
//
// `mcpp-tests.json` (schema 1, or 2 with `named_programs`): `package`, `cwd` (the directory the tests run
// in, relative to the project root: the package's own), and `legs`, each with
// its `triple`, `programs` (environment name to path) and `tests` (`name`,
// `program`, the `files` beside it, the test `protocol` it implements, 0 for
// none, as the build decided it, and `own_files`, the files that are its own:
// an archive is run by the same runner as a build's tests). Paths are relative to the archive's directory and use `/`.
export namespace mcpp::build::test_archive {

// Schema 2 is an archive whose legs name programs it does not carry
// (`named_programs`, `--no-programs`): an mcpp that reads only schema 1 refuses
// it, rather than running its tests without the programs they test. Every
// other archive is written as schema 1, and both are read.
inline constexpr int kSchema = 1;
inline constexpr int kSchemaNamed = 2;
inline constexpr std::string_view kManifestName = "mcpp-tests.json";

struct Test {
    std::string              name;
    std::string              program;   // relative to the archive's directory
    std::vector<std::string> files;     // beside it, relative to the archive's directory
    int                      protocol = 0;
    int                      ownFiles = 1;  // the files that are the test's own
    std::string              partRoot;      // the directory its parts are named below, as built
};

struct Leg {
    std::string                                      triple;
    std::vector<std::pair<std::string, std::string>> programs;   // MCPP_BIN_<NAME> -> path
    // The package's programs the archive does not carry (`--no-programs`):
    // their MCPP_BIN_<NAME>, which the environment of the run names.
    std::vector<std::string>                         named;
    std::vector<Test>                                tests;
};

struct Manifest {
    std::string      package;
    std::string      cwd;     // relative to the project root; "" is the root
    std::vector<Leg> legs;
};

// A file the archive carries: where it is now, and where it goes.
struct Copy {
    std::filesystem::path source;
    std::string           dest;   // relative to the archive's directory
};

// Where each test of a leg goes, and the program a test finds.
std::string test_dest(std::string_view triple, std::string_view test, std::string_view file);
std::string program_dest(std::string_view triple, std::string_view file);

// Copies `copies` into a fresh tree under `stage`, writes the manifest beside
// them and the tree as `archive`: a tar compressed as its name states
// (`.tar.gz`/`.tgz`, `.tar.zst`, `.tar.xz`, `.tar`); another name is refused.
std::expected<void, std::string> write(const Manifest& m, const std::vector<Copy>& copies,
                                       const std::filesystem::path& stage,
                                       const std::filesystem::path& archive);

struct Opened {
    std::filesystem::path root;   // the archive's directory, extracted
    Manifest              manifest;
};

// Extracts `archive` into `into` (new or emptied) and reads its manifest.
std::expected<Opened, std::string> open(const std::filesystem::path& archive,
                                        const std::filesystem::path& into);

} // namespace mcpp::build::test_archive

// ── implementation ──────────────────────────────────────────────────────────

namespace mcpp::build::test_archive {

namespace fs = std::filesystem;

std::string test_dest(std::string_view triple, std::string_view test, std::string_view file) {
    return std::format("legs/{}/tests/{}/{}", triple, test, file);
}

std::string program_dest(std::string_view triple, std::string_view file) {
    return std::format("legs/{}/programs/{}", triple, file);
}

namespace {

nlohmann::json to_json(const Manifest& m) {
    nlohmann::json legs = nlohmann::json::array();
    for (auto const& l : m.legs) {
        nlohmann::json programs = nlohmann::json::object();
        for (auto const& [env, path] : l.programs) programs[env] = path;
        nlohmann::json tests = nlohmann::json::array();
        for (auto const& t : l.tests)
            tests.push_back({{"name", t.name}, {"program", t.program}, {"files", t.files},
                             {"protocol", t.protocol}, {"own_files", t.ownFiles},
                             {"part_root", t.partRoot}});
        nlohmann::json leg = {{"triple", l.triple}, {"programs", std::move(programs)},
                              {"tests", std::move(tests)}};
        if (!l.named.empty()) leg["named_programs"] = l.named;
        legs.push_back(std::move(leg));
    }
    const bool named = std::ranges::any_of(m.legs, [](auto const& l) { return !l.named.empty(); });
    return {{"schema", named ? kSchemaNamed : kSchema}, {"mcpp", std::string(mcpp::MCPP_VERSION)},
            {"package", m.package}, {"cwd", m.cwd}, {"legs", std::move(legs)}};
}

std::expected<Manifest, std::string> from_json(const nlohmann::json& d) {
    const int schema = d.is_object() ? d.value("schema", 0) : 0;
    if (schema != kSchema && schema != kSchemaNamed)
        return std::unexpected(std::format("{} is not a schema-{} or schema-{} test archive manifest",
                                           kManifestName, kSchema, kSchemaNamed));
    Manifest m;
    m.package = d.value("package", "");
    m.cwd = d.value("cwd", "");
    if (!d.contains("legs") || !d["legs"].is_array())
        return std::unexpected(std::format("{} names no legs", kManifestName));
    for (auto const& jl : d["legs"]) {
        Leg l;
        l.triple = jl.value("triple", "");
        if (jl.contains("programs") && jl["programs"].is_object())
            for (auto it = jl["programs"].begin(); it != jl["programs"].end(); ++it)
                l.programs.emplace_back(it.key(), it.value().get<std::string>());
        if (jl.contains("named_programs") && jl["named_programs"].is_array())
            for (auto const& n : jl["named_programs"]) l.named.push_back(n.get<std::string>());
        if (jl.contains("tests") && jl["tests"].is_array())
            for (auto const& jt : jl["tests"]) {
                Test t{jt.value("name", ""), jt.value("program", ""), {}, jt.value("protocol", 0),
                       jt.value("own_files", 1), jt.value("part_root", std::string{})};
                if (jt.contains("files") && jt["files"].is_array())
                    for (auto const& f : jt["files"]) t.files.push_back(f.get<std::string>());
                l.tests.push_back(std::move(t));
            }
        m.legs.push_back(std::move(l));
    }
    return m;
}

// A destination stays inside the archive's directory.
bool contained(std::string_view dest) {
    if (dest.empty() || dest.front() == '/' || dest.find(':') != std::string_view::npos) return false;
    for (auto const& part : fs::path(dest)) if (part == "..") return false;
    return true;
}

} // namespace

std::expected<void, std::string> write(const Manifest& m, const std::vector<Copy>& copies,
                                       const fs::path& stage, const fs::path& archive) {
    std::error_code ec;
    fs::remove_all(stage, ec);
    // The compression is the one the name states, as reading it takes it.
    auto stem = archive.filename().string();
    const auto algorithm = mcpp::pack::compress::tar_algorithm(stem);
    if (!algorithm)
        return std::unexpected(std::format("'{}' names no tar archive (.tar, .tar.gz, .tgz, .tar.zst, "
                                           ".tar.xz)", stem));
    for (std::string_view ext : {".tgz", ".tar.gz", ".tar.zst", ".tar.xz", ".tar"})
        if (stem.ends_with(ext)) { stem.resize(stem.size() - ext.size()); break; }
    if (stem.empty()) stem = "mcpp-tests";
    const auto root = stage / stem;
    fs::create_directories(root, ec);
    if (ec) return std::unexpected(std::format("cannot create {}: {}", root.string(), ec.message()));
    for (auto const& c : copies) {
        if (!contained(c.dest))
            return std::unexpected(std::format("'{}' leaves the test archive", c.dest));
        const auto to = root / c.dest;
        fs::create_directories(to.parent_path(), ec);
        ec = mcpp::libs::copy::file(c.source, to);
        if (ec) return std::unexpected(std::format("cannot copy {} into the test archive: {}",
                                                   c.source.string(), ec.message()));
    }
    {
        std::ofstream out(root / std::string(kManifestName), std::ios::binary | std::ios::trunc);
        out << mcpp::wire::text(to_json(m), 2) << '\n';
        if (!out) return std::unexpected(std::format("cannot write {}", kManifestName));
    }
    if (archive.has_parent_path()) fs::create_directories(archive.parent_path(), ec);
    mcpp::pack::compress::Choice choice;
    choice.algorithm = *algorithm;
    return mcpp::pack::distribution::write_tar(root, archive, choice);
}

std::expected<Opened, std::string> open(const fs::path& archive, const fs::path& into) {
    std::error_code ec;
    if (!fs::is_regular_file(archive, ec))
        return std::unexpected(std::format("no test archive at {}", archive.string()));
    fs::remove_all(into, ec);
    fs::create_directories(into, ec);
    auto root = mcpp::pack::distribution::unpack(archive, into, mcpp::pack::distribution::Names::here);
    if (!root) return std::unexpected(root.error());
    std::ifstream in(*root / std::string(kManifestName), std::ios::binary);
    auto doc = nlohmann::json::parse(in, nullptr, false);
    if (doc.is_discarded())
        return std::unexpected(std::format("{} has no readable {}", archive.string(), kManifestName));
    auto m = from_json(doc);
    if (!m) return std::unexpected(m.error());
    for (auto const& l : m->legs)
        for (auto const& t : l.tests)
            if (!contained(t.program))
                return std::unexpected(std::format("'{}' leaves the test archive", t.program));
    return Opened{*root, std::move(*m)};
}

} // namespace mcpp::build::test_archive

namespace mcpp::build {

// ─── The exit status of a run ────────────────────────────────────────
//
// `mcpp run` REPORTS THE PROGRAM'S OWN EXIT STATUS, AND NOTHING BELOW 125
// BELONGS TO mcpp.
//
// It used to fold every non-zero status to 1, so that 2 could mean "could not
// start" as distinct from "ran and failed". The distinction was worth keeping;
// the price was not. Measured before the change: a program whose `main` returns
// 3 made `mcpp run` exit 1, and a bare-metal image that qemu reported as 3
// arrived as 1 as well. A command that cannot report a status is one nobody can
// use in a script, and this ecosystem tells people that running on a device is
// like running hosted.
//
// The band is the one `env`, `timeout` and `nice` already use and that shells
// document, so 126 and 127 arrive with their usual meanings rather than as
// numbers this project allocated:
//
//   127  the program was not found
//   126  it was found and could not be executed (permission, wrong format)
//   125  the launcher itself failed for some other reason
//
// A program that legitimately exits 125-127 is indistinguishable from these,
// which is the residual cost and the reason the message on stderr is not
// optional: a launcher failure always prints why, a program's own status never
// does.
int launcher_status(int spawnErrno) {
    using enum std::errc;
    switch (static_cast<std::errc>(spawnErrno)) {
        case no_such_file_or_directory:
        case no_such_process:          return 127;
        case permission_denied:
        case operation_not_permitted:
        case executable_format_error:
        case is_a_directory:           return 126;
        default:                       return 125;
    }
}

// THE STATUS OF A `run` WHOSE PLANNING OR BUILD FAILED (output streams plan
// 2026-10-01, D7, R2).
//
// It used to be the build's own status, 1 or 2, and a program that returns 1
// reads the same: a script that runs `mcpp run -q` could not tell a compile
// error from a program that failed. 101 is the status Cargo gives a failed
// `cargo run` build, and an established convention. It is also rare among the
// statuses programs return themselves, which is what makes it tell the two
// apart; it does not collide with the launcher's band above. Only `run` uses
// it: `build`, `test` and `pack` keep their statuses, and so does a program's
// own, which passes through unchanged.
//
// With a runner (`--runner`, `[target.<triple>].runner`) the status that passes
// through is the runner's, and a runner that itself returns 101 reads as a
// failed build. That is accepted, as in Cargo, and documented.
constexpr int kRunBuildFailed = 101;

// ─── P0: build cache for fast-path rebuilds ─────────────────────────

constexpr std::string_view kBuildCacheFile = "target/.build_cache";
// P3: LRU capacity. Entries are keyed by (target triple, profile), so the
// working set is now targets × profiles rather than targets alone — 4 was
// enough for one profile, not for a dev/release/dist rotation across a host
// and a cross target.
constexpr int kBuildCacheMaxEntries = 32;

// The directory whose declaration of platforms a build of `root` reads: the workspace's, where it is a member.
std::filesystem::path declaring_project(const std::filesystem::path& root) {
    auto workspace = mcpp::project::find_workspace_root(std::filesystem::absolute(root));
    return workspace.empty() ? root : workspace;
}

// P3: one entry per (target, fingerprint) pair.
// THE INPUTS THAT CHOOSE A TOOLCHAIN AND ARE NOT IN THE MANIFEST.
//
// The fast path replays a recorded build when the request matches the entry
// that recorded it. `--toolchain` (arriving as MCPP_TOOLCHAIN) and the
// machine's default (`mcpp toolchain default`, stored in config.toml) both
// choose the compiler, and neither was compared. Measured 2026-09-12: after
// `mcpp build` with gcc, `mcpp build --toolchain llvm@22.1.8` printed
// `Finished dev in 0.00s` and left the gcc artefact in place, skipping every
// resolution-time check with it. The manifest's own `[toolchain]` needs no
// entry here: the freshness check already declines when mcpp.toml is newer
// than the recorded build.
//
// THE NAMED SET. A recorded build is replayed only for the same target triple,
// profile, cache mode, requested features and toolchain request. The other
// global options change how a resolution is fetched (`--offline`), checked
// (`--locked`) or executed (`--jobs`), not what it chooses, and are not
// compared.
std::string toolchain_request_identity(const std::filesystem::path& projectRoot) {
    std::string cli;
    if (auto e = mcpp::invocation::get("MCPP_TOOLCHAIN")) cli = *e;
    std::string machineDefault;
    // THE TARGET BASE AND THE EXECUTION HOST, FROM WHEREVER THEY CAN BE STATED
    // OUTSIDE THE MANIFEST (design 2026-10-23 §3.3, §3.7): the overrides and
    // this machine's `[target.<triple>]` defaults. A fast path replays a build
    // without resolving its base, so a change to any of them is a miss.
    std::string targets;
    std::error_code ec;
    const auto configFile = mcpp::home::root() / "config.toml";
    // A machine file is read as config.toml's load reads it (mcpp#1043): the later of two definitions.
    constexpr mcpp::libs::toml::ParseOptions machine{.duplicates = mcpp::libs::toml::Duplicates::last};
    auto target_table = [&](const std::filesystem::path& file) {
        auto doc = mcpp::libs::toml::parse_file(file, machine);
        // `[host]` too: the host graph's platform (SPEC-013 §6.1).
        if (!doc || (!doc->get_table("target") && !doc->get_table("host"))) return;
        std::ifstream is(file, std::ios::binary);
        std::string text((std::istreambuf_iterator<char>(is)), std::istreambuf_iterator<char>());
        std::uint64_t h = 1469598103934665603ull;
        for (unsigned char c : text) { h ^= c; h *= 1099511628211ull; }
        targets += std::format("{:016x}", h);
    };
    if (std::filesystem::exists(configFile, ec)) {
        if (auto doc = mcpp::libs::toml::parse_file(configFile, machine))
            machineDefault = doc->get_string("toolchain.default").value_or("");
        target_table(configFile);
    }
    if (std::filesystem::exists(mcpp::home::system_config_file(), ec))
        target_table(mcpp::home::system_config_file());
    std::string overrides;
    for (auto const& e : mcpp::invocation::with_prefix("MCPP_TARGET_"))
        if (e.find("_SYSROOT=") != std::string::npos || e.find("_RUN_UNDER=") != std::string::npos
            || e.find("_PLATFORM=") != std::string::npos || e.find("_RUNNER=") != std::string::npos)
            overrides += e + ";";
    if (auto s = mcpp::invocation::get("MCPP_SYSROOT")) overrides += std::format("MCPP_SYSROOT={};", *s);
    // The platforms a flag or the environment selects (SPEC-013 §5.1, §6.1).
    if (auto s = mcpp::invocation::get("MCPP_PLATFORM")) overrides += std::format("MCPP_PLATFORM={};", *s);
    if (auto s = mcpp::invocation::get("MCPP_HOST_PLATFORM"))
        overrides += std::format("MCPP_HOST_PLATFORM={};", *s);
    // The order of platforms the environment declares, which chooses the default target (design 2027-01-01 §6.1).
    for (auto const& s : mcpp::provider::environment_platforms(declaring_project(projectRoot)))
        overrides += std::format("platform={};", s);
    // (The register's switches that shape the graph are not here: this record
    // is written by a build that succeeded, and a switch stated for a build
    // that failed left its graph under the record of the one before. The graph
    // names them itself -- `request_tag`.)
    if (overrides.empty() && targets.empty())
        return std::format("cli={};default={}", cli, machineDefault);
    return std::format("cli={};default={};base={}{}", cli, machineDefault, overrides, targets);
}

// THE ENGINE THAT WROTE A BUILD RECORD.
//
// build.ninja names the engine that wrote it by absolute path: the `$mcpp`
// rules (dyndep, stage, the BMI schedule), and the `__action` wrapper of an
// action that declares an environment or a stamp, all start that executable.
// The emitter said a version change regenerates the file, because the version
// is a fingerprint input, and the fast paths never computed a fingerprint: they
// matched an entry by target, profile, cache mode, features and toolchain
// request, and compared its recorded fingerprint with its own directory's name.
// After an upgrade that removed the previous install the entry was replayed, and
// every action started a program that no longer existed (#757). When the old
// executable still exists the failure is silent instead: a newer front end
// drives the actions, and the graph, of an older engine.
//
// So the record carries the engine itself, and the one admission predicate
// below compares it. The version and the executable's path are both kept: the
// same version at another path (a moved or reinstalled binary) leaves the same
// stale text in the graph that a new version leaves, and only the path says so.
export struct EngineIdentity {
    std::string version;   // MCPP_VERSION
    std::string exe;       // mcpp_exe_path(), the spelling the graph uses
    bool operator==(const EngineIdentity&) const = default;
};

// The engine this process is: the one that would write a record now, and the
// one that would replay it.
export EngineIdentity running_engine() {
    return {std::string(mcpp::MCPP_VERSION), mcpp_exe_path().string()};
}

// Why a record written by `recorded` is not replayed by `running`; nullopt when
// they are the same engine. `recorded` is empty for an entry written before the
// field existed, which is not the same answer as an engine that happens to
// match -- the entry then declines once and the next write records it, the
// discipline of every field of the entry below.
export std::optional<std::string>
engine_declined_because(const std::optional<EngineIdentity>& recorded,
                        const EngineIdentity& running) {
    if (!recorded) return std::string("the recorded build predates the engine identity");
    if (recorded->version != running.version)
        return std::format("the recorded build was written by mcpp {}, and this is mcpp {}",
                           recorded->version, running.version);
    if (recorded->exe != running.exe)
        return std::format("the recorded build was written by the engine at {}, and this one is at {}",
                           recorded->exe, running.exe);
    return std::nullopt;
}

export struct BuildCacheEntry {
    std::string targetTriple;    // "" for default target
    std::string outputDir;
    std::string ninjaProgram;    // what ran the graph: graph_run::kCarried, or the machine's program
    std::string fingerprint;     // outputDir basename
    std::string runtimeEnvKey;   // "-" means intentionally empty; "" means old cache
    std::string runtimeEnvValue;
    // mcpp#225 (E2): resolved binary run-targets, cached alongside the
    // fingerprint so `mcpp run` can skip prepare_build (toolchain
    // resolution + modgraph scan) on a cache hit — see build_run_target's
    // fast path. name -> exe path relative to outputDir. Caches written
    // before this field existed leave it empty, which the run fast-path
    // treats as a miss (falls back to prepare_build once, never crashes).
    std::vector<std::pair<std::string, std::string>> runTargets;
    // The process environment needed to exec those targets (e.g.
    // LD_LIBRARY_PATH for dep .so's not covered by the exe's own RUNPATH),
    // cached the same way as runtimeEnvKey/Value above but for RUNNING the
    // binary rather than invoking the toolchain. "" (default-constructed)
    // means old cache / not yet resolved — the run fast-path exec's with no
    // extra env in that case, matching prepare_build's behavior when
    // plan.runtimeLibraryDirs is empty.
    std::string runEnvKey;
    std::string runEnvValue;
    // The subos this build's toolchain belongs to (mcpp#352). The DIRECTORY,
    // never the resolved variables: the environment is the subos's property
    // and must be re-read on every run, while WHICH subos is the build's
    // property and would otherwise be unknowable on the fast path -- which
    // has no toolchain to derive it from.
    std::string subosDir;
    // Was the line present at all? An EMPTY subosDir is a legitimate answer
    // (a system toolchain outside the xpkgs store has no subos), so it cannot
    // stand in for "this cache predates the field" -- and those two need
    // opposite treatment: the first runs, the second must rebuild once.
    bool        subosRecorded = false;
    // The resolved profile this entry was built for. Entries used to be keyed
    // by target triple alone, and the fast paths only refuse to run when an
    // EXPLICIT --profile/--dev/--release is passed — so a bare `mcpp build`
    // after `mcpp build --release` took the fast path against the release
    // build.ninja and reported success without ever rebuilding at -O0 -g.
    // Empty means "cache predates this field" and is treated as a miss (a
    // bare rebuild once, never a wrong artifact).
    std::string profile;
    // The global-cache mode this build.ninja was generated under. A graph built
    // under `global` contains stage_file edges reading the cache; replaying it
    // for a request that asked for `local` would use the cache the manifest just
    // said not to use — and ruling the cache out is `local`'s entire purpose.
    // Same back-compat contract as `profile`: empty ⇒ miss.
    std::string cacheMode;
    // Exact immutable snapshot used by the build. Optional distinguishes a
    // current cache from one written by an older mcpp (or a corrupt payload).
    std::optional<mcpp::runtime::RuntimeBinding> runtimeBinding;
    // Source trees outside `projectRoot` that this build read — `path`
    // dependencies, which is what workspace members are to each other. The
    // staleness sweep has to cover them or a NEW FILE appearing in one is
    // invisible: ninja has no edge for a file that did not exist when
    // build.ninja was written, so `mcpp build` replays the stale graph and
    // reports success. See BuildContext::depSourceRoots.
    //
    // Each root carries the extension tables of its own package, which is what
    // the sweep classifies the root's files with (#756): the consumer's table
    // says nothing about a provider's `.ixx`. Written as `depSources=`; the
    // block of an engine that recorded the paths alone (`depSourceRoots=`) is
    // read past and counts as absent, since a root without its tables cannot
    // be swept.
    std::vector<DepSourceRoot> depSourceRoots;
    // Was the block present at all? An EMPTY list is a legitimate answer — a
    // project with no path dependencies has none — so it cannot stand in for
    // "this cache predates the field", and the two need opposite treatment:
    // the first takes the fast path, the second must fall through once so the
    // list gets written. Same discipline as `subosRecorded` above, and for the
    // same reason.
    bool depSourceRootsRecorded = false;
    // Did the build this entry records have a runner declared for its target
    // (#544)? The run fast path executes the artifact bare and has no manifest
    // to read a template from, so an entry with a runner is a miss for it —
    // the prepare path then consults choose_runner as the first `mcpp run`
    // did. Absent on caches written before the field: false, which is the
    // pre-#544 behaviour and correct for every entry such a cache could hold
    // (a hosted runner was never consulted then, so none was ever used).
    bool runnerDeclared = false;
    // Did the graph declare a tool on the `when = "run"` tier that this build
    // did NOT provision?
    //
    // A BUILD INSTALLS LESS THAN A RUN NEEDS, WHICH IS THE POINT OF THE
    // TIER AND ALSO ITS ONE HAZARD. `mcpp build` requests the build tier; a
    // later `mcpp run` requests more. The fast path exists precisely to skip
    // the pass that would install the difference, so an entry written by a
    // build that saw run-tier entries is a miss for it — exactly as an entry
    // recording a runner is.
    //
    // Absent on caches written before the field: false, which is correct for
    // every entry such a cache could hold, because no manifest could express
    // the tier.
    bool runTierPending = false;
    // THE FEATURE SET THIS ENTRY'S ARTEFACTS WERE BUILT WITH.
    //
    // The entry is keyed on (target, profile, cache mode) and was matched on
    // those three alone, while the OUTPUT DIRECTORY is keyed on a fingerprint
    // that includes the features. So `mcpp build --features loud` wrote an
    // entry pointing at the loud output directory, and the next plain
    // `mcpp build` matched it and reported success in 0.00s — serving the
    // featured artefact to a request that asked for none.
    //
    // Measured before this field existed: three builds of one project printed
    // `quiet`, `LOUD`, `LOUD`. The third had no feature on.
    //
    // Absent on caches written before the field: empty, which reads as "no
    // features" — correct for every entry such a cache could hold whose
    // request also has none, and a miss otherwise, which is the safe direction.
    std::string features;
    // The toolchain request this entry was built for; see
    // toolchain_request_identity. Recorded is kept apart from the value
    // because a cache written before the field existed must decline once,
    // not match a request whose inputs it never saw.
    std::string toolchainRequest;
    bool        toolchainRecorded = false;
    // The payload directory of every `[xlings]` address the build resolved
    // (#716). The fast path skips the pass that notices a removed payload --
    // `xlings remove`, a pruned cache -- so it checks the directories still
    // exist and declines otherwise; the full path then re-provisions or, with
    // auto-install off, refuses naming what is missing. Recorded apart from
    // the list for the reason `depSourceRootsRecorded` is.
    std::vector<std::string> xlingsPayloads;
    bool                     xlingsPayloadsRecorded = false;
    // The workspace selection of the command that wrote the entry, and the
    // members of the entry's own plan, each joined by a unit separator
    // (workspace design 2026-09-29 §15). Empty outside a workspace. One
    // command on a workspace writes one entry per configuration group, and a
    // fast path matches every entry of its selection.
    std::string              selection;
    std::string              group;
    // The directory of the entry's own plan, relative to `outputDir`
    // (`plans/<key>`, design 2026-11-27 §3.7.1); empty when the build
    // held the configuration's directory alone. A fast path replays the graph
    // there, holding the directory shared and the plan alone, as the build did.
    std::string              planState;
    // The engine that wrote the graph this entry records, absent for an entry
    // written before the field (see EngineIdentity). Optional rather than an
    // empty identity, because an engine whose version is the empty string does
    // not exist and "no record" must not be representable as a value.
    std::optional<EngineIdentity> engine;
    // THE LOCK THE GRAPH WAS PLANNED UNDER: a digest of the project's mcpp.lock
    // when the record was written, `absent` when there was none, empty for an
    // entry that predates the field (it declines once). `mcpp update` deletes
    // entries from the lock -- or the whole file -- so that the next build
    // re-resolves a branch; a replay of the old graph would build the old
    // commit and write it back. Measured on 2026.10.19.1: after `mcpp update`,
    // `mcpp run` printed the old branch's output on every run.
    std::string lockDigest;
    // Where the build published the project's compile database (`[build]
    // compile_commands` as resolved, design 2026-10-26 D14), relative to the
    // project root; empty for none. A fast path publishes to the same place,
    // without reading the manifest's key or the machine's default again.
    // Recorded apart from the value because an entry written before the field
    // must decline once rather than read as "none".
    std::string rootCompileDb;
    bool        rootCompileDbRecorded = false;
    // THE RECORDS OF THE BUILD PROGRAMS THE GRAPH WAS PLANNED WITH (design
    // 2026-11-21, build programs' inputs §3.2): a program's run cache and a
    // group's record of what its compiles read. The fast path compares what
    // they state; one that is gone states nothing, and its program would never
    // be asked again. Measured: after `rm -rf target/.build-mcpp`, a header the
    // program includes was edited and the build replayed the old directives.
    std::vector<std::string> programRecords;
    bool                     programRecordsRecorded = false;
    // THE DIRECTORIES IN FRONT OF THE PATH OF THE PROGRAM `mcpp run` STARTS
    // (design 2026-11-27 §4.2): the tools the graph states and the declared
    // environment's `bin`, which the full path composes from the plan and the
    // fast path has no plan to compose from. Recorded apart from the list
    // because an empty list is an answer (nothing stated) and an absent one is
    // an entry that predates the field, which declines once.
    std::vector<std::string> runPathDirs;
    bool                     runPathRecorded = false;
};

// One list of extensions as a line of the record carries it: joined by a unit
// separator. An extension is a dot and a name, so it holds neither that
// character nor a tab or a newline, which the line's own structure relies on.
// The two directions are kept together so that the reader and the writer cannot
// disagree about the separator.
constexpr char kExtensionSeparator = '\x1f';

std::vector<std::string> split_extensions(std::string_view joined) {
    std::vector<std::string> out;
    while (!joined.empty()) {
        const auto at = joined.find(kExtensionSeparator);
        out.emplace_back(joined.substr(0, at));
        if (at == std::string_view::npos) break;
        joined.remove_prefix(at + 1);
    }
    return out;
}

std::string join_extensions(const std::vector<std::string>& extensions) {
    std::string out;
    for (auto const& x : extensions) {
        if (!out.empty()) out += kExtensionSeparator;
        out += x;
    }
    return out;
}

// The digest of a project's mcpp.lock (FNV-1a over its bytes), or `absent`.
export std::string lock_digest(const std::filesystem::path& projectRoot) {
    std::ifstream in(projectRoot / "mcpp.lock", std::ios::binary);
    if (!in) return "absent";
    std::uint64_t h = 1469598103934665603ull;
    for (char c; in.get(c);) { h ^= static_cast<unsigned char>(c); h *= 1099511628211ull; }
    return std::format("{:016x}", h);
}

export std::vector<BuildCacheEntry> read_build_cache(const std::filesystem::path& projectRoot) {
    auto path = projectRoot / kBuildCacheFile;
    std::ifstream f(path);
    if (!f) return {};

    std::string firstLine;
    if (!std::getline(f, firstLine) || firstLine.empty()) return {};

    // Detect legacy format (first line is an absolute path, not "[target=...]").
    if (firstLine[0] != '[') {
        // Legacy 4-line format: outputDir, ninjaProgram, target, fingerprint.
        BuildCacheEntry e;
        e.outputDir = firstLine;
        std::getline(f, e.ninjaProgram);
        std::getline(f, e.targetTriple);
        std::getline(f, e.fingerprint);
        if (e.outputDir.empty() || e.ninjaProgram.empty()) return {};
        return {e};
    }

    // P3 multi-entry format: sections of [target=<triple>] + 3 mandatory
    // lines, plus optional runtime-env lines added after toolenv moved out of
    // build.ninja. Old cache entries omit them and are treated as stale.
    std::vector<BuildCacheEntry> entries;
    std::string line = firstLine;
    while (true) {
        // Parse [target=<triple>]
        if (line.size() < 9 || !line.starts_with("[target=") || line.back() != ']')
            break;
        BuildCacheEntry e;
        e.targetTriple = line.substr(8, line.size() - 9);
        if (!std::getline(f, e.outputDir) || e.outputDir.empty()) break;
        if (!std::getline(f, e.ninjaProgram) || e.ninjaProgram.empty()) break;
        std::getline(f, e.fingerprint);
        bool haveNextLine = static_cast<bool>(std::getline(f, line));
        if (haveNextLine && !line.starts_with("[target=")
                         && !line.starts_with("runTargets=")) {
            e.runtimeEnvKey = line;
            std::getline(f, e.runtimeEnvValue);
            haveNextLine = static_cast<bool>(std::getline(f, line));
        }
        // mcpp#225 (E2): optional runTargets block. Absent on caches written
        // before this field existed (or truncated/corrupt mid-block) — in
        // either case e.runTargets stays empty, which the run fast-path
        // treats as a miss, never a crash.
        if (haveNextLine && line.starts_with("runTargets=")) {
            std::size_t n = 0;
            try { n = std::stoul(line.substr(11)); } catch (...) { n = 0; }
            for (std::size_t i = 0; i < n && std::getline(f, line); ++i) {
                auto tab = line.find('\t');
                if (tab == std::string::npos) continue;
                e.runTargets.emplace_back(line.substr(0, tab), line.substr(tab + 1));
            }
            haveNextLine = static_cast<bool>(std::getline(f, line));
        }
        // mcpp#225 (E2): optional run-env block (the process env needed to
        // exec a cached run-target, e.g. LD_LIBRARY_PATH). Same back-compat
        // contract as runTargets above.
        if (haveNextLine && line.starts_with("runEnv=")) {
            e.runEnvKey = line.substr(7);
            std::getline(f, e.runEnvValue);
            haveNextLine = static_cast<bool>(std::getline(f, line));
        }
        // Optional subos line. Same back-compat contract: absent ⇒ empty ⇒
        // the run fast path treats the entry as a miss, exactly as it already
        // does for a cache written before runtimeEnvKey existed. Running with
        // a DIFFERENT environment than the full path would be worse than not
        // using the cache at all -- the program would work once and then
        // silently stop finding its runtime data.
        if (haveNextLine && line.starts_with("subos=")) {
            e.subosDir      = line.substr(6);
            e.subosRecorded = true;
            haveNextLine = static_cast<bool>(std::getline(f, line));
        }
        if (haveNextLine && line.starts_with("runtimeBinding=")) {
            auto decoded = mcpp::runtime::deserialize_runtime_binding(
                line.substr(15));
            if (decoded) e.runtimeBinding = std::move(*decoded);
            haveNextLine = static_cast<bool>(std::getline(f, line));
        }
        // Optional profile line. Same back-compat contract as the two blocks
        // above: absent ⇒ e.profile stays empty ⇒ every fast path treats the
        // entry as a miss and falls through to prepare_build.
        if (haveNextLine && line.starts_with("profile=")) {
            e.profile = line.substr(8);
            haveNextLine = static_cast<bool>(std::getline(f, line));
        }
        if (haveNextLine && line.starts_with("cacheMode=")) {
            e.cacheMode = line.substr(10);
            haveNextLine = static_cast<bool>(std::getline(f, line));
        }
        // Count-prefixed, like `runTargets=` above and for the same reason: a
        // zero-length list and an absent block must not read the same. Absent
        // means the cache predates the field, and the fast path then declines
        // once so the next write records it.
        //
        // The block that listed the paths alone is read past and left
        // unrecorded: its roots have no tables, so the entry declines once and
        // the next write records both.
        if (haveNextLine && line.starts_with("depSourceRoots=")) {
            std::size_t n = 0;
            try { n = std::stoul(line.substr(15)); } catch (...) { n = 0; }
            for (std::size_t i = 0; i < n && std::getline(f, line); ++i) {}
            haveNextLine = static_cast<bool>(std::getline(f, line));
        }
        // `depSources=<n>`, then one line per root: the path, the module
        // extensions and the device extensions of the root's package, separated
        // by a tab, the extensions of one list by a unit separator. A line that
        // is not of that shape makes the whole block unrecorded rather than
        // read with a table nobody wrote.
        if (haveNextLine && line.starts_with("depSources=")) {
            std::size_t n = 0;
            try { n = std::stoul(line.substr(11)); } catch (...) { n = 0; }
            bool wellFormed = true;
            std::vector<DepSourceRoot> roots;
            for (std::size_t i = 0; i < n && std::getline(f, line); ++i) {
                const auto t1 = line.find('\t');
                const auto t2 = t1 == std::string::npos ? t1 : line.find('\t', t1 + 1);
                if (t2 == std::string::npos) { wellFormed = false; continue; }
                roots.push_back({std::filesystem::path(line.substr(0, t1)),
                                 split_extensions(std::string_view(line).substr(t1 + 1, t2 - t1 - 1)),
                                 split_extensions(std::string_view(line).substr(t2 + 1))});
            }
            if (wellFormed && roots.size() == n) {
                e.depSourceRoots = std::move(roots);
                e.depSourceRootsRecorded = true;
            }
            haveNextLine = static_cast<bool>(std::getline(f, line));
        }
        // Optional `runner=0|1` (#544). Absent ⇒ false; see the field.
        if (haveNextLine && line.starts_with("runner=")) {
            e.runnerDeclared = (line.substr(7) == "1");
            haveNextLine = static_cast<bool>(std::getline(f, line));
        }
        // Optional `runtier=0|1`. Absent ⇒ false; see the field.
        if (haveNextLine && line.starts_with("runtier=")) {
            e.runTierPending = (line.substr(8) == "1");
            haveNextLine = static_cast<bool>(std::getline(f, line));
        }
        // Optional `features=<list>`. Absent ⇒ empty; see the field.
        if (haveNextLine && line.starts_with("features=")) {
            e.features = line.substr(9);
            haveNextLine = static_cast<bool>(std::getline(f, line));
        }
        // Optional `toolchain=<request>`. Absent means the entry predates the
        // field, and every fast path declines it once; see the field.
        if (haveNextLine && line.starts_with("toolchain=")) {
            e.toolchainRequest  = line.substr(10);
            e.toolchainRecorded = true;
            haveNextLine = static_cast<bool>(std::getline(f, line));
        }
        // Count-prefixed, as `depSourceRoots=` is: absent means the entry
        // predates the field and the fast paths decline it once.
        if (haveNextLine && line.starts_with("xlingsPayloads=")) {
            std::size_t n = 0;
            try { n = std::stoul(line.substr(15)); } catch (...) { n = 0; }
            for (std::size_t i = 0; i < n && std::getline(f, line); ++i)
                e.xlingsPayloads.push_back(line);
            e.xlingsPayloadsRecorded = true;
            haveNextLine = static_cast<bool>(std::getline(f, line));
        }
        // Optional `selection=` and `group=`; absent outside a workspace.
        if (haveNextLine && line.starts_with("selection=")) {
            e.selection = line.substr(10);
            haveNextLine = static_cast<bool>(std::getline(f, line));
        }
        if (haveNextLine && line.starts_with("group=")) {
            e.group = line.substr(6);
            haveNextLine = static_cast<bool>(std::getline(f, line));
        }
        if (haveNextLine && line.starts_with("plan=")) {
            e.planState = line.substr(5);
            haveNextLine = static_cast<bool>(std::getline(f, line));
        }
        if (haveNextLine && line.starts_with("compileDb=")) {
            e.rootCompileDb = line.substr(10);
            e.rootCompileDbRecorded = true;
            haveNextLine = static_cast<bool>(std::getline(f, line));
        }
        if (haveNextLine && line.starts_with("lock=")) {
            e.lockDigest = line.substr(5);
            haveNextLine = static_cast<bool>(std::getline(f, line));
        }
        // `engine=<version>`, a tab, and the executable's path; see
        // EngineIdentity. The version holds no tab, so the path is everything
        // after the first one. Absent, or without the tab, the entry declines
        // once.
        if (haveNextLine && line.starts_with("engine=")) {
            if (const auto tab = line.find('\t'); tab != std::string::npos)
                e.engine = EngineIdentity{line.substr(7, tab - 7), line.substr(tab + 1)};
            haveNextLine = static_cast<bool>(std::getline(f, line));
        }
        // Count-prefixed, as `xlingsPayloads=` is: absent means the entry
        // predates the field and the fast paths decline it once.
        if (haveNextLine && line.starts_with("programRecords=")) {
            std::size_t n = 0;
            try { n = std::stoul(line.substr(15)); } catch (...) { n = 0; }
            for (std::size_t i = 0; i < n && std::getline(f, line); ++i)
                e.programRecords.push_back(line);
            e.programRecordsRecorded = e.programRecords.size() == n;
            haveNextLine = static_cast<bool>(std::getline(f, line));
        }
        if (haveNextLine && line.starts_with("runPath=")) {
            std::size_t n = 0;
            try { n = std::stoul(line.substr(8)); } catch (...) { n = 0; }
            for (std::size_t i = 0; i < n && std::getline(f, line); ++i)
                e.runPathDirs.push_back(line);
            e.runPathRecorded = e.runPathDirs.size() == n;
            haveNextLine = static_cast<bool>(std::getline(f, line));
        }
        entries.push_back(std::move(e));
        if (!haveNextLine || line.empty()) break;
    }
    return entries;
}

// Serialize the P3 format. Declared ahead of its single caller so the reader
// and the writer of this file sit next to each other.
export void write_build_cache_entries(const std::filesystem::path& path,
                                      const std::vector<BuildCacheEntry>& entries);

// `a, b` and `b a` are one request. Normalised on both sides of the comparison
// — the entry stores this form and the fast path computes it — so a cache hit
// depends on the SET rather than on how it was typed.
std::string normalize_features(std::string_view raw) {
    std::vector<std::string> toks;
    for (std::size_t i = 0; i < raw.size();) {
        auto c = raw.find_first_of(", ", i);
        auto t = raw.substr(i, c == std::string_view::npos ? c : c - i);
        if (!t.empty()) toks.emplace_back(t);
        if (c == std::string_view::npos) break;
        i = c + 1;
    }
    std::ranges::sort(toks);
    toks.erase(std::unique(toks.begin(), toks.end()), toks.end());
    std::string out;
    for (auto const& t : toks) { if (!out.empty()) out += ','; out += t; }
    return out;
}

void write_build_cache(const std::filesystem::path& projectRoot,
                       const std::filesystem::path& outputDir,
                       const std::string& ninjaProgram,
                       const std::string& targetTriple,
                       const std::string& fingerprintHex = "",
                       const std::string& runtimeEnvKey = "-",
                       const std::string& runtimeEnvValue = "",
                       std::vector<std::pair<std::string, std::string>> runTargets = {},
                       const std::string& runEnvKey = "",
                       const std::string& runEnvValue = "",
                       const std::string& profile = "",
                       const std::string& cacheMode = "",
                       const mcpp::runtime::RuntimeBinding& runtimeBinding = {},
                       std::vector<DepSourceRoot> depSourceRoots = {},
                       bool runnerDeclared = false,
                       bool runTierPending = false,
                       const std::string& features = {},
                       const std::string& toolchainRequest = {},
                       std::vector<std::string> xlingsPayloads = {},
                       const std::string& selection = {},
                       const std::string& group = {},
                       const std::string& rootCompileDb = {},
                       std::vector<std::string> runPathDirs = {},
                       const std::filesystem::path& planState = {}) {
    // The configuration groups of one workspace command build at the same
    // time (workspace design 2026-09-29 §6) and record into one file; the
    // read, the edit and the write are one step -- within this process under
    // the mutex, and across processes under the file's own lock (mcpp#839):
    // two configurations built at once each read the file, and the second
    // write dropped the first's entry. Held for one read and one write, never
    // across a build.
    static std::mutex cacheWrite;
    std::lock_guard lock(cacheWrite);
    auto path = projectRoot / kBuildCacheFile;
    auto fileLock = mcpp::home::FileLock::acquire(
        path.parent_path(), ".build_cache.lock",
        {.resource = "the project's record of its builds (target/.build_cache)", .doing = "recording a build"});
    // Not held: the build stands, and the next one takes the full path once.
    if (!fileLock) {
        mcpp::diag::degraded("build/cache-record",
                             std::format("{} [{}]", fileLock.error().message(), fileLock.error().token()),
                             "the next build of this configuration plans in full instead of replaying this one");
        return;
    }
    auto entries = read_build_cache(projectRoot);

    // Remove the existing entry for this (target, profile) pair. Keying on the
    // triple alone made a release build evict the dev entry and vice versa, so
    // switching profiles back and forth could never be incremental AND the
    // surviving entry pointed at the other profile's build dir.
    std::erase_if(entries, [&](const BuildCacheEntry& e) {
        return e.targetTriple == targetTriple && e.profile == profile
            && e.selection == selection && e.group == group;
    });

    // Insert at front (MRU).
    BuildCacheEntry newEntry{targetTriple, outputDir.string(), ninjaProgram, fingerprintHex,
                             runtimeEnvKey, runtimeEnvValue, std::move(runTargets),
                             runEnvKey, runEnvValue, runtimeBinding.subosDir.string(),
                             /*subosRecorded=*/true,
                             profile, cacheMode};
    newEntry.runtimeBinding = runtimeBinding;
    newEntry.depSourceRoots = std::move(depSourceRoots);
    newEntry.depSourceRootsRecorded = true;
    newEntry.runnerDeclared = runnerDeclared;
    newEntry.runTierPending = runTierPending;
    newEntry.features = features;
    newEntry.toolchainRequest  = toolchainRequest;
    newEntry.toolchainRecorded = true;
    newEntry.xlingsPayloads = std::move(xlingsPayloads);
    newEntry.xlingsPayloadsRecorded = true;
    newEntry.selection = selection;
    newEntry.group = group;
    newEntry.planState = planState.generic_string();
    newEntry.rootCompileDb = rootCompileDb;
    newEntry.rootCompileDbRecorded = true;
    newEntry.runPathDirs = std::move(runPathDirs);
    newEntry.runPathRecorded = true;
    // The engine that wrote the graph is the one writing the record: both
    // happen in this process, after the graph was emitted.
    newEntry.engine = running_engine();
    newEntry.lockDigest = lock_digest(projectRoot);
    // A path that holds a line break cannot be a line of the record, and is
    // left out: its program is then asked by the walk alone.
    for (auto const& r : mcpp::build::program_records(projectRoot))
        if (auto text = mcpplibs::os::fs::utf8(r); text.find_first_of("\r\n") == std::string::npos)
            newEntry.programRecords.push_back(std::move(text));
    newEntry.programRecordsRecorded = true;
    entries.insert(entries.begin(), std::move(newEntry));

    // Trim to LRU capacity.
    if ((int)entries.size() > kBuildCacheMaxEntries)
        entries.resize(kBuildCacheMaxEntries);

    write_build_cache_entries(path, entries);
}

void write_build_cache_entries(const std::filesystem::path& path,
                               const std::vector<BuildCacheEntry>& entries) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    // Written beside and renamed over, so a fast path reading the record while
    // it is replaced sees the old file or the new one, never half of either.
    auto tmp = path;
    tmp += std::format(".{:x}", std::random_device{}());
    struct Publish {
        std::filesystem::path tmp, path;
        ~Publish() {
            std::error_code e;
            std::filesystem::rename(tmp, path, e);
            if (e) std::filesystem::remove(tmp, e);
        }
    } publish{tmp, path};
    std::ofstream f(tmp, std::ios::trunc);
    if (!f) return;
    for (auto& e : entries) {
        f << "[target=" << e.targetTriple << "]\n";
        f << e.outputDir << '\n';
        f << e.ninjaProgram << '\n';
        f << e.fingerprint << '\n';
        f << (e.runtimeEnvKey.empty() ? "-" : e.runtimeEnvKey) << '\n';
        f << e.runtimeEnvValue << '\n';
        // mcpp#225 (E2): run-targets + their exec env, always written (even
        // when empty) so a reader never has to guess whether a missing
        // block means "no targets" vs "cache predates this field" — the
        // count-prefixed block is unambiguous either way, and back-compat
        // for OLD caches (no such block at all) is handled on the read side.
        f << "runTargets=" << e.runTargets.size() << '\n';
        for (auto& [name, exe] : e.runTargets) f << name << '\t' << exe << '\n';
        f << "runEnv=" << e.runEnvKey << '\n';
        f << e.runEnvValue << '\n';
        f << "subos=" << e.subosDir << '\n';
        if (e.runtimeBinding)
            f << "runtimeBinding="
              << mcpp::runtime::serialize_runtime_binding(*e.runtimeBinding)
              << '\n';
        f << "profile=" << e.profile << '\n';
        f << "cacheMode=" << e.cacheMode << '\n';
        // A root whose path holds a tab or a line break cannot be written in
        // this line format: read back, the path would be cut at the tab, and a
        // directory that happened to exist under the shorter name would be
        // swept with the wrong table. Such an entry records no roots, which
        // reads as "predates the list" and declines the fast path, the safe
        // direction.
        const bool writable = std::ranges::none_of(e.depSourceRoots, [](auto const& r) {
            return r.root.generic_string().find_first_of("\t\n\r") != std::string::npos;
        });
        if (writable) {
            f << "depSources=" << e.depSourceRoots.size() << '\n';
            for (auto& r : e.depSourceRoots)
                f << r.root.generic_string() << '\t' << join_extensions(r.moduleExtensions)
                  << '\t' << join_extensions(r.deviceExtensions) << '\n';
        }
        f << "runner=" << (e.runnerDeclared ? 1 : 0) << '\n';
        f << "runtier=" << (e.runTierPending ? 1 : 0) << '\n';
        f << "features=" << e.features << '\n';
        f << "toolchain=" << e.toolchainRequest << '\n';
        f << "xlingsPayloads=" << e.xlingsPayloads.size() << '\n';
        for (auto& p : e.xlingsPayloads) f << p << '\n';
        if (!e.selection.empty() || !e.group.empty()) {
            f << "selection=" << e.selection << '\n';
            f << "group=" << e.group << '\n';
        }
        if (!e.planState.empty()) f << "plan=" << e.planState << '\n';
        if (e.rootCompileDbRecorded) f << "compileDb=" << e.rootCompileDb << '\n';
        if (!e.lockDigest.empty()) f << "lock=" << e.lockDigest << '\n';
        if (e.engine)
            f << "engine=" << e.engine->version << '\t' << e.engine->exe << '\n';
        if (e.programRecordsRecorded) {
            f << "programRecords=" << e.programRecords.size() << '\n';
            for (auto& r : e.programRecords) f << r << '\n';
        }
        // A directory that holds a line break cannot be a line of the record:
        // the list is then left unrecorded, and the fast path declines.
        if (e.runPathRecorded && std::ranges::none_of(e.runPathDirs, [](auto const& d) {
                return d.find_first_of("\r\n") != std::string::npos; })) {
            f << "runPath=" << e.runPathDirs.size() << '\n';
            for (auto& d : e.runPathDirs) f << d << '\n';
        }
    }
}

// What a recorded graph's text says of how it is run.
struct WrittenGraph {
    bool                     capped = false;   // its compilers run through the capped executor
    bool                     scans = false;    // it has the goal of the scan pass
    bool                     awaits = false;   // it has edges that wait for a detached compiler
    std::vector<std::string> prefixes;         // what its commands begin with: its own variables that name a tool
};

std::vector<std::string> command_prefixes_in(std::string_view graph) {
    const auto trimmed = [](std::string_view s) {
        constexpr std::string_view blank = " \t\r";
        const auto first = s.find_first_not_of(blank);
        return first == s.npos ? std::string_view{} : s.substr(first, s.find_last_not_of(blank) - first + 1);
    };
    // `mcpp` drives the dyndep + stage_file rules; treating it as a command
    // prefix filters the echoed command line while keeping the diagnostic
    // mcpp itself printed (#311).
    constexpr std::array<std::string_view, 5> tools{"cxx", "cc", "ar", "scan_deps", "mcpp"};
    std::vector<std::string> prefixes;
    for (std::size_t at = 0; at < graph.size();) {
        const auto line = graph.substr(at, graph.find('\n', at) - at);
        at += line.size() + 1;
        if (line.starts_with(' ') || line.starts_with("build ")) continue;   // an edge
        const auto eq = line.find('=');
        if (eq == line.npos || !std::ranges::contains(tools, trimmed(line.substr(0, eq)))) continue;
        if (const auto value = trimmed(line.substr(eq + 1)); !value.empty()) prefixes.emplace_back(value);
    }
    return prefixes;
}

// Read once, in one read: the graph of a large project is long (22 MB for the 2 400 commands of mcpp's own, and three
// readings of it took half of a build with nothing to do).
WrittenGraph written_graph(const std::filesystem::path& ninjaPath) {
    std::ifstream in(ninjaPath, std::ios::binary);
    const std::string text = mcpp::libs::contents(in);
    return {.capped = text.contains(" __compiler-cap "),
            .scans = text.contains(std::format("\nbuild {} : phony", mcpp::build::kScannedGoal)),
            .awaits = text.contains(std::format("\nrule {}\n", mcpp::build::schedule::detach::kAwaitRule)),
            .prefixes = command_prefixes_in(text)};
}

bool is_stale_ninja_failure(std::string_view output) {
    return output.find("loading 'build.ninja'") != std::string_view::npos
        || output.find("loading build.ninja") != std::string_view::npos
        || output.find("unknown target") != std::string_view::npos
        || output.find("manifest 'build.ninja' still dirty") != std::string_view::npos
        // A cached build.ninja can reference an input (e.g. a dependency
        // source under the registry) that moved or was reinstalled since the
        // graph was generated — the build fingerprint does not yet cover
        // registry dep state, so the stale graph is reused. Ninja then aborts
        // with this signature. Treat it as stale → drop to a full regen
        // instead of hard-failing and forcing the user to `mcpp clean`.
        || output.find("missing and no known rule to make") != std::string_view::npos;
}

// mcpp#225 (E2): the (name, exe-path-relative-to-outputDir) pairs for every
// binary link unit in a resolved plan, cached alongside the build
// fingerprint so `mcpp run` can locate an executable without re-running
// prepare_build (see BuildCacheEntry::runTargets / try_fast_run below).
// TestBinary/library link units never run via `mcpp run`, so only Binary
// link units are collected.
std::vector<std::pair<std::string, std::string>>
compute_run_targets(const mcpp::build::BuildPlan& plan) {
    std::vector<std::pair<std::string, std::string>> out;
    for (auto& lu : plan.linkUnits) {
        if (lu.kind != mcpp::build::LinkUnit::Binary) continue;
        // A dependency's program shipped with this one (mcpp#711) is not a
        // program of this package, and `mcpp run` does not choose it.
        if (!lu.artifactOf.empty()) continue;
        // An image with no program start (mcpp#981) is started by its host,
        // and the full path refuses to run it, naming why.
        if (lu.noProgramStart) continue;
        out.emplace_back(lu.targetName, lu.output.generic_string());
    }
    return out;
}

// THE PATH OF A TEST AND OF A RUN (design 2026-11-27 §4.2, mcpp#926): the
// directories of the tools the graph states, then the `bin` of the environment
// the project states, then the PATH mcpp was started with -- the composition a
// build program's PATH has (launch_env::child_path). A tool a test runs that
// the graph states (`[xlings.workspace] "xim:esbuild" = { when = "run" }`) is
// found on every host; before, a test found it only on Linux and only when it
// sat in the toolchain's environment.
//
// COMPAT(implicit-default-environment): a TEST of a project that states no
// environment keeps, outside Windows, the `bin` of the environment its
// toolchain is installed in, as before 2026.11.27.1, until the row's floor. A
// run never had it, and does not gain it. On Windows that directory holds the
// toolchain's `cl`/`link` stand-ins, which are no tool of the project (#726),
// and it was never given.
enum class Child { Test, Run };

std::vector<std::filesystem::path> child_path_dirs(const mcpp::build::BuildContext& ctx, Child child) {
    auto dirs = ctx.xlingsDepBinDirs;
    auto environmentBin = ctx.statedEnvironmentBin;
    if (mcpplibs::os::host() != mcpplibs::os::platform::windows)
        if (environmentBin.empty() && child == Child::Test)
            if (auto environment = mcpp::provider::environment_of(ctx.tc.binaryPath))
                if (std::error_code ec; std::filesystem::exists(*environment / "bin", ec))
                    environmentBin = *environment / "bin";
    if (!environmentBin.empty()) dirs.push_back(environmentBin);
    return dirs;
}

std::string child_path_of(const mcpp::build::BuildContext& ctx, Child child) {
    return mcpp::runtime::launch_env::child_path(child_path_dirs(ctx, child), {});
}

// mcpp#225 (E2): the process env needed to exec a run-target (e.g.
// LD_LIBRARY_PATH for dep .so's not covered by the exe's own RUNPATH).
// Shared between build_run_target's normal (prepare_build) path and its
// cached fast path so both derive the same env from the same source.
std::pair<std::string, std::string>
compute_run_env(const mcpp::build::BuildPlan& plan) {
    auto key = mcpp::runtime::launch_env::runtime_library_path_key();
    auto value = mcpp::runtime::launch_env::prepend_path_list(key, plan.runtimeLibraryDirs);
    if (key.empty() || value.empty()) return {"", ""};
    return {key, value};
}

// The environment captured by this build's selected RuntimeBinding (mcpp#352).
//
// A GL application needs three things and mcpp only ever supplied two: the
// binary links (bootstrap), it finds its libraries (RPATH), and then it has to
// be told which driver module to load and which GL vendors exist. That third
// one is a set of environment variables, xlings's graphics packages declare
// them into the subos, and until now nothing carried them to a program mcpp
// launched — `xlings subos use` applied them, `mcpp run` did not. Hence a
// binary that links fine and exits 255 with no output.
//
// The declarations are snapshotted with the build and serialized into the
// fast-path cache. A changed SubOS manifest invalidates that cache and causes a
// fresh prepare; no invocation mixes newly read run state with old objects.
//
// mcpp does not know what any of these variables MEAN, and that is the design:
// when the ecosystem gains a Vulkan loader or a new driver bridge, the
// declaration changes and this code does not.
std::vector<std::pair<std::string, std::string>>
compute_subos_env(const mcpp::build::BuildPlan& plan) {
    return mcpp::runtime::resolve_runtime_environment(
        plan.runtimeBinding,
        [](std::string_view v) -> std::optional<std::string> {
            return mcpp::invocation::get(v);
        });
}

// THE FILES A RUNNER HAS TO CARRY WITH THE ARTIFACT (#634 A6).
//
// A runner receives the artifact's path and nothing else, and for a runner
// that executes the artifact on this machine that is enough: the files beside
// it are beside it. A runner that moves the artifact -- `adb-run` pushes the
// program to a device -- moved only the program, and a test reading its
// deployed data then failed on the emulator with `open failed:
// /data/local/tmp/data/data.txt` while passing on the host and on the iOS
// simulator, which reads the host's filesystem.
//
// THE LIST IS WHAT THE ARTIFACT LOADS OR READS FROM ITS OWN DIRECTORY, AS THE
// BUILD LAID IT OUT: every `[runtime] deploy` and `deploy_files` entry, and
// every shared library the plan links, which consumers find beside them
// through `$ORIGIN` or `@loader_path`. A test of a package whose dependency is
// shared on a row (#634 A1) needs that library on the device as much as its
// data. The staged copy in the output tree is named, not the declared source:
// it is the file the artifact reads when it runs here.
//
// One line per file: the destination relative to the artifact's directory,
// with `/` separators, a TAB, and the absolute path of the file. A TAB,
// because a Windows user directory commonly contains a space. A destination
// begins with `../` when the artifact sits below the tree's root, as a test
// discovered in a subdirectory does. The file exists for every runner
// invocation and is empty when there is nothing to carry, so a runner can
// tell an engine that states "nothing" from one that predates the variable.
constexpr std::string_view kRuntimeFilesEnv = "MCPP_RUNTIME_FILES";

// `owner`, for a plan of several workspace members, is the member whose
// artifact this is: the shared libraries another member's targets link are not
// this artifact's files.
std::vector<std::pair<std::string, std::filesystem::path>>
runtime_files_for(const mcpp::build::BuildContext& ctx,
                  const std::filesystem::path& artifact,
                  std::string_view owner = {}) {
    std::vector<std::pair<std::string, std::filesystem::path>> out;
    const auto artifactDir = artifact.parent_path().lexically_normal();
    const auto artifactNorm = artifact.lexically_normal();
    std::set<std::string> seen;
    auto add = [&](const std::filesystem::path& relToOutputDir) {
        const auto staged = (ctx.outputDir / relToOutputDir).lexically_normal();
        if (staged == artifactNorm) return;
        auto dest = staged.lexically_relative(artifactDir).generic_string();
        if (dest.empty() || !seen.insert(dest).second) return;
        out.emplace_back(std::move(dest), staged);
    };
    // The resolver's answer, not the plan's candidates: a runtime search
    // directory's copy of a name that another kind outranks is not placed,
    // and a list naming it would name a file that is not there.
    for (auto const& d : mcpp::build::compute_flags(ctx.plan).runtimeDeploy) add(d.dest);
    for (auto const& lu : ctx.plan.linkUnits) {
        if (lu.kind != mcpp::build::LinkUnit::SharedLibrary) continue;
        if (!owner.empty() && !lu.memberOf.empty() && lu.memberOf != owner) continue;
        add(lu.output);
        for (auto const& alias : lu.runtimeAliases) add(alias);
    }
    return out;
}

// Writes the list for `artifact` under the tree that holds it -- the output
// tree, or `tree` when the caller names another (the directory an archive's
// tests are run from) -- and returns its path. `carried` is empty for a
// distributable, which holds its own files.
std::expected<std::filesystem::path, std::string>
write_runtime_files_list(
    const mcpp::build::BuildContext& ctx,
    const std::filesystem::path& artifact,
    const std::vector<std::pair<std::string, std::filesystem::path>>& carried,
    std::filesystem::path tree = {}) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (tree.empty()) tree = ctx.outputDir;
    auto rel = artifact.lexically_normal().lexically_relative(tree.lexically_normal());
    if (rel.empty() || *rel.begin() == "..")
        rel = fs::path("distributable") / artifact.filename();
    auto listPath = tree / ".mcpp-runtime-files" / rel;
    listPath += ".tsv";
    fs::create_directories(listPath.parent_path(), ec);
    std::ofstream os(listPath, std::ios::binary | std::ios::trunc);
    for (auto const& [dest, source] : carried)
        os << dest << '\t' << source.string() << '\n';
    os.flush();
    if (!os)
        return std::unexpected(std::format(
            "could not write the runtime-files list '{}' a runner receives as {}",
            listPath.string(), kRuntimeFilesEnv));
    return listPath;
}

// THE RUNNER CONTRACT (design 2026-10-23 §4.7; SPEC-002 §6).
//
// An artifact is executed as `<run_under…> <runner…> <artifact> <args>`. The
// engine knows no runner and no execution host by name: it hands every one
// of them the same facts, and a runner that reads none of them is unaffected.
//
//   MCPP_RUN_TRIPLE    the target, in mcpp's canonical spelling
//   MCPP_RUN_KIND      `exe`, or `bundle` for a directory
//   MCPP_RUN_MODE      `run` or `test`
//   MCPP_RUN_ID        unique per execution: runners may run concurrently
//   MCPP_RUN_CLOSURE   a JSON manifest of what the execution needs
//   MCPP_SYSROOT       the stated target base, when there is one
//
// The closure manifest is versioned (`schema`), names the artifact, every
// file it loads or reads from its own directory (`files`), the files the run's
// working directory holds (`run_files`, schema 2, design 2026-11-16 §7.1), and
// the base's root -- what a runner that moves the artifact to another machine
// has to move with it. MCPP_RUNTIME_FILES, which stays for runners written
// against it, lists both: where the program has a file system of its own, its
// directory is its working directory.
constexpr int kRunClosureSchema = 2;

// ─── RUN FILES (design 2026-11-16 §5) ─────────────────────────────────────
//
// The files the working directory of one run holds: `mcpp run --file
// FROM[=TO]`, `[test] files`. With none, a program runs where mcpp was
// started, as before. With some, it runs in a directory of the build tree,
// `run/<id>/`, prepared before it starts and removed after it ends (`mcpp
// test` keeps a failed test's); a runner whose program has a file system of
// its own delivers them beside the program, through the same lists as the
// runtime files.
export struct RunFile {
    std::filesystem::path from;   // absolute
    std::string           to;     // relative to the working directory
};

std::vector<RunFile>& run_files_setting() {
    static std::vector<RunFile> files;
    return files;
}
export void set_run_files(std::vector<RunFile> files) { run_files_setting() = std::move(files); }

// `FROM[=TO]` as dirun's `--file HOST=GUEST` writes it: FROM relative to
// `base`, TO relative to the working directory and by default FROM's name.
export std::expected<RunFile, std::string> parse_run_file(std::string_view spec,
                                                          const std::filesystem::path& base) {
    const auto eq = spec.find('=');
    const std::string from{spec.substr(0, eq)};
    std::string to = eq == std::string_view::npos ? std::string() : std::string(spec.substr(eq + 1));
    if (from.empty()) return std::unexpected(std::format("--file {}: no file before `=`", spec));
    auto path = std::filesystem::path(from);
    if (path.is_relative()) path = base / path;
    std::error_code ec;
    if (!std::filesystem::exists(path, ec))
        return std::unexpected(std::format("--file {}: {} does not exist", spec, path.generic_string()));
    if (to.empty()) to = path.lexically_normal().filename().generic_string();
    if (auto p = mcpp::manifest::deploy_path_problem("TO", to, false); !p.empty())
        return std::unexpected(std::format("--file {}: {}", spec, p));
    return RunFile{path.lexically_normal(), to};
}

// The working directory `<outputDir>/run/<id>/`, emptied, then each file (a
// directory: its tree) copied to its destination. Copies, never links: a
// program that writes a run file must not change its source. Returns the
// placed files as (destination, copy).
struct PreparedRunDir {
    std::filesystem::path dir;
    std::vector<std::pair<std::string, std::filesystem::path>> files;
};
std::expected<PreparedRunDir, std::string>
prepare_run_dir(const std::filesystem::path& outputDir, std::string_view id, const std::vector<RunFile>& files) {
    namespace fs = std::filesystem;
    PreparedRunDir out;
    out.dir = outputDir / "run" / std::string(id);
    std::error_code ec;
    fs::remove_all(out.dir, ec);
    fs::create_directories(out.dir, ec);
    if (ec) return std::unexpected(std::format("cannot create the run's directory {}: {}", out.dir.string(), ec.message()));
    for (auto const& f : files) {
        const auto to = out.dir / fs::path(f.to);
        fs::create_directories(to.parent_path(), ec);
        if (fs::is_directory(f.from, ec)) {
            for (auto const& e : fs::recursive_directory_iterator(f.from, ec)) {
                if (!e.is_regular_file(ec)) continue;
                const auto rel = e.path().lexically_relative(f.from);
                fs::create_directories((to / rel).parent_path(), ec);
                ec = mcpp::libs::copy::file(e.path(), to / rel);
                if (ec) return std::unexpected(std::format("cannot copy {}: {}", e.path().string(), ec.message()));
                out.files.emplace_back((fs::path(f.to) / rel).generic_string(), to / rel);
            }
        } else {
            ec = mcpp::libs::copy::file(f.from, to);
            if (ec) return std::unexpected(std::format("cannot copy {}: {}", f.from.string(), ec.message()));
            out.files.emplace_back(f.to, to);
        }
    }
    return out;
}

std::expected<std::filesystem::path, std::string>
write_run_closure(const mcpp::build::BuildContext& ctx,
                  const std::filesystem::path& artifact,
                  const std::vector<std::pair<std::string, std::filesystem::path>>& carried,
                  std::string_view mode, std::string_view triple, std::filesystem::path tree = {},
                  const std::vector<std::pair<std::string, std::filesystem::path>>& runFiles = {}) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (tree.empty()) tree = ctx.outputDir;
    auto rel = artifact.lexically_normal().lexically_relative(tree.lexically_normal());
    if (rel.empty() || *rel.begin() == "..") rel = fs::path("distributable") / artifact.filename();
    auto path = tree / ".mcpp-runtime-files" / rel;
    path += ".closure.json";
    fs::create_directories(path.parent_path(), ec);
    auto quote = [](std::string_view s) {
        std::string o = "\"";
        for (char c : s) {
            if (c == '"' || c == '\\') { o += '\\'; o += c; }
            else if (static_cast<unsigned char>(c) < 0x20) o += std::format("\\u{:04x}", static_cast<int>(c));
            else o += c;
        }
        return o + "\"";
    };
    std::string j = std::format("{{\n  \"schema\": {},\n  \"triple\": {},\n  \"mode\": {},\n"
                                "  \"artifact\": {},\n  \"kind\": {},\n  \"files\": [",
                                kRunClosureSchema, quote(triple), quote(mode),
                                quote(artifact.generic_string()),
                                quote(fs::is_directory(artifact, ec) ? "bundle" : "exe"));
    for (std::size_t i = 0; i < carried.size(); ++i)
        j += std::format("{}\n    {{ \"dest\": {}, \"source\": {} }}", i ? "," : "",
                         quote(carried[i].first), quote(carried[i].second.generic_string()));
    j += std::format("{}],\n  \"run_files\": [", carried.empty() ? "" : "\n  ");
    for (std::size_t i = 0; i < runFiles.size(); ++i)
        j += std::format("{}\n    {{ \"dest\": {}, \"source\": {} }}", i ? "," : "",
                         quote(runFiles[i].first), quote(runFiles[i].second.generic_string()));
    j += std::format("{}],\n  \"sysroot\": {}\n}}\n", runFiles.empty() ? "" : "\n  ",
                     quote(ctx.tc.base.stated() ? ctx.tc.base.root.generic_string() : std::string{}));
    std::ofstream os(path, std::ios::binary | std::ios::trunc);
    os << j;
    os.flush();
    if (!os)
        return std::unexpected(std::format(
            "could not write the run closure '{}' a runner receives as MCPP_RUN_CLOSURE",
            path.string()));
    return path;
}

std::vector<std::pair<std::string, std::string>>
run_contract_env(const mcpp::build::BuildContext& ctx, const std::filesystem::path& artifact,
                 std::string_view mode, std::string_view triple,
                 const std::filesystem::path& closure) {
    static std::atomic<unsigned> counter{0};
    std::error_code ec;
    std::vector<std::pair<std::string, std::string>> env{
        {"MCPP_RUN_TRIPLE", std::string(triple)},
        {"MCPP_RUN_KIND", std::filesystem::is_directory(artifact, ec) ? "bundle" : "exe"},
        {"MCPP_RUN_MODE", std::string(mode)},
        {"MCPP_RUN_ID", std::format("{:x}-{}",
            static_cast<unsigned long long>(
                std::chrono::system_clock::now().time_since_epoch().count()),
            counter.fetch_add(1))},
        {"MCPP_RUN_CLOSURE", closure.string()},
    };
    if (ctx.tc.base.stated() && !ctx.tc.base.root.empty())
        env.emplace_back("MCPP_SYSROOT", ctx.tc.base.root.string());
    return env;
}

// `run_under`, its program located as a runner's is (the payloads the project
// declared, then PATH). An empty result with an empty error is "this
// machine".
struct ExecutionHost {
    std::vector<std::string> prefix;
    std::string              error;
};

// The platform's own tool by the name a runner gives it (SPEC-013 §10): the
// program the build located for it, before any search.
std::optional<std::filesystem::path> platform_tool(const mcpp::build::BuildContext& ctx,
                                                   std::string_view name) {
    auto const& tools = ctx.plan.platform.tools;
    if (auto it = tools.find(std::string(name)); it != tools.end() && !it->second.empty())
        return std::filesystem::path(it->second);
    return std::nullopt;
}

// THE RUNNER'S PROGRAM WHEN IT IS THE PLATFORM'S TOOL (SPEC-013 §10). The tool
// the build located is a program of this machine. A `same-arch` runner reached
// through an execution host on another architecture runs THERE, on a machine
// of the artifact's architecture, so its program is the platform's runner for
// that architecture: the carrier with nothing carried (§11), for this
// machine's system -- the program a self-contained universal package carries
// under `libexec/<runner>/<os>-<arch>/`. Measured on 2026.10.28.1 before this:
// `run_under = ["qemu-aarch64"]` was handed the x86_64 okrun, and qemu said
// "Invalid ELF image for this architecture". `build = false` locates it
// without building it (`mcpp self env`). nullopt: the word is no platform
// tool, and is looked up as any runner's program is.
//
// A preparation that provisions no tool -- the run of an archive
// (PrepareIntent::RunBuilt) -- has not located the platform's tool for this
// machine either. Its runner is then the platform's runner for this machine's
// architecture, the same program, made the way another architecture's is
// (under the checkout's target/carrier-pack/). Any other preparation that did
// not locate the tool reports the runner not found, as before.
// A RUNNER EXISTS ON THE HOSTS ITS DATA STATES (`runner.hosts`, SPEC-013
// §4.5). On another host it is not this machine's way to run the artifact:
// the row runs as a row without a runner does, directly where its system is
// this machine's and refused for the reach elsewhere. Measured on 2026.11.17.1:
// a Windows host was asked to enable the Wine runner of `x86_64-windows-musl`
// (`hosts = ["linux-x86_64"]`) for an artifact it executes itself. A runner
// this machine, the project or the environment states is stated for here.
bool runner_exists_here(const mcpp::manifest::platform::Runner& r) {
    using T = mcpp::manifest::platform::Tier;
    if (!r.hostsSet || r.origin.tier == T::Manifest || r.origin.tier == T::Config
        || r.origin.tier == T::Env)
        return true;
    const auto here = std::format("{}-{}", mcpp::toolchain::triple::host_triple().os,
                                                         mcpp::toolchain::platform::host_arch);
    return std::ranges::contains(r.hosts, here) || std::ranges::contains(r.hosts, std::string("*"));
}

struct RunnerTool {
    std::filesystem::path program;
    std::string           arch;   // the architecture it is built for
};
std::expected<std::optional<RunnerTool>, std::string>
runner_tool(const mcpp::build::BuildContext& ctx, std::string_view word, std::string_view tripleKey,
            bool noRunner, bool build = true) {
    auto tool = platform_tool(ctx, word);
    const bool provisionedNone = ctx.intent == mcpp::build::PrepareIntent::RunBuilt;
    if (!tool && !(provisionedNone && ctx.plan.platform.fields.tools.contains(std::string(word))))
        return std::nullopt;
    auto t = mcpp::toolchain::triple::parse(tripleKey);
    std::string arch = t ? std::string(t->arch) : std::string{};
    if (!t || mcpp::platform::runner_reach(ctx.plan.platform.fields.runner, t->arch,
                                           mcpp::toolchain::platform::host_arch,
                                           !ctx.runUnder.empty(), noRunner)
                  != mcpp::platform::RunnerReach::TargetArchitecture) {
        if (tool) return RunnerTool{ *tool, std::string(mcpp::toolchain::platform::host_arch) };
        if (!t) return std::nullopt;
        arch = mcpp::toolchain::platform::host_arch;
    }
    auto program = mcpp::pack::runner_program(ctx.plan.platform, ctx.projectRoot, word, arch, build);
    if (!program) return std::unexpected(program.error().message);
    return RunnerTool{ std::move(*program), arch };
}

ExecutionHost locate_run_under(const mcpp::build::BuildContext& ctx, std::string_view tripleKey) {
    ExecutionHost h;
    if (ctx.runUnder.empty()) return h;
    h.prefix = ctx.runUnder;
    auto found = mcpp::build::runner_lookup::locate(h.prefix.front(), ctx.xlingsDepBinDirs,
                                                     mcpp::invocation::get("PATH").value_or(""));
    if (!found.program) {
        h.error = std::format(
            "{}\n       `run_under` comes from {}. Install the program (for example through "
            "[xlings.dependencies]), override it on this machine with {}=<argv>, or clear it "
            "with {}=none.",
            mcpp::build::runner_lookup::not_found_message(tripleKey, h.prefix.front(), found.searched),
            ctx.runUnderOrigin, std::format("MCPP_TARGET_{}_RUN_UNDER", [&] {
                std::string s;
                for (char c : tripleKey)
                    s += (c >= 'a' && c <= 'z') ? char(c - 'a' + 'A')
                       : ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) ? c : '_';
                return s;
            }()), "the same variable");
        h.prefix.clear();
        return h;
    }
    h.prefix.front() = found.program->string();
    return h;
}

// THE PHYSICAL BOUNDARY (§3.8, SPEC-016 §6): an artifact this machine does
// not execute is refused before anything is spawned, naming the key that adds
// a way. One predicate for every row, built-in or defined: the row's execution
// system against this machine's. `--no-runner` states that the triple is
// native here, and is believed.
export std::optional<std::string> unreachable_execution(const mcpp::build::BuildContext& ctx,
                                                        std::string_view tripleKey, bool noRunner,
                                                        bool runnerDeclared = false) {
    if (noRunner || !ctx.runUnder.empty()) return std::nullopt;
    auto t = mcpp::toolchain::triple::parse(tripleKey);
    // No system is named here (mcpp#957). A branch for Apple's rows stood
    // before the predicate below and refused them off macOS whether or not a
    // runner was declared, so a runner a platform states for such a row was
    // never consulted. The predicate gives those rows the same refusal where
    // nothing runs them and admits them where a runner does.
    // AN ARTIFACT OF ANOTHER SYSTEM IS NOT STARTED TO SEE WHAT HAPPENS (SPEC-016
    // §6). A row's artifacts run on its execution system -- the `execution` its
    // row states, built-in or defined, else its own -- and that is this
    // machine's system or it is not. Where it is not, the artifact runs through
    // a runner (a provider's, a platform's, a runner package's program by the
    // run protocol, docs/41) or an execution host; with neither it is built,
    // not run. The kernel of this machine gives another system's call numbers
    // its own meaning, so a launch is not an observation. An artifact of this
    // system and another architecture is launched as before: the kernel
    // refuses it or an emulator it knows runs it.
    if (t && !t->is_freestanding() && !runnerDeclared && !t->system_is_host())
        return std::format(
            "{} artifacts run on {}, not on this {} host: built, not run.\n"
            "       State how they run: [target.{}] runner = [\"<program>\", \"{{}}\"], the program a "
            "runner package builds\n"
            "       ([target.{}.tools] <program> = {{ ... }}; the run protocol is docs/41), or an "
            "execution host:\n"
            "       [target.{}] run_under = [\"remote-run\", \"<host>\", \"--\"].",
            tripleKey, t->execution_system(), mcpp::toolchain::triple::host_triple().os,
            tripleKey, tripleKey, tripleKey);
    // A RUNNER THAT RUNS THE ARTIFACT ON A MACHINE OF ITS ARCHITECTURE
    // (`runner = { ..., host = "same-arch" }`, SPEC-013): an ok image's loader
    // is a program of this machine, and an image of another architecture is
    // not one it can map.
    if (auto const& r = ctx.plan.platform.fields.runner; t && runner_exists_here(r)
        && mcpp::platform::runner_reach(r, t->arch, mcpp::toolchain::platform::host_arch,
                                        !ctx.runUnder.empty(), noRunner)
               == mcpp::platform::RunnerReach::Refused)
        return std::format(
            "cannot run {} artifacts on this {} host: the runner `{}` ({}) runs an artifact on a "
            "machine of its architecture.\n"
            "       Name an execution host of that architecture: [target.{}] run_under = "
            "[\"remote-run\", \"<host>\", \"--\"]\n"
            "       (in mcpp.toml for the team, or ~/.mcpp/config.toml for this machine).",
            tripleKey, mcpp::toolchain::platform::host_arch,
            r.cmd.empty() ? std::string() : r.cmd.front(),
            mcpp::platform::origin_text(r.origin), tripleKey);
    return std::nullopt;
}

// Compile a prepared BuildContext. Shared between `mcpp build` and `mcpp run`
// so the latter doesn't call prepare_build twice (and re-print the toolchain
// resolution banner).
// How many compiles to run at once.
// Concurrency and the module-edge schedule are resolved together in
// mcpp.build.schedule.policy and stamped onto the plan, so this reads one value
// instead of re-deriving it.
// THE read point for "how is this artifact executed".
//
// One function, two callers (`mcpp run` and `mcpp test`). Deriving it twice is
// the shape this codebase has paid for repeatedly (#233/#240/#242/#344): it
// does not fail when you add the second derivation, it fails later, when one
// of them gains a rule the other does not.
//
// Returns an empty argv when nothing is declared — the caller runs the
// artifact directly.
//
// Read for EVERY target (#544). The freestanding predicate used to gate this
// read, which is how a runner declared under a hosted cross triple
// (`[target.aarch64-linux-musl].runner` on an x86_64 host) was parsed,
// validated, documented and never consulted: `mcpp run` exec'd the artifact
// bare, the kernel refused it with ENOEXEC, and nothing said so. The
// predicate now decides exactly one thing — whether an absent runner is fatal
// before any spawn is attempted — and `RunnerChoice::freestanding` keeps that
// meaning. Whether THIS host can execute a hosted artifact is not predicted
// here or anywhere: mcpp does what the project declared, or attempts the
// launch and reports what the kernel answered (design §3, P1).
struct RunnerChoice {
    std::vector<std::string> tmpl;      // empty = execute the artifact directly
    bool freestanding = false;          // an EMPTY tmpl is fatal when true
    bool fromManifest = false;          // the consumer overrode a dependency's
    bool ignored = false;               // --no-runner dropped a declared template
    bool longLived = false;             // declared by the package; no natural end
    bool fromPayload = false;           // the toolchain payload's runner, nothing declared
    // The packages the runner is installed from that do not stand on this
    // machine (SPEC-016 §6): a run or a test installs them and asks again; a
    // build installs nothing.
    std::vector<std::string> missing;
    // A place the template names that this build does not have (`{sysroot}`
    // with no base, `{pkg:<name>}` outside `requires`): the launch is refused
    // naming it, since the word would reach the runner as it is written.
    std::string unplaced;
    // THE RUNNER IS NOT ENABLED (R1): stated `enabled = false` and not enabled
    // by this machine, the project, the environment or `--runner <name>`. A
    // run and a test refuse before installing anything; `requires` is what
    // its first use would install.
    bool notEnabled = false;
    std::vector<std::string> requires_;
    std::map<std::string, std::string> testEnv;   // what a test's run sets for it (`runner.test_env`)
    int notRunExit = 0;                 // the status by which it says that it ran nothing (`runner.not_run_exit`)
    std::string name;                   // the named runner; empty: the default
    // The hosts the stated runner exists for, when this machine is not one
    // of them (`runner.hosts`): the runner is not taken, and a refusal for
    // the reach names them.
    std::vector<std::string> otherHosts;
    // The spelling that names this target in the manifest: the canonical form,
    // which is also the output directory's name and the key every
    // `[target.<triple>]` reader resolves. Every diagnostic below prints this
    // rather than `tc.targetTriple`, because each one either names the key the
    // author wrote or prints a key to paste, and the driver's own spelling is
    // neither — on macOS it is `arm64-apple-darwin24.6.0`, which no
    // `[target.…]` lookup matches. Derived here, once, so the lookup and the
    // message it produces cannot disagree about which target they mean.
    std::string tripleKey;
    // The `cfg(platform = ...)` name of the platform in use (SPEC-013 §5):
    // the selector that enables a runner for every row of the platform.
    std::string platform;
};

// THE HAND-OFF TO A RUNNER, of a test however it was built: the list of the
// files the program carries (MCPP_RUNTIME_FILES) and the run contract
// (MCPP_RUN_*, the closure written beside the list). Only a program run through
// a runner or `run_under` is handed them; one run directly receives neither,
// and passes neither on to the programs it runs. The test run of a build and
// the run of an archive's tests both take it from here: two copies of it had
// differed in which programs received the list (e2e 672, 2026-11-14). What the
// runner's statement sets for a test (`test_env`) is part of it, where the
// invocation does not have the variable itself.
std::expected<std::vector<std::pair<std::string, std::string>>, std::string>
runner_handoff_env(const mcpp::build::BuildContext& ctx, const std::filesystem::path& artifact,
                   const std::vector<std::pair<std::string, std::filesystem::path>>& carried,
                   const RunnerChoice& choice, const std::filesystem::path& tree = {},
                   const std::vector<std::pair<std::string, std::filesystem::path>>& runFiles = {}) {
    constexpr std::string_view mode = "test";
    const std::string_view triple = choice.tripleKey;
    std::vector<std::pair<std::string, std::string>> env;
    for (auto const& [name, value] : choice.testEnv)
        if (!mcpp::invocation::get(name)) env.emplace_back(name, value);
    auto both = carried;
    both.insert(both.end(), runFiles.begin(), runFiles.end());
    auto listed = write_runtime_files_list(ctx, artifact, both, tree);
    if (!listed) return std::unexpected(listed.error());
    env.emplace_back(std::string(kRuntimeFilesEnv), listed->string());
    auto closure = write_run_closure(ctx, artifact, carried, mode, triple, tree, runFiles);
    if (!closure) return std::unexpected(closure.error());
    for (auto& kv : run_contract_env(ctx, artifact, mode, triple, *closure)) env.push_back(std::move(kv));
    return env;
}

// THE PLACES A RUNNER'S TEMPLATE NAMES (SPEC-016 §6). `{sysroot}` is the base
// the artifact was linked against (a user-mode emulator's root); `{pkg:<name>}`
// the root of the package of that name among `requires` (an image, a firmware
// file); the template's program is taken from a required package before PATH.
// Packages are located where they stand, and the ones that do not stand are
// named for the caller: what installs them is a run, never this lookup.
void settle_runner_places(const BuildContext& ctx, RunnerChoice& c,
                          std::span<const std::string> requires_) {
    std::map<std::string, std::filesystem::path> roots;
    for (auto const& ref : requires_) {
        auto name = ref.substr(ref.find(':') == std::string::npos ? 0 : ref.find(':') + 1);
        name = name.substr(0, name.find('@'));
        if (auto dir = mcpp::build::package_root(ref, false)) roots[name] = *dir;
        else c.missing.push_back(ref);
    }
    if (c.tmpl.empty()) return;
    for (auto const& [name, root] : roots) {
        auto found = mcpp::build::runner_lookup::locate(
            c.tmpl.front(), mcpp::build::runner_lookup::payload_search_dirs(root), {});
        if (!found.program) continue;
        c.tmpl.front() = found.program->string();
        break;
    }
    auto place = [](std::string& word, std::string_view key, const std::string& value) {
        for (auto at = word.find(key); at != std::string::npos; at = word.find(key, at + value.size()))
            word.replace(at, key.size(), value);
    };
    for (auto& word : c.tmpl) {
        if (!ctx.tc.base.root.empty()) place(word, "{sysroot}", ctx.tc.base.root.generic_string());
        for (auto const& [name, root] : roots)
            place(word, std::format("{{pkg:{}}}", name), root.generic_string());
        // What is left after the packages stand is a place nothing gives.
        if (!c.unplaced.empty() || !c.missing.empty()) continue;
        if (word.find("{sysroot}") != std::string::npos) c.unplaced = "{sysroot}";
        else if (auto at = word.find("{pkg:"); at != std::string::npos)
            c.unplaced = word.substr(at, word.find('}', at) == std::string::npos
                                             ? std::string::npos : word.find('}', at) - at + 1);
    }
}

// MCPP_TARGET_<TRIPLE>_<KEY>, the spelling of the target's variables.
std::string target_variable(std::string_view triple, std::string_view key) {
    std::string out = "MCPP_TARGET_";
    for (char c : triple)
        out += (c >= 'a' && c <= 'z') ? char(c - 'a' + 'A')
             : ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) ? c : '_';
    return out + "_" + std::string(key);
}

// The refusal of a runner that is not enabled (R1, design 2026-11-15 §5.1):
// what it needs, and the two ways of enabling it. The token is the one a
// program reads (docs/50).
std::string not_enabled_message(const RunnerChoice& c) {
    std::string needs;
    for (auto const& r : c.requires_) needs += (needs.empty() ? "" : ", ") + r;
    const std::string what = c.name.empty()
        ? std::format("{} runs through a runner that is not enabled", c.tripleKey)
        : std::format("the runner '{}' of {} is not enabled", c.name, c.tripleKey);
    std::string out = what + " [runner-not-enabled]";
    if (!needs.empty()) out += std::format("\n  it needs: {} (installed on first use)", needs);
    if (c.name.empty()) {
        out += std::format("\n  enable:   [target.{}] runner = true   # mcpp.toml, or config.toml "
                           "for this machine", c.tripleKey);
        if (!c.platform.empty())
            out += std::format("\n            [target.'cfg(platform = \"{}\")'] runner = true   # every row of "
                               "the platform", c.platform);
        out += std::format("\n  once:     {}=true mcpp run --target {}",
                           target_variable(c.tripleKey, "RUNNER_ENABLED"), c.tripleKey);
    } else {
        out += std::format("\n  enable:   [target.{}.runners] {} = {{ enabled = true }}   # mcpp.toml, or "
                           "config.toml for this machine", c.tripleKey, c.name);
        out += std::format("\n  once:     mcpp run --target {} --runner {}", c.tripleKey, c.name);
    }
    return out;
}

// The refusal of a template whose place this build does not have.
std::string unplaced_message(const RunnerChoice& c) {
    return std::format(
        "the runner of '{}' names {}, and this build has no such place: `{{sysroot}}` is the base "
        "the target is linked against, `{{pkg:<name>}}` a package of the runner's `requires`",
        c.tripleKey, c.unplaced);
}

// What a run or a test does about `missing`: installs each through the channel
// a toolchain pin uses, with the same consent. Empty: all stand.
std::string install_runner_packages(const RunnerChoice& c) {
    for (auto const& ref : c.missing)
        if (auto dir = mcpp::build::package_root(ref, true); !dir)
            return std::format("the runner of '{}' is installed from {}, and {}", c.tripleKey, ref,
                               dir.error());
    return {};
}

// The stated runner exists for other hosts (`runner.hosts`): a refusal for
// the reach says so, since the reader finds a runner in the platform's data.
std::string other_hosts_note(const RunnerChoice& c) {
    if (c.otherHosts.empty()) return {};
    std::string hosts;
    for (auto const& h : c.otherHosts) hosts += (hosts.empty() ? "" : ", ") + h;
    return std::format("\n       The runner stated for {} exists for {}, not for this {} host (runner.hosts).",
                       c.tripleKey, hosts,
                       std::format("{}-{}", mcpp::toolchain::platform::name(),
                                                          mcpp::toolchain::platform::host_arch));
}
std::optional<std::string> unreachable_execution(const mcpp::build::BuildContext& ctx,
                                                 const RunnerChoice& c, bool noRunner) {
    auto why = unreachable_execution(ctx, c.tripleKey, noRunner, !c.tmpl.empty());
    if (why) *why += other_hosts_note(c);
    return why;
}

// ONE READER FOR FOUR SLOTS, PARAMETERISED BY THE SLOT.
//
// `run`, `flash`, `monitor` and `debug` resolve identically: a dependency
// supplies a template, the project may override it on the same axis, the
// override is reported, and the canonical triple spelling is the lookup key.
// Every one of those four facts was learned the hard way for `runner` alone
// (#544, and the macOS `arm64-apple-darwin24.6.0` mismatch measured on CI).
// Copying the function three times would copy the four facts three times and
// let them drift apart — the shape this file's own header warns about.
//
// `which` selects the slot; everything else is shared.
RunnerChoice choose_device_action(const BuildContext& ctx,
                                  std::string_view which,
                                  bool noRunner = false,
                                  // `--runner <name>` typed: naming a runner
                                  // enables it for this run (R1).
                                  bool named = false) {
    RunnerChoice c;
    const bool isDefault = which.empty();
    c.name = std::string(which);
    const auto ft = mcpp::toolchain::triple::parse(ctx.tc.targetTriple);
    if (ft) c.freestanding = ft->is_freestanding();
    c.tripleKey = ft ? ft->str() : ctx.tc.targetTriple;
    if (ctx.plan.platform.active) {
        const auto& pkg = ctx.plan.platform.package;
        c.platform = mcpp::manifest::platform::platform_name(pkg.substr(pkg.rfind('.') + 1));
    }
    // THE STATEMENT PREPARE MERGED (SPEC-013 §4.5): the platform's runner, a
    // build program's (`mcpp::runner`), this machine's, the project's
    // `[target.<selector>]` (a cfg selector as well as a triple, whichever
    // spelling), the environment's -- the later replacing the earlier. The
    // project overriding what a dependency supplied is reported.
    auto const& pf = ctx.plan.platform.fields;
    auto overrides_program = [&](const mcpp::manifest::platform::Origin& o, bool programHad) {
        using T = mcpp::manifest::platform::Tier;
        return programHad && (o.tier == T::Manifest || o.tier == T::Config || o.tier == T::Env);
    };
    // A RUNNER THAT IS NOT ENABLED IS NOT SETTLED (R1): its packages are
    // what its first use would install, and nothing is installed for it.
    // A runner that does not reach the artifact from this machine (`host =
    // "same-arch"` and another architecture) is not offered for enabling: the
    // run is refused for the reach (`unreachable_execution`).
    auto take = [&](const mcpp::manifest::platform::Runner& r) {
        c.requires_ = r.requires_;
        const bool reaches = !ft || mcpp::platform::runner_reach(r, ft->arch, mcpp::toolchain::platform::host_arch,
                                                                 !ctx.runUnder.empty(), noRunner)
                                        != mcpp::platform::RunnerReach::Refused;
        c.notEnabled = !r.enabled && !named && reaches;
        if (!c.notEnabled) settle_runner_places(ctx, c, r.requires_);
    };
    if (isDefault) {
        if (pf.runner.set && !runner_exists_here(pf.runner)) {
            c.otherHosts = pf.runner.hosts;
        } else if (pf.runner.set) {
            c.tmpl = pf.runner.cmd;
            c.fromManifest = overrides_program(pf.runner.origin,
                                               !ctx.manifest.buildConfig.runner.empty());
            c.testEnv = pf.runner.testEnv;
            c.notRunExit = pf.runner.notRunExit;
            take(pf.runner);
        }
    } else if (auto it = pf.runners.find(std::string(which));
               it != pf.runners.end() && it->second.set && !runner_exists_here(it->second)) {
        c.otherHosts = it->second.hosts;
    } else if (it != pf.runners.end() && it->second.set) {
        c.tmpl = it->second.cmd;
        auto nr = ctx.manifest.buildConfig.namedRunners.find(std::string(which));
        c.fromManifest = overrides_program(it->second.origin,
                                           nr != ctx.manifest.buildConfig.namedRunners.end());
        c.longLived = it->second.longlived;
        c.testEnv = it->second.testEnv;
        c.notRunExit = it->second.notRunExit;
        take(it->second);
    }
    // AND THE TOOLCHAIN'S OWN ANSWER, WHEN NOTHING ABOVE GAVE ONE.
    //
    // The last source. A project's `[target.<selector>] runner`, a platform's
    // and a package's `mcpp::runner(...)` all outrank it, because they are
    // statements about THIS program; the payload's is a statement about
    // everything its compiler produces. Measured 2026-09-12 in a sandbox with
    // no `node` on PATH: an Emscripten artefact built correctly and then
    // stopped at `#!/usr/bin/env node`, while the node the payload had
    // declared sat in its store. See `PayloadDescriptor::runner`.
    //
    // The run slot only. `flash`, `monitor` and `debug` name actions a board
    // package owns, and a compiler has no opinion about them.
    if (isDefault && c.tmpl.empty()) {
        c.tmpl = mcpp::toolchain::payload_default_runner(ctx.tc.binaryPath);
        c.fromPayload = !c.tmpl.empty();
    }
    // `--no-runner` is the operator on THIS host stating a host fact the
    // manifest cannot carry: the triple is native here. On a freestanding
    // target that leaves nothing to execute, and the caller's existing
    // no-runner error is the correct answer.
    if (noRunner && !c.tmpl.empty()) { c.tmpl.clear(); c.testEnv.clear(); c.ignored = true; c.notEnabled = false; }
    return c;
}

RunnerChoice choose_runner(const BuildContext& ctx, bool noRunner) {
    return choose_device_action(ctx, std::string_view{}, noRunner);
}
RunnerChoice choose_runner(const BuildContext& ctx) {
    return choose_device_action(ctx, std::string_view{}, false);
}

// HOW `mcpp run` AND `mcpp test` WOULD START THE TARGET'S ARTIFACT HERE, as
// `mcpp self env --target` reports it (SPEC-013 §10, §16), read from the
// helpers the two commands use and building nothing: the program the runner's
// first word resolves to and its architecture (another architecture's runner,
// for an execution host, is located where the first run builds it), the
// execution host's program, and the reason runs are refused on this machine.
export struct RunnerOnThisMachine {
    std::string program;           // empty: not found
    std::string arch;              // the architecture `program` is built for
    bool        built = true;      // false: built by the first run
    std::string runUnderProgram;   // `run_under`'s program; empty: none, or not found
    std::string refusal;           // non-empty: runs are refused here, and why
};

nlohmann::json launch_configuration(const BuildContext& ctx) {
    auto runners = nlohmann::json::array();
    for (const auto& [name, entry] : ctx.plan.platform.fields.runners)
        if (!entry.cmd.empty()) runners.push_back(name);
    return {{"triple", ctx.tc.targetTriple}, {"profile", ctx.profile},
            {"platform", nlohmann::json::parse(mcpp::platform::to_json(ctx.plan.platform), nullptr, false)},
            {"runners", std::move(runners)}};
}

export RunnerOnThisMachine runner_on_this_machine(const BuildContext& ctx) {
    RunnerOnThisMachine out;
    const auto choice = choose_runner(ctx);
    out.arch = std::string(mcpp::toolchain::platform::host_arch);
    if (choice.notEnabled) {
        out.refusal = not_enabled_message(choice);
        return out;
    }
    if (auto why = unreachable_execution(ctx, choice, false)) out.refusal = *why;
    if (!ctx.runUnder.empty()) {
        auto host = locate_run_under(ctx, choice.tripleKey);
        if (!host.error.empty()) out.refusal = host.error;
        else out.runUnderProgram = host.prefix.front();
    }
    if (choice.tmpl.empty()) return out;
    auto found = mcpp::build::runner_lookup::locate(
        choice.tmpl.front(), ctx.xlingsDepBinDirs, mcpp::invocation::get("PATH").value_or(""));
    auto tool = runner_tool(ctx, choice.tmpl.front(), choice.tripleKey, false, /*build=*/false);
    if (!tool) {
        out.refusal = tool.error();
        return out;
    }
    if (*tool) {
        found.program = (*tool)->program;
        out.arch = (*tool)->arch;
        std::error_code ec;
        out.built = std::filesystem::is_regular_file((*tool)->program, ec);
    }
    if (found.program) out.program = found.program->generic_string();
    return out;
}

// The capacity number, printed because capacity is the constraint.
//
// After `Finished`, not instead of it: the build succeeded either way, and a
// size line that replaced the outcome would be a different kind of message.
// Silent on every hosted target and whenever the tool is absent — an
// informational line has no standing to fail a build.
//
// The `Entry` line beside it (design 2026-10-26 §24.4 item 10) says where an
// image is entered and who said so, for an image whose entry was stated.
void report_freestanding_size(const BuildContext& ctx) {
    auto ft = mcpp::toolchain::triple::parse(ctx.tc.targetTriple);
    if (!ft || !ft->is_freestanding()) return;
    auto tool = mcpp::freestanding::resolve_size_tool(ctx.tc.binaryPath);
    for (auto const& lu : ctx.plan.linkUnits) {
        if (lu.kind != mcpp::build::LinkUnit::Binary) continue;
        auto art = ctx.outputDir / lu.output;
        std::error_code ec;
        if (!std::filesystem::exists(art, ec)) continue;
        if (!lu.start.empty())
            mcpp::ui::info("Entry", std::format("{}  {}  ({})", lu.targetName, lu.start, lu.startFrom));
        if (tool.empty()) continue;
        // An argument vector rather than a `2>/dev/null` command string,
        // which cmd.exe cannot open on a Windows host.
        auto out = mcpp::run::capture_stdout(
            {tool.string(), art.string()});
        if (out.exit_code != 0 && out.output.empty()) continue;
        auto s = mcpp::freestanding::parse_size_output(out.output);
        if (!s) continue;
        mcpp::ui::info("Size", std::format(
            "{}  text {}  data {}  bss {}  total {}",
            lu.targetName, s->text, s->data, s->bss,
            mcpp::freestanding::size_total(*s)));
    }
}

// The raw output of the last failed ninja run of this process, for the
// diagnostics of the result record (the fast path's failure is reported when
// it happens, before the record is written).
std::string& failed_output() {
    static std::string out;
    return out;
}

// THE ARTIFACTS OF A PLAN, AS THE RESULT RECORD STATES THEM (design 2026-10-26
// §5.2, §5.3). A program of this package carries its launch: the argv and the
// environment `mcpp run` would give it -- what mcpp injects (the loader path,
// the subos's declarations), not the caller's environment. A program that a
// runner or an execution host wraps carries only `via`, and
// `mcpp run --print-launch --format json` resolves that one.
std::vector<mcpp::build::result::Artifact> result_artifacts(const BuildContext& ctx) {
    namespace res = mcpp::build::result;
    std::vector<res::Artifact> out;
    const bool wrapped = !choose_runner(ctx).tmpl.empty();
    std::vector<std::pair<std::string, std::string>> env;
    if (auto [k, v] = compute_run_env(ctx.plan); !k.empty() && !v.empty()) env.emplace_back(k, v);
    for (auto& kv : compute_subos_env(ctx.plan)) env.push_back(std::move(kv));
    for (auto const& lu : ctx.plan.linkUnits) {
        std::string kind;
        switch (lu.kind) {
            case LinkUnit::Binary:        kind = "bin"; break;
            case LinkUnit::TestBinary:    kind = "test"; break;
            case LinkUnit::SharedLibrary: kind = "shared"; break;
            case LinkUnit::StaticLibrary: kind = "static"; break;
            default: continue;
        }
        res::Artifact a{lu.targetName, kind, ctx.outputDir / lu.output, std::nullopt, std::nullopt};
        if (!lu.entryFrom.empty() || !lu.start.empty() || lu.noProgramStart)
            a.entry = res::Entry{lu.entryFrom, lu.start, lu.startFrom, lu.noProgramStart};
        // An image with no program start (mcpp#981) has no launch: its host
        // enters it through its exports.
        if (lu.kind == LinkUnit::Binary && lu.artifactOf.empty() && !lu.noProgramStart) {
            res::Launch l;
            l.cwd = ctx.projectRoot.generic_string();
            if (!ctx.runUnder.empty()) l.via = "run_under";
            else if (wrapped) l.via = "runner";
            else {
                l.argv = {a.path.string()};
                l.env = env;
            }
            a.launch = std::move(l);
        }
        out.push_back(std::move(a));
    }
    return out;
}

mcpp::build::result::Record start_record(const BuildContext& ctx) {
    auto r = mcpp::build::result::begin(ctx.projectRoot, ctx.outputDir);
    if (!ctx.planStateDir.empty()) r.planDir = ctx.plan.state_dir();
    r.command = mcpp::build::dirlock::command();
    r.pid = mcpp::build::dirlock::process_id();
    r.triple = ctx.tc.targetTriple;
    r.profile = ctx.profile;
    r.platform = mcpp::platform::to_json(ctx.plan.platform);
    r.hostPlatform = mcpp::platform::to_json(ctx.hostPlatform);
    if (auto const& s = ctx.targetSelection; !s.request.empty())
        r.target = nlohmann::json{ {"request", s.request}, {"identity", s.identity},
                                   {"provider", s.provider}, {"priority", s.priority},
                                   {"fallback", s.fallback} }.dump();
    mcpp::build::result::write(r);
    mcpp::build::result::emit("plan", {{"configuration", {
        {"triple", r.triple}, {"profile", r.profile}, {"fingerprint", r.fingerprint},
        {"outputDir", r.outputDir.generic_string()},
        {"platform", nlohmann::json::parse(r.platform, nullptr, false)},
        {"hostPlatform", nlohmann::json::parse(r.hostPlatform, nullptr, false)},
        {"target", nlohmann::json::parse(r.target, nullptr, false)}}}});
    return r;
}

// Ends the record: `ok` with the artifacts, or `failed` with the diagnostics
// read from the failed output. Each artifact and diagnostic is also an event.
void finish_record(mcpp::build::result::Record& r, bool ok, std::string_view failure,
                   std::vector<mcpp::build::result::Artifact> artifacts) {
    namespace res = mcpp::build::result;
    r.finishedAt = res::now_ms();
    r.status = ok ? "ok" : "failed";
    if (ok) r.artifacts = std::move(artifacts);
    else r.diagnostics = res::parse_compiler_diagnostics(failure);
    std::error_code ec;
    if (std::filesystem::exists(r.outputDir / "compile_commands.json", ec))
        r.compileDatabase = r.outputDir / "compile_commands.json";
    res::write(r);
    if (res::events_enabled()) {
        auto json = res::to_json(r);
        // Several legs at once: each event names its leg (SPEC-015 §3.5).
        auto with_leg = [&](nlohmann::json fields) {
            if (res::legs()) fields["triple"] = r.triple;
            return fields;
        };
        for (auto const& d : json["diagnostics"]) res::emit("diagnostic", with_leg({{"diagnostic", d}}));
        for (auto const& a : json["artifacts"]) res::emit("artifact", with_leg({{"artifact", a}}));
    }
}

// THE END OF A BUILD THAT SUCCEEDED: its products are placed under the paths
// people name (mcpp.build.products), the record says where, and `Finished`
// names them. A product that cannot be placed fails the build, whose product
// paths would otherwise show an earlier one.
bool finish_with_products(mcpp::build::result::Record& r, std::vector<mcpp::build::result::Artifact> artifacts) {
    const auto state = r.planDir.empty() ? r.outputDir : r.planDir;
    if (auto placed = mcpp::build::products::publish(r.projectRoot, r.outputDir, state); !placed) {
        mcpp::ui::error(placed.error());
        finish_record(r, false, placed.error(), {});
        return false;
    }
    const mcpp::build::products::Paths paths(r.outputDir, state);
    std::vector<std::filesystem::path> named;
    for (auto& a : artifacts) {
        a.productPath = paths.of(a.path);
        if (!a.productPath.empty() && a.kind != "test") named.push_back(a.productPath);
    }
    mcpp::build::progress::note_products(named);
    finish_record(r, true, {}, std::move(artifacts));
    return true;
}

// How a program is named to the reader who asked to run it: its product path,
// or the file itself where it was not placed.
std::string shown_program(const std::filesystem::path& project, const std::filesystem::path& outputDir,
                          const std::filesystem::path& stateDir, const std::filesystem::path& exe,
                          const mcpp::ui::PathContext& ctx) {
    const auto placed = mcpp::build::products::Paths(outputDir, stateDir).of(exe);
    return mcpp::ui::shorten_path(placed.empty() ? exe : (project / placed).make_preferred(), ctx);
}

// A fast path replays the graph the record's full build planned, so the
// artifacts are that build's; the record is restated with this run's status.
struct FastRecord {
    mcpp::build::result::Record record;
    std::vector<mcpp::build::result::Artifact> artifacts;
};
// `stateDir`: the plan's directory, `outputDir` for a plan without one; the
// previous record read is the plan's, which another plan's build leaves alone.
FastRecord fast_path_begin(const std::filesystem::path& projectRoot,
                           const std::filesystem::path& outputDir,
                           const std::filesystem::path& stateDir) {
    namespace res = mcpp::build::result;
    FastRecord f;
    auto previous = res::read(stateDir);
    f.record = res::begin(projectRoot, outputDir);
    if (stateDir != outputDir) f.record.planDir = stateDir;
    f.record.command = mcpp::build::dirlock::command();
    f.record.pid = mcpp::build::dirlock::process_id();
    if (previous) {
        f.record.triple = previous->triple;
        f.record.profile = previous->profile;
        f.record.platform = previous->platform;
        f.record.hostPlatform = previous->hostPlatform;
        f.record.target = previous->target;
        f.artifacts = std::move(previous->artifacts);
    }
    res::write(f.record);
    res::emit("plan", {{"configuration", {
        {"triple", f.record.triple}, {"profile", f.record.profile},
        {"fingerprint", f.record.fingerprint}, {"outputDir", f.record.outputDir.generic_string()},
        {"platform", nlohmann::json::parse(f.record.platform, nullptr, false)},
        {"hostPlatform", nlohmann::json::parse(f.record.hostPlatform, nullptr, false)},
        {"target", nlohmann::json::parse(f.record.target, nullptr, false)}}}});
    return f;
}
// Whether the products were placed; true for a build that failed, whose status
// the caller has.
bool fast_path_end(FastRecord& f, bool ok) {
    if (ok) return finish_with_products(f.record, std::move(f.artifacts));
    finish_record(f.record, false, failed_output(), {});
    return true;
}

// THE C++ ISLAND, VERIFIED ON WHAT THE LINK PRODUCED (design 2026-10-26
// §6.3, conditions 4–6; mcpp.build.cxx_runtime). Every C++ image of the plan:
// its objects from the island packages, its dynamic imports, and the
// libraries it needs. A failed condition is a build error: the image links,
// and then catches the wrong exceptions or none (mcpp#838).
std::optional<std::string> verify_cxx_island(const BuildContext& ctx) {
    namespace rt = mcpp::build::cxx_runtime;
    const auto& plan = ctx.plan;
    if (!plan.cxxIsland) return std::nullopt;
    rt::ImageCheck check;
    check.own = rt::runtime_of_stdlib(plan.cxxIsland->own);
    check.foreign = rt::runtime_of_stdlib(plan.cxxIsland->foreign);
    // The island's objects are what its packages' `role = "object"` actions
    // produced -- a second compiler's output, built against the other runtime.
    // Its packages' own sources were compiled by this build's compiler against
    // this build's headers, and are not.
    for (auto const& a : plan.actions) {
        if (a.role != mcpp::manifest::BuildAction::Role::Object) continue;
        if (std::ranges::find(plan.cxxIsland->packages, a.packageName) == plan.cxxIsland->packages.end())
            continue;
        for (auto const& o : a.outputs) {
            std::filesystem::path p(o);
            check.islandObjects.push_back(p.is_absolute() ? p : plan.outputDir / p);
        }
    }
    for (auto const& d : plan.runtimeLibraryDirs) check.searchDirs.push_back(d);
    const auto words = mcpp::manifest::flag_words(plan.manifest.buildConfig.ldflags);
    for (std::size_t i = 0; i < words.size(); ++i) {
        if (words[i] == "-L" && i + 1 < words.size()) check.searchDirs.emplace_back(words[++i]);
        else if (words[i].starts_with("-L") && words[i].size() > 2) check.searchDirs.emplace_back(words[i].substr(2));
    }
    std::error_code ec;
    for (auto const& lu : plan.linkUnits) {
        if (lu.kind == LinkUnit::StaticLibrary || !mcpp::build::link_unit_holds_cxx(plan, lu)) continue;
        check.image = plan.outputDir / lu.output;
        if (!std::filesystem::exists(check.image, ec)) continue;
        if (auto why = rt::verify_image(check)) return why;
    }
    return std::nullopt;
}

export int run_build_plan(BuildContext& ctx, bool no_cache,
                   std::string_view targetOverride = "") {
    // `--cache=off` means a cold build: no global cache, and target/ cleared —
    // which is exactly what `--no-cache` has always done, hence the alias.
    const bool coldBuild = no_cache || ctx.cacheMode == CacheMode::Off;
    // `--cache off` holds the directory alone (§3.7.1); `--no-cache` beside an
    // explicit `--cache` does not, and the plans that share the directory
    // keep what they build in it.
    if (coldBuild && !ctx.planStateDir.empty()) {
        mcpp::diag::degraded("build/cold",
                             "--no-cache was given with --cache, and this build shares its directory with other plans",
                             "only this plan's own state is cleared; `--cache off` clears the whole directory");
        std::error_code ec;
        for (auto const& e : std::filesystem::directory_iterator(ctx.plan.state_dir(), ec)) {
            const auto name = e.path().filename();
            if (name == ".mcpp-plan.lock" || name == ".mcpp-plan.lock.owner" || name == "uses.list") continue;
            std::error_code rec;
            std::filesystem::remove_all(e.path(), rec);
        }
    } else if (coldBuild) {
        // Everything but the directory's records and its lock: the records
        // (written by the plan, for this configuration) are what the next build
        // reads to tell that the compiler or the base changed, and without them
        // it would reuse what another compiler built in this directory.
        std::error_code ec;
        for (auto const& e : std::filesystem::directory_iterator(ctx.outputDir, ec)) {
            const auto name = e.path().filename().string();
            if (name == "lineage" || name == "toolchain" || name == "fingerprint" || name == "payloads" || name == "uses.list"
                || mcpp::build::dirlock::of_holds(name))
                continue;
            std::error_code rec;
            std::filesystem::remove_all(e.path(), rec);
        }
        // The graph names the directory's link to this engine (design §17,
        // W1), which the line above removed with everything else: made again,
        // as the link spec below is, or every step of a cold build fails on a
        // `mcpp` that is not there.
        if (!ctx.plan.engine.empty())
            ctx.plan.engine = mcpp::build::graph_engine::place(ctx.plan.engine);
    }
    // Said before the build rather than as a link that fails for want of
    // space (mcpp#874: `final link failed: No space left on device`). The
    // threshold is what this configuration's last build took from the file
    // system (`.mcpp-written`, the free space before it less the free space
    // after it), a quarter more, and never less than 2 GiB: a workspace whose
    // build writes 20 GB is told before it starts, not at its link.
    std::uintmax_t freeBefore = 0;
    {
        std::error_code sec;
        freeBefore = std::filesystem::space(ctx.outputDir.parent_path(), sec).available;
        std::uintmax_t lastWritten = 0;
        if (std::ifstream in(ctx.outputDir / ".mcpp-written"); in) in >> lastWritten;
        const std::uintmax_t threshold = std::max<std::uintmax_t>(2ull << 30, lastWritten + lastWritten / 4);
        if (!sec && freeBefore < threshold)
            mcpp::diag::warning("build", std::format(
                "{} free where this build writes ({}), and its last build took {}. `mcpp clean "
                "--stale` removes the build directories no configuration uses, and `mcpp cache gc "
                "--older-than 30d` the cache entries none has used",
                mcpp::bmi_cache::human_bytes(freeBefore), ctx.outputDir.parent_path().string(),
                mcpp::bmi_cache::human_bytes(lastWritten)));
        if (sec) freeBefore = 0;
    }

    // The generated `*link:` spec lives in the output directory, and the line
    // above is allowed to delete that directory. prepare wrote the file before
    // this point, so a cold build reached ninja with a link command naming a
    // spec that no longer existed -- `g++: fatal error: cannot read spec file`,
    // on every `--no-cache` build with gcc.
    //
    // Regenerating here rather than reordering: the invariant worth holding is
    // "the spec exists when ninja runs", and stating it as an invariant
    // survives the next thing that clears target/ (a user with `rm -rf`, for
    // one). The write is idempotent, so the warm path costs one stat.
    if (!ctx.plan.gccCleanSpecs.empty()) {
        std::error_code ec;
        if (!std::filesystem::exists(ctx.plan.gccCleanSpecs, ec))
            ctx.plan.gccCleanSpecs = mcpp::toolchain::write_clean_link_specs(
                ctx.tc.binaryPath, ctx.outputDir);
    }

    auto be = mcpp::build::make_ninja_backend();

    // M5.0: print "Inferred" banner when defaults / target inference fired.
    for (auto& note : ctx.manifest.inferredNotes) {
        mcpp::ui::status("Inferred", note);
    }
    // A plan of one workspace member reports what was inferred about the
    // member, as its own build did (§15).
    if (ctx.workspaceMembers.size() == 1)
        for (auto& note : ctx.workspaceMembers.front().manifest.inferredNotes)
            mcpp::ui::status("Inferred", note);

    // The packages are no longer announced before ninja runs: each package's
    // line is written when its outcome is known, with that outcome (build
    // progress design 2026-09-29, §4.2). The plan names them
    // (`BuildPlan::packages`), and a dependency served from the global cache
    // states how many units that saved, as the `Cached` line did: a number
    // that has to match the edges ninja actually skips cannot be quietly
    // wrong, where the bare word was printed for three months over full
    // recompiles.
    mcpp::build::progress::programs_done();

    // The job count, the stale-token reclaim and the report are the backend's
    // (pack drive and selection design 2026-10-01, A1, A2): every command's
    // drive takes them from the plan and the open report.
    mcpp::build::BuildOptions opts;
    auto record = start_record(ctx);
    auto r = be->build(ctx.plan, opts);
    if (!r) {
        // A failed step was reported when it failed; what follows is the
        // advice that reads the whole output.
        if (!r.error().reported) mcpp::ui::error(r.error().message);
        mcpp::ui::block(r.error().diagnosticOutput);
        finish_record(record, false,
                      r.error().rawOutput + "\n" + r.error().diagnosticOutput, {});
        return 1;
    }

    if (auto why = verify_cxx_island(ctx)) {
        mcpp::ui::error(*why);
        finish_record(record, false, *why, {});
        return 1;
    }

    // Populate the global cache for deps that did NOT hit.
    mcpp::build::populate_dependency_cache(ctx);

    // P1.5: warn if the configuration changed from the last build (explains a full build).
    // Compared against the entry for the SAME profile: the profile is now a
    // fingerprint input, so a dev↔release switch always changes the fp. That is
    // exactly what the user asked for, and warning about it turns a useful
    // signal ("something you didn't expect invalidated your build dir") into
    // noise on every profile switch.
    {
        auto entries = read_build_cache(ctx.projectRoot);
        for (auto& e : entries) {
            if (e.targetTriple == targetOverride && e.profile == ctx.profile
                && e.cacheMode == cache_mode_name(ctx.cacheMode)
                && e.selection == ctx.workspaceRequest && e.group == ctx.workspaceGroup
                && !e.fingerprint.empty()) {
                // A directory is a configuration's lineage (2026-11-12 §17): a
                // new mcpp or compiler continues in it, and only a changed
                // configuration builds in another. One that a build took over
                // is gone, and nothing was rebuilt in full.
                const std::filesystem::path was(e.outputDir);
                std::error_code wec;
                if (was != ctx.outputDir && std::filesystem::exists(was / "lineage", wec)) {
                    auto lines = [](const std::filesystem::path& f) {
                        std::ifstream in(f);
                        std::vector<std::string> out;
                        for (std::string l; std::getline(in, l);) out.push_back(l);
                        return out;
                    };
                    const auto before = lines(was / "lineage"), after = lines(ctx.outputDir / "lineage");
                    std::string what;
                    for (std::size_t i = 0; i < before.size() && i < after.size(); ++i)
                        if (before[i] != after[i]) {
                            const auto sp = after[i].find(' ');
                            what += std::format("{}{} {} → {}", what.empty() ? "" : ", ",
                                                after[i].substr(0, sp), before[i].substr(sp + 1),
                                                after[i].substr(sp + 1));
                        }
                    // The size of the directory left beside it (mcpp#927, 2026-11-12
                    // §18 P6): what the reader decides about, with the command.
                    // Under the relaxed level the sweep after this build
                    // removes it.
                    const bool goes = ctx.reproducibility == mcpp::build::reproducibility::Level::Relaxed;
                    mcpp::diag::warning("build", std::format(
                        "the configuration changed{}: {} is built in full beside {} ({}){}",
                        what.empty() ? std::string{} : " (" + what + ")",
                        ctx.outputDir.filename().string(), was.filename().string(),
                        mcpp::bmi_cache::human_bytes(mcpp::bmi_cache::dir_size(was)),
                        goes ? "" : "; `mcpp clean --stale` drops it once no build uses it"));
                }
                break;
            }
        }
    }

    // P0: save build cache for fast-path on next invocation. A strict build is
    // not recorded: its inputs are checked by every build, and a request under
    // another level that replayed its graph would get products without the
    // paths a debugger reads.
    if (!coldBuild && !r->ninjaProgram.empty()
        && ctx.reproducibility != mcpp::build::reproducibility::Level::Strict) {
        auto fpHex = ctx.outputDir.filename().string();
        auto runTargets = compute_run_targets(ctx.plan);
        auto [runEnvKey, runEnvValue] = compute_run_env(ctx.plan);
        write_build_cache(ctx.projectRoot, ctx.outputDir, r->ninjaProgram,
                          std::string(targetOverride), fpHex,
                          r->runtimeEnvKey.empty() ? "-" : r->runtimeEnvKey,
                          r->runtimeEnvValue,
                          std::move(runTargets), runEnvKey, runEnvValue,
                          ctx.profile, std::string(cache_mode_name(ctx.cacheMode)),
                          ctx.plan.runtimeBinding,
                          ctx.depSourceRoots,
                          // #544: the run fast path declines an entry whose
                          // target has a runner declared — see the field.
                          !choose_runner(ctx).tmpl.empty() || !ctx.runUnder.empty(),
                          // …and one written by a build that left a run-tier
                          // tool uninstalled, for the same reason.
                          ctx.runTierPending,
                          // The feature set these artefacts were built with:
                          // the entry is matched on it, because the output
                          // directory is keyed on a fingerprint that includes
                          // it and the entry was not.
                          normalize_features(ctx.activeFeatureRequest),
                          // The toolchain request, so a later `--toolchain` or
                          // a changed machine default declines the fast path.
                          toolchain_request_identity(ctx.projectRoot),
                          // The xlings payloads it read, so a removed one
                          // declines the fast path (#716).
                          [&] {
                              std::vector<std::string> v;
                              for (auto const& p : ctx.xlingsPayloads)
                                  v.push_back(p.generic_string());
                              return v;
                          }(),
                          ctx.workspaceRequest, ctx.workspaceGroup,
                          ctx.plan.rootCompileDb,
                          // The front of the PATH `mcpp run` gives its program.
                          [&] {
                              std::vector<std::string> v;
                              for (auto const& d : child_path_dirs(ctx, Child::Run))
                                  v.push_back(d.generic_string());
                              return v;
                          }(),
                          ctx.planStateDir);
    }

    // The one place the --strict policy is settled. Degradations reported by
    // the backend (e.g. a toolchain/platform combination that cannot emit a
    // depfile, #257) are discovered during emission, so this has to come
    // after the build rather than at the end of prepare_build. Without this
    // call the whole diag channel would report and then be ignored — the
    // exact failure mode it exists to prevent.
    if (!mcpp::diag::flush(ctx.strict)) {
        finish_record(record, false, {}, {});
        return 1;
    }
    if (!finish_with_products(record, result_artifacts(ctx))) return 1;

    // The descriptor reads the level the compile realised, from the one
    // function `compute_flags` spells it from (#694), and from the plan's
    // manifest, which `compute_flags` reads. It once read the declared level
    // while the compile used another, and said `[optimized]` over `-Og`. The
    // step record's header carries the same value for the fast path.
    mcpp::build::progress::note_sources(ctx.plan.state_dir());
    mcpp::build::progress::finished(
        ctx.profile, mcpp::build::profile_descriptor(ctx.plan.manifest.buildConfig));
    report_freestanding_size(ctx);
    // What this build took from the file system, for the next one's warning.
    if (freeBefore) {
        std::error_code sec;
        const auto freeAfter = std::filesystem::space(ctx.outputDir.parent_path(), sec).available;
        if (!sec && freeAfter < freeBefore)
            std::ofstream(ctx.outputDir / ".mcpp-written", std::ios::trunc) << (freeBefore - freeAfter) << '\n';
    }
    mcpp::bmi_cache::collect_unused_entries();
    return 0;
}

// ─── P0 fast-path: skip prepare_build when build.ninja is fresh ──────
//
// On a successful build, we write `target/.build_cache` containing the
// outputDir path. On the next invocation, if build.ninja in that dir
// is newer than all source files and mcpp.toml, we invoke ninja directly
// without re-running the scanner, make_plan, or emit phases.
//
// This reduces no-change builds from ~10s to <0.5s.

// mcpp#225: is any tracked source file under `projectRoot` newer than
// `ninjaTime`? Shared by try_fast_build's and try_fast_run's freshness
// gates. Uses expand_glob's bounded ("src" prefix) + vcs/build-dir-excluded
// walk instead of a hand-rolled recursive_directory_iterator — the OLD
// staleness check here walked ALL of src/ unfiltered (harmless when src/ is
// the whole tree, but wasteful/wrong the moment a huge unrelated directory
// lives elsewhere under the project root and gets swept in by some other
// caller's broader glob; and it's the same choke-point fix as expand_glob
// itself, see scanner.cppm).
// `extTable` has no default ON PURPOSE. A default would let a future caller
// sweep with the built-in table while the project classifies with a wider one
// — the exact shape of the bug this converge is removing, reintroduced as a
// parameter default. Callers must say where their table came from.
// A PATCH IS AN INPUT OF THE GRAPH (design 2026-11-02 §14.1): a changed patch
// is another variant, with another source tree, so the graph a recorded build
// replays is not the graph it asks for. The patches a manifest's dependency
// edges carry are compared with the build file, as the manifest itself is; a
// manifest that names no patch costs a read of its text and nothing more.
bool patches_newer_than(const std::filesystem::path& manifestPath,
                        std::filesystem::file_time_type ninjaTime) {
    std::error_code ec;
    {
        std::ifstream in(manifestPath, std::ios::binary);
        if (!in) return false;
        const std::string text((std::istreambuf_iterator<char>(in)), {});
        if (text.find("patches") == std::string::npos) return false;
    }
    auto m = mcpp::manifest::load(manifestPath, {.insideWorkspace = true});
    if (!m) return true;   // prepare_build reports it
    for (auto const* deps : {&m->dependencies, &m->devDependencies, &m->buildDependencies})
        for (auto const& [name, spec] : *deps)
            for (auto const& patch : spec.patches) {
                auto ft = std::filesystem::last_write_time(patch, ec);
                if (ec || ft > ninjaTime) return true;
            }
    return false;
}

// A project's own path index is read where it is (docs/25), and no edge of
// build.ninja reads it: a descriptor added, edited or removed there changes
// what the plan resolves -- an overlay serves what it holds (mcpp#1080) --
// and the fast path replayed the plan made before the edit. A file or a
// directory newer than the graph falls through to prepare.
bool indices_newer_than(const std::filesystem::path& projectRoot,
                        std::filesystem::file_time_type ninjaTime) {
    const auto manifestPath = projectRoot / "mcpp.toml";
    {
        std::ifstream in(manifestPath, std::ios::binary);
        if (!in) return false;
        const std::string text((std::istreambuf_iterator<char>(in)), {});
        if (text.find("indices") == std::string::npos) return false;
    }
    auto m = mcpp::manifest::load(manifestPath, {.insideWorkspace = true});
    if (!m) return true;   // prepare_build reports it
    std::error_code ec;
    for (auto const& [name, spec] : m->indices) {
        if (!spec.is_local()) continue;
        const auto root = mcpp::config::resolve_project_index_path(projectRoot, spec);
        if (std::filesystem::last_write_time(root, ec) > ninjaTime && !ec) return true;
        ec.clear();
        for (auto it = std::filesystem::recursive_directory_iterator(root, ec);
             !ec && it != std::filesystem::recursive_directory_iterator{}; it.increment(ec))
            if (std::filesystem::last_write_time(it->path(), ec) > ninjaTime) return true;
        ec.clear();
    }
    return false;
}

// A project file of xlings is the environment (`[xlings] subos = { path }`, design 2026-12-18 §5.7):
// the declaration and its lock are read by prepare -- a lock that no longer satisfies the file is
// refused there -- and no edge of build.ninja reads them. The files, and their directory (a lock
// written or removed), newer than the graph fall through to prepare.
bool environment_file_newer_than(const std::filesystem::path& projectRoot,
                                 std::filesystem::file_time_type ninjaTime) {
    const auto manifestPath = projectRoot / "mcpp.toml";
    {
        std::ifstream in(manifestPath, std::ios::binary);
        if (!in) return false;
        const std::string text((std::istreambuf_iterator<char>(in)), {});
        // `subos` is mcpp's own manifest key (`[xlings] subos`), tested before the manifest is read.
        if (text.find("subos") == std::string::npos) return false;  // provider-boundary-ok: a manifest key
    }
    auto m = mcpp::manifest::load(manifestPath, {.insideWorkspace = true});
    if (!m) return true;   // prepare_build reports it
    if (m->xlings.subosFile.empty()) return false;
    const auto declaration = (projectRoot / m->xlings.subosFile).lexically_normal();
    std::error_code ec;
    for (const auto& f : {declaration, declaration.parent_path(),
                          declaration.parent_path() / (declaration.stem().string() + ".lock")}) {
        const auto at = std::filesystem::last_write_time(f, ec);
        if (!ec && at > ninjaTime) return true;
        ec.clear();
    }
    return false;
}

// `named` is what the project's manifest selects as its sources: a file of a
// directory other than `src/` is one, and a new one there has no edge that
// would report it.
bool sources_newer_than(const std::filesystem::path& projectRoot,
                        std::filesystem::file_time_type ninjaTime,
                        const std::vector<std::filesystem::path>& resourceScripts,
                        const std::vector<std::filesystem::path>& named,
                        const mcpp::ExtensionTable& extTable) {
    std::error_code ec;
    if (patches_newer_than(projectRoot / "mcpp.toml", ninjaTime)) return true;
    if (indices_newer_than(projectRoot, ninjaTime)) return true;
    if (environment_file_newer_than(projectRoot, ninjaTime)) return true;
    // The root build.mcpp is a build input too — its directives shape
    // build.ninja (flags, generated/selected sources). A changed program must
    // abandon the fast path and fall through to prepare_build, where the
    // declared-input cache decides whether it actually re-runs. Without this
    // the documented "re-runs when the build.mcpp source itself changes" was
    // unreachable behind a fresh build.ninja.
    if (auto bp = projectRoot / "build.mcpp"; std::filesystem::exists(bp, ec)) {
        auto bt = std::filesystem::last_write_time(bp, ec);
        if (ec || bt > ninjaTime) return true;
    }
    // #359: a GLOB input changes without any existing file's mtime changing —
    // a new .proto appears and every timestamp below is unmoved. The mtime
    // sweep therefore cannot see it, and the fast path would report
    // "Finished dev in 0.00s" while the new file is never generated. Same
    // question as the build.mcpp check above, different kind of input.
    //
    // 2026.9.5.4: the same call now also compares a declared FILE's content and
    // a declared environment variable's value. The sweep below walks sources,
    // so a data file a build program reads is invisible to it for the same
    // reason a new .proto is.
    if (mcpp::build::program_inputs_stale(projectRoot)) return true;
    // mcpp#365: an author-written `.rc` is a third input of the same kind. It
    // is not under src/ and has no C++ extension, so the sweep below cannot see
    // it — and unlike the icon or a header the script includes, editing it can
    // change WHAT THE GRAPH SHOULD BE: the implicit-input set comes from
    // scanning the script, and the "your VERSIONINFO is named by string"
    // diagnostic is produced while scanning. Both happen in prepare_build, so a
    // fresh build.ninja made the edit invisible — the resource itself rebuilt
    // (ninja tracks it), but a newly added `#include "ids.h"` went untracked and
    // the diagnostic never fired again after the first build.
    //
    // Only `files` is swept. `icon` and `extra-inputs` are already ninja
    // implicit inputs and changing them cannot change the shape of the graph,
    // so forcing a full prepare on every icon tweak would buy nothing.
    for (auto const& f : resourceScripts) {
        auto p = f.is_absolute() ? f : (projectRoot / f);
        auto ft = std::filesystem::last_write_time(p, ec);
        if (ec) { ec.clear(); continue; }   // missing → prepare_build reports it
        if (ft > ninjaTime) return true;
    }
    // The one place classification is legitimately re-derived: this runs
    // BEFORE prepare, so there is no plan to read a kind from. It uses the
    // SAME table the scanner will use (this project's manifest), so the two
    // cannot drift — which is exactly what the old hand-written list did.
    //
    // The question here is NOT "did a file change" (ninja answers that) but
    // "could the SHAPE of the graph have changed". A `.ixx` missing from the
    // old list meant a new `import` inside one never invalidated the fast
    // path: ninja recompiled the object, the dyndep edges stayed stale, and
    // nothing reported anything.
    const auto newer = [&](const std::filesystem::path& f) {
        if (!mcpp::affects_graph_shape(mcpp::classify(f, extTable))) return false;
        auto ft = std::filesystem::last_write_time(f, ec);
        return ec || ft > ninjaTime;
    };
    return std::ranges::any_of(mcpp::modgraph::expand_glob(projectRoot, "src/**/*"), newer)
        || std::ranges::any_of(named, newer);
}

// What a dependency's manifest names and the walk of its tree does not reach,
// because it lies outside the tree, in another package's directory or behind a
// link to a directory (mcpp#1169, mcpp#1174). Its library's edges read such a file and its tool's do not: the
// tool is built apart, under the digest that holds the file
// (mcpp.build.source_digest). A package that holds no other package and no link
// to a directory (`apart`: one it holds) and whose manifest writes no `..` names
// nothing beyond its tree, and costs a read of that text.
bool named_beyond_newer_than(const std::filesystem::path& root, bool apart,
                             std::filesystem::file_time_type ninjaTime, const mcpp::ExtensionTable& extTable) {
    namespace fs = std::filesystem;
    if (!apart) {
        std::ifstream in(root / "mcpp.toml", std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), {});
        if (!text.contains("..")) return false;
    }
    const auto m = mcpp::manifest::load(root / "mcpp.toml", {.insideWorkspace = true});
    if (!m) return true;   // prepare_build reports it
    const auto base = root.lexically_normal();
    const auto reached = [&](const fs::path& path) {
        const auto below = path.lexically_normal().lexically_relative(base);
        if (below.empty() || *below.begin() == "..") return false;
        std::error_code ec;
        auto directory = base;
        for (auto const& part : below.parent_path())
            if (directory /= part; fs::exists(directory / "mcpp.toml", ec) || fs::is_symlink(directory, ec)) return false;
        return true;
    };
    const auto newer = [&](const fs::path& f) {
        std::error_code ec;
        if (!mcpp::affects_graph_shape(mcpp::classify(f, extTable))) return false;
        const auto at = fs::last_write_time(f, ec);
        return ec || at > ninjaTime;
    };
    for (auto const& f : mcpp::build::named_sources(root, *m))
        if (!reached(f) && newer(f)) return true;
    for (auto const& directory : mcpp::build::named_header_directories(root, *m))
        for (auto const& f : mcpp::modgraph::expand_glob(directory, "**/*"))
            if (!reached(f) && newer(f)) return true;
    return false;
}

// The same question, asked of a source tree that is not the project's own.
//
// WHY THIS IS NOT COVERED BY THE SWEEP ABOVE, AND WHY NINJA DOES NOT COVER IT
// EITHER. A `path` dependency's translation units are compiled by edges in the
// SAME build.ninja, so an EDIT to one of its existing files is caught: ninja
// rebuilds the object, the link output moves, and `artifact_snapshot_unchanged`
// abandons the fast path afterwards. A NEW FILE has no edge at all. Nothing in
// the graph mentions it, every recorded timestamp is unmoved, and the fast path
// replays a build.ninja that predates it — measured, `mcpp build` printed
// `Finished dev in 0.00s` and the module was never compiled. That is #359's
// shape ("a GLOB input changes without any existing file's mtime changing")
// applied to a directory the original fix did not reach.
//
// It matters most exactly where it is hardest to notice: members of a workspace
// depend on one another by `path`, so for a workspace this is not an edge case
// but the ordinary arrangement.
//
// The dependency's own manifest is swept too. A member that gains a target, a
// `[modules] sources` glob or a `[build]` flag changes what the graph SHOULD
// be, and none of that is visible from its source files' timestamps.
//
// EACH ROOT IS CLASSIFIED BY ITS OWN PACKAGE (#756). Which of a tree's files can
// change the graph depends on the extensions the package that owns the tree
// declares: a provider's `.ixx` is a module interface because the provider says
// so, whatever the consumer declares, and a consumer with only `.cpp` sources
// has no reason to. The sweep used the consumer's table for every root, so an
// edit to the provider's host module was classified as a file of no interest and
// replayed as "no work". The tables are the ones prepare recorded with the root.
export bool dep_sources_newer_than(const std::vector<DepSourceRoot>& depSourceRoots,
                                   std::filesystem::file_time_type ninjaTime) {
    std::error_code ec;
    for (auto const& dep : depSourceRoots) {
        const std::filesystem::path& depRoot = dep.root;
        const auto extTable = mcpp::extension_table_for(dep.moduleExtensions,
                                                        dep.deviceExtensions);
        // A dependency directory that has gone away is a resolution question,
        // not a staleness one: fall through to prepare_build, which reports it
        // with the dependency's name instead of a bare missing path.
        if (!std::filesystem::is_directory(depRoot, ec)) { ec.clear(); return true; }
        auto tomlTime = std::filesystem::last_write_time(depRoot / "mcpp.toml", ec);
        if (ec) { ec.clear(); return true; }
        if (tomlTime > ninjaTime) return true;
        if (patches_newer_than(depRoot / "mcpp.toml", ninjaTime)) return true;
        // THE WHOLE TREE, NOT `src/`. A dependency's units outside `src/` --
        // a feature's `rules/x.cppm`, a `[build] sources` glob elsewhere --
        // are as much its sources as those under it, and a host module among
        // them is compiled into the consumer's BUILD PROGRAM, which no edge of
        // this build.ninja names: an edit to one was replayed as "no work"
        // (#734, measured on mcpp-plugins' `deps/vcpkg.cppm`). Version-control,
        // hidden and build-output directories are skipped, and so is a nested
        // package (a directory with its own mcpp.toml), whose files are its
        // own package's sources, not this one's.
        auto it = std::filesystem::recursive_directory_iterator(
            depRoot, std::filesystem::directory_options::skip_permission_denied, ec);
        if (ec) { ec.clear(); return true; }
        bool apart = false;
        for (; it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
            if (ec) { ec.clear(); return true; }
            const auto& path = it->path();
            if (it->is_directory(ec)) {
                const auto name = path.filename().string();
                const bool package = std::filesystem::exists(path / "mcpp.toml", ec);
                apart = apart || package || it->is_symlink(ec);
                if (name.starts_with(".") || name == "target" || package)
                    it.disable_recursion_pending();
                ec.clear();
                continue;
            }
            if (!mcpp::affects_graph_shape(mcpp::classify(path, extTable))) continue;
            auto ft = std::filesystem::last_write_time(path, ec);
            if (ec || ft > ninjaTime) return true;
        }
        if (named_beyond_newer_than(depRoot, apart, ninjaTime, extTable)) return true;
    }
    return false;
}


// A graph as the build that recorded it ran it: a project that builds with the machine's ninja
// (`[build] allow_host_tools`) states it in its manifest, which a fast path does not read.
mcpp::build::graph_run::Graph recorded_graph(const std::filesystem::path& outputDir, std::string graphFile,
                                             const std::string& ninjaProgram) {
    return {outputDir, std::move(graphFile), ninjaProgram == mcpp::build::graph_run::kCarried ? "" : ninjaProgram};
}

// mcpp#225: run ninja quietly against an already-verified-fresh build.ninja.
// Shared by try_fast_build (which just reports "Finished" on success) and
// try_fast_run (which goes on to locate + exec a binary). Returns nullopt
// when ninja's failure looks like a stale-graph signature — the caller
// should abandon the fast path and fall back to a full prepare_build — or
// an exit code otherwise (0 success; 1 hard failure, diagnostics already
// printed to stderr).
std::optional<int> run_ninja_fast(const std::string& ninjaProgram,
                                  const std::filesystem::path& outputDir,
                                  const std::filesystem::path& ninjaPath,
                                  bool verbose,
                                  const std::string& runtimeEnvKey,
                                  const std::string& runtimeEnvValue,
                                  std::chrono::milliseconds* elapsedOut = nullptr) {
    // THE PLAN'S DIRECTORY: the graph's (design 2026-11-27 §3.7.1), which is the
    // output directory itself when the plan has none of its own.
    const auto stateDir = ninjaPath.parent_path();
    // A build that reuses its graph renews the roots the graph's plan
    // recorded: their time is the payloads' last use (design 2026-11-22 §3.11).
    mcpp::provider::roots::hold(stateDir);
    // Read as it runs, into this directory's report, unless nothing is to be
    // shown (build progress design 2026-09-29, §6.1).
    const bool reporting = !mcpp::ui::is_quiet();
    const auto graph = recorded_graph(outputDir, ninjaPath.lexically_relative(outputDir).generic_string(), ninjaProgram);

    std::vector<std::pair<std::string, std::string>> childEnv;
    if (runtimeEnvKey == "@env") {
        // Multi-var encoding (MSVC INCLUDE/LIB/PATH + optional runtime
        // pair): \x1f-separated k=v records in the single value slot.
        std::string_view rest = runtimeEnvValue;
        while (!rest.empty()) {
            auto sep = rest.find('\x1f');
            auto rec = rest.substr(0, sep);
            if (auto eq = rec.find('='); eq != std::string_view::npos && eq > 0)
                childEnv.emplace_back(std::string(rec.substr(0, eq)),
                                      std::string(rec.substr(eq + 1)));
            if (sep == std::string_view::npos) break;
            rest.remove_prefix(sep + 1);
        }
    } else if (runtimeEnvKey != "-" && !runtimeEnvValue.empty()) {
        childEnv.emplace_back(runtimeEnvKey, runtimeEnvValue);
    }

    const auto written = written_graph(ninjaPath);
    std::optional<mcpp::build::schedule::detach::RunScope> compilerRun;
    int jobs = 0;   // as the graph's first drive had; not stated: this machine's
    // A graph whose compilers run through the capped executor replays inside a
    // generation, as its first drive did.
    if (written.capped) {
        // The graph names no cap; its first drive left it beside build.ninja.
        // Without it the graph is replanned rather than run unbounded.
        const int cap = mcpp::build::read_compiler_cap_sidecar(stateDir);
        if (cap <= 0) return std::nullopt;
        jobs = cap;
        auto opened = mcpp::build::schedule::detach::RunScope::begin(outputDir, stateDir, cap);
        if (!opened) { mcpp::ui::error(opened.error()); return 1; }
        compilerRun.emplace(std::move(*opened));
        compilerRun->environment(childEnv);
        childEnv.emplace_back("MCPP_MEMORY_THRESHOLD",
                              std::to_string(mcpp::build::read_memory_threshold_sidecar(stateDir)));
        for (auto& kv : mcpp::build::read_unit_cache_sidecar(stateDir)) childEnv.push_back(std::move(kv));
    }

    // The build's record, as the full path keeps it (design 2026-11-20 §5.6).
    const auto logMark = mcpp::build::progress::mark_log(stateDir);
    const auto usageFile = stateDir / mcpp::build::record::kUsageFile;
    std::ofstream(usageFile, std::ios::binary | std::ios::trunc);
    childEnv.emplace_back(std::string(mcpp::build::record::kUsageEnv), mcpplibs::os::fs::utf8(usageFile));
    const auto compilerStopped=[&] {return compilerRun&&compilerRun->failed();};
    auto t0 = std::chrono::steady_clock::now();
    // The directory keeps the BMI cutoff its graph was written with; the
    // environment states another for this run (mcpp.buildopt.keep).
    {
        std::optional<bool> cutoff;
        if (auto stated = mcpp::invocation::get("MCPP_BMI_CUTOFF"))
            cutoff = *stated == mcpp::buildopt::keep::kIgnoreLocations;
        mcpp::buildopt::keep::run_begin(outputDir, cutoff);
    }
    // The scan pass comes first here as on the full path (build wall-time
    // plan, W2): the same passes, so the same counts.
    std::optional<mcpp::build::progress::Build> report;
    if (reporting) report.emplace(stateDir);
    const auto run_pass = [&](std::vector<std::string> goals, mcpp::build::progress::PassKind kind) {
        return mcpp::build::run_graph(graph, {.goals = std::move(goals), .jobs = jobs,
                                              .own = mcpp::build::schedule::detach::own_steps(compilerRun ? &*compilerRun : nullptr, graph.dir),
                                              .places = written.awaits ? mcpp::build::schedule::kPlacesPerJob : 1,
                                              .verbose = verbose, .env = childEnv,
                                              .should_stop = compilerStopped},
                                      report ? &*report : nullptr, written.prefixes, kind);
    };
    mcpp::build::NinjaRun run;
    if (written.scans) run = run_pass({std::string(mcpp::build::kScannedGoal)}, mcpp::build::progress::PassKind::Scan);
    // A failed scan ends the build with its own output.
    if (run.exitCode == 0 && !run.timedOut) run = run_pass({}, mcpp::build::progress::PassKind::Work);
    const std::string out = std::move(run.output);
    const int status = run.exitCode;
    const bool reported = run.reported;
    // A stale graph is not this build's outcome: the full path plans again and
    // builds, and reports the packages then.
    if (status == 0 || reported || !is_stale_ninja_failure(out)) {
        mcpp::build::progress::keep_ran(stateDir, logMark, usageFile, report ? &*report : nullptr);
        if (report) report->finish(status == 0);
    }
    const auto bmiRun = mcpp::buildopt::keep::run_end(outputDir);
    for (auto const& line : mcpp::buildopt::keep::summary(bmiRun))
        mcpp::ui::info("note", line);
    if (const auto held = mcpp::build::schedule::detach::memory_note(usageFile); !held.empty())
        mcpp::ui::info("note", held);
    if (bmiRun.objectsSame)
        mcpp::log::verbose("build", std::format("{} object(s) compiled to the bytes they had: not archived or linked again",
                                                bmiRun.objectsSame));
    if (compilerRun) {
        if (auto settled = compilerRun->finish(); !settled) {
            mcpp::ui::error(settled.error());
            return 1;
        }
    }
    if (status != 0) {
        if (!reported && is_stale_ninja_failure(out))
            return std::nullopt;
        failed_output() = out;
        // A failed step was reported when it failed (and every line, under
        // --verbose); what remains is the advice below.
        if (!reported) mcpp::ui::error("build failed");
        if (!reported && !(reporting && verbose))
            mcpp::ui::block(verbose ? out : mcpp::build::failure_diagnostics(out, written.prefixes, status, graph.program));
        // Read from the RAW output, not from `diagnostics`: the filter drops
        // command lines, and a future filter change must not be able to
        // silently remove the advice along with them.
        if (auto advice = mcpp::build::link_failure_advice(out); !advice.empty())
            mcpp::ui::block(advice);
        // Design 2026-10-26 §24.4 item 10, the fast-path form: no plan, so the
        // note names where a `start` may come from rather than where it came.
        if (auto advice = mcpp::build::start_failure_advice(out, {}); !advice.empty())
            mcpp::ui::block(advice);
        // mcpp#662, the fast-path form: no `BuildPlan` here (the whole point
        // of this path is skipping `prepare`), so whether the C library is the
        // graph's, and its name, come from the file the plan wrote beside
        // build.ninja. `-nostdlibinc` alone no longer says so: a native build
        // on a managed C library carries it too.
        if (auto graph = mcpp::build::read_graph_c_library_sidecar(ninjaPath.parent_path()))
            if (auto advice = mcpp::build::graph_c_library_isolation_advice(
                    out, graph->first, graph->second); !advice.empty())
                mcpp::ui::block(advice);
        if (auto advice = mcpp::toolchain::msvc_coroutines::advice(out); !advice.empty())
            mcpp::ui::block(advice);
        // #696, the fast-path form of the same unnamed shape.
        if (auto advice = mcpp::build::graph_link_library_advice(out); !advice.empty())
            mcpp::ui::block(advice);
        // #690: the consumer-include note, from the list the plan wrote beside
        // build.ninja (`write_consumer_include_sidecar`).
        if (auto advice = mcpp::build::consumer_include_scope_advice(
                out, mcpp::build::read_consumer_include_sidecar(ninjaPath.parent_path()));
            !advice.empty())
            mcpp::ui::block(advice);
        // THE SAME ADVICE THE PLAN PATH GIVES, FROM THE LIST THE PLAN WROTE
        // DOWN. This path has no `BuildPlan` by construction, so the C
        // library's `[c-abi-absent]` table reaches it through a file beside
        // build.ninja rather than through a resolution it exists to skip.
        // Advice attached to one path only appears or not depending on
        // whether build.ninja happened to be up to date.
        {
            auto [cAbiName, absent] = mcpp::build::read_c_abi_absent_sidecar(
                ninjaPath.parent_path());
            if (auto advice = mcpp::build::c_abi_absent_facility_advice(
                    out, cAbiName, absent); !advice.empty())
                mcpp::ui::block(advice);
        }
        // SPEC-019 §9: whether an entry of the register acted on the step that failed.
        mcpp::build::report_buildopt_failure(outputDir, stateDir, out);
        return 1;
    }
    // Verbose ninja output is narration, so it goes to the narration stream,
    // whether or not `--quiet` is also given (verbose output survives it).
    if (verbose && !reporting && !out.empty())
        mcpp::ui::block(out);
    // What the edges that ran had to say on success: the same reader the full
    // path calls (mcpp.build.advice), because this path skips `prepare` and a
    // report attached to one path only appears or not depending on whether
    // build.ninja was up to date.
    mcpp::build::advice::report_and_clear(outputDir);
    mcpp::build::record_replay(outputDir, stateDir);

    if (elapsedOut) {
        *elapsedOut = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t0);
    }
    return 0;
}

// Which profile does this invocation mean? The fast paths exist precisely to
// avoid prepare_build, where the profile is normally settled — so they settle
// it here from the same pure rule (resolve_profile_name), which needs nothing
// but the manifest. nullopt = manifest unreadable ⇒ no fast path.
//
// Without this, an entry matched on target triple alone could have been built
// for a different profile, and the fast path would run ninja against that
// profile's build.ninja: `mcpp build --release` then a bare `mcpp build`
// reported success in 0.00s and left -O2 artifacts where -O0 -g was asked for.
struct FastPathIdentity {
    std::string profile;
    std::string cacheMode;
    // mcpp#365: author-written resource scripts, for the freshness sweep. They
    // ride along here because this is the one place on the fast path that
    // already parses the manifest — re-reading it to answer a second question
    // would be a second derivation of the same fact.
    std::vector<std::filesystem::path> resourceScripts;
    // What it selects as sources (`named_sources`), for the same sweep.
    std::vector<std::filesystem::path> sources;
    // Same argument one field down: the freshness sweep has to know which
    // extensions are module interfaces in THIS project, and this is already
    // the only manifest read on the fast path.
    mcpp::ExtensionTable extTable;
    // `[build] target` — the project's DEFAULT cross target, and the reason
    // try_fast_run cannot assume the artifact runs here. See its use.
    std::string defaultTarget;
    // The default target the environment makes where nothing states one, for the same reason.
    std::string environmentTarget;
    // `[hooks]` with at least one command (#496). Third field down riding on
    // the same single manifest read, and the only one that can VETO the fast
    // path rather than describe it — see try_fast_build.
    bool hooksActive = false;
    // What `--features` asked for, normalised so that spelling and order
    // cannot make two identical requests compare unequal.
    std::string features;
    // See toolchain_request_identity.
    std::string toolchainRequest;
    // `[test] features` (mcpp#941), normalised: what a test plan of this
    // package adds to `features`, and so what its recorded graph names.
    std::string testFeatures;
    // `[test] files`, unconditional or conditional (design 2026-11-16 §5.3):
    // the tests' working directories are prepared on the full path.
    bool testFiles = false;
    // `[build] lock_wait` of the build's root (the member in a workspace, as
    // every configuration key, SPEC-004 §9 item 10), as written: the project's
    // tier of the wait limit (SPEC-011 §2), which a replay states before its
    // locks as the full path states it before its own.
    std::string lockWait;
    // `reproducibility = "strict"`, by whichever tier: an assertion about the
    // resolution and its sources, which only the full path checks.
    bool strict = false;
};

std::optional<FastPathIdentity>
fast_path_identity(const std::filesystem::path& projectRoot,
                   std::string_view profileOverride,
                   std::string_view featuresRequested = "") {
    // The effective manifest: `target` is inheritable from `[workspace.build]`
    // (#690, W4).
    auto effective = mcpp::project::load_effective_manifest(projectRoot);
    if (!effective) return std::nullopt;
    const auto* m = &effective->manifest;
    // A stated job count or memory threshold that says neither a number nor `auto` is said on
    // every command, and the plan is what says it: a replay took it for a default in silence.
    bool unreadable = false;
    const auto unread = [&](std::string_view) { unreadable = true; };
    (void)mcpp::build::schedule::resolve_jobs(*m, unread, 1);
    (void)mcpp::build::schedule::resolve_memory_threshold(*m, "", unread);
    if (unreadable) return std::nullopt;
    const auto order = mcpp::provider::environment_platforms(declaring_project(projectRoot));
    const auto host = mcpp::toolchain::triple::host_triple();
    const auto environmentTarget = mcpp::toolchain::triple::starts_images_itself(host) ? host.str()
        : order.empty() ? std::string{}
        : mcpp::toolchain::triple::pins::environment_target(order.front());
    return FastPathIdentity{
        mcpp::build::resolve_profile_name(*m, profileOverride),
        std::string(mcpp::build::cache_mode_name(
            mcpp::build::resolve_cache_mode(*m, ""))),
        m->resources.files,
        mcpp::build::named_sources(projectRoot, *m),
        mcpp::extension_table_for(m->buildConfig.moduleExtensions,
                                  m->buildConfig.deviceExtensions),
        m->buildConfig.target,
        environmentTarget,
        m->hooks.active(),
        normalize_features(featuresRequested),
        toolchain_request_identity(projectRoot),
        normalize_features([&] {
            std::string joined;
            for (auto const& f : m->testFeatures) joined += (joined.empty() ? "" : ",") + f;
            return joined;
        }()),
        !m->testFiles.empty() || std::ranges::any_of(m->conditionalConfigs,
                                                     [](auto const& cc) { return !cc.testFiles.empty(); }),
        m->buildConfig.lockWait,
        // A word that names no level is refused there too.
        [&] {
            const auto level = mcpp::build::reproducibility::choose(*m);
            return !level || *level == mcpp::build::reproducibility::Level::Strict;
        }(),
    };
}

// Try to fast-path: if build.ninja is newer than all inputs, just run ninja.
// Returns exit code on fast-path, or nullopt if full rebuild needed.
// WHAT THIS PROJECT CAN DO, AS OPPOSED TO WHAT THE ENGINE SUPPORTS.
//
// The engine knows no runner names, so it cannot print a static list of them —
// and that is the useful property, not a limitation. What a reader wants is
// what THIS graph supplies, which is knowable only after resolution.
export int list_runners(const std::string& package_filter,
                        const std::string& cache_mode, bool no_cache,
                        const std::string& target_triple,
                        // Which runners exist DEPENDS on the features: a board
                        // package supplies a different set for an emulator and
                        // for a probe. Reporting them without the axis that
                        // selects them would answer a question nobody asked.
                        const std::string& features = {},
                        const std::string& profile = {},
                        const std::string& accel = {}) {
    mcpp::build::BuildOverrides ov;
    ov.package_filter = package_filter;
    ov.cache_mode     = no_cache ? std::string("off") : cache_mode;
    ov.target_triple  = target_triple;
    ov.features       = features;
    ov.profile        = profile;
    ov.accel          = accel;
    // Reporting what `mcpp run` would do means resolving what `mcpp run`
    // resolves, tool tiers included — otherwise this command would list a
    // runner whose program it had declined to install.
    ov.will_run       = true;
    auto ctx = prepare_build(/*print_fp=*/false, /*includeDevDeps=*/false,
                             /*extraTargets=*/{}, ov);
    if (!ctx) { mcpp::ui::error(ctx.error()); return 2; }

    const auto& bc = ctx->manifest.buildConfig;
    // The runners prepare merged: the platform's, a build program's, this
    // machine's and the project's, each with where it was stated.
    const auto& pf = ctx->plan.platform.fields;
    const auto ft  = mcpp::toolchain::triple::parse(ctx->tc.targetTriple);
    const std::string key = ft ? ft->str() : ctx->tc.targetTriple;
    mcpp::ui::Report out;
    out.line("Target {}", key);

    const bool anyNamed = std::ranges::any_of(pf.runners, [](auto const& e) { return e.second.set; });
    if (!pf.runner.set && !anyNamed) {
        out.line("  (none — this project reaches its artifact by executing it)");
        return 0;
    }
    if (pf.runner.set)
        out.line("  {:<12} {}   ({}){}", "(default)", pf.runner.cmd.front(),
                     mcpp::platform::origin_text(pf.runner.origin),
                     pf.runner.enabled ? "" : "   [not enabled]");
    for (auto const& [name, w] : pf.runners) {
        if (!w.set) continue;
        out.line("  {:<12} {}   ({}){}{}", name, w.cmd.front(),
                     mcpp::platform::origin_text(w.origin), w.longlived ? "   [long-lived]" : "",
                     w.enabled ? "" : "   [not enabled]");
    }
    if (bc.runExclusive || pf.runner.exclusive)
        out.line("  note: this target's runs cannot overlap; `mcpp test` "
                     "serialises them");
    return 0;
}

// C1: a deleted root compile_commands.json used to stay deleted forever on
// the fast path, because nothing on it ever reached a writer (the fast path
// is defined as "skip preparation" — see the hooksActive check below, and
// design .agents/docs/2026-09-26-compile-database-and-issue-699-design.md
// §3.2 item 4). This restores it from the configuration's own database,
// already on disk at `outputDir` — no plan is built, so P3 (the fast path
// replays a build) holds: the root file is a copy, never a fresh plan.
// Errors are reported as warnings and never fail the fast build itself: a
// permission problem here is exactly what a normal build would already warn
// about (`write_compile_commands`), not a reason to fall back to the full
// path.
void restore_root_compile_commands(const std::filesystem::path& projectRoot,
                                   const std::filesystem::path& outputDir,
                                   const std::string& rootCompileDb) {
    if (rootCompileDb.empty()) {
        mcpp::build::note_unrequested_root_compile_commands(projectRoot);
        return;
    }
    auto configPath = outputDir / "compile_commands.json";
    std::error_code ec;
    if (!std::filesystem::exists(configPath, ec) || ec) return;
    auto rootPath = (projectRoot / rootCompileDb).lexically_normal();
    auto targetRoot = outputDir.parent_path().parent_path();
    auto result = mcpp::build::publish_root_compile_commands(
        configPath, rootPath, targetRoot, mcpp::home::root());
    if (!result) {
        mcpp::diag::warning("build", std::format(
            "compile_commands.json was not updated: {}", result.error().message));
    } else if (result->foreignEntries > 0) {
        mcpp::diag::warning("build", mcpp::build::foreign_entries_warning(result->foreignEntries));
    }
}

// The root compile database of a command that planned configuration groups of
// a workspace (workspace design 2026-09-29 §15): the union of the groups'
// databases (one entry per file and output), published once after every
// group, so the file does not depend on which group's build finished last.
export void publish_workspace_compile_commands(
        const std::filesystem::path& wsRoot,
        const std::vector<std::filesystem::path>& outputDirs,
        const std::string& rootCompileDb) {
    if (rootCompileDb.empty()) {
        mcpp::build::note_unrequested_root_compile_commands(wsRoot);
        return;
    }
    std::vector<std::filesystem::path> databases;
    for (auto const& dir : outputDirs) {
        std::error_code ec;
        auto db = dir / "compile_commands.json";
        if (std::filesystem::exists(db, ec) && !ec) databases.push_back(std::move(db));
    }
    if (databases.empty()) return;
    auto result = mcpp::build::publish_root_compile_commands(
        databases, (wsRoot / rootCompileDb).lexically_normal(),
        outputDirs.front().parent_path().parent_path(), mcpp::home::root());
    if (!result) {
        mcpp::diag::warning("build", std::format(
            "compile_commands.json was not updated: {}", result.error().message));
    } else if (result->foreignEntries > 0) {
        mcpp::diag::warning("build", mcpp::build::foreign_entries_warning(result->foreignEntries));
    }
}

// The files the build of a path package's tool read (`uses.list`, `read <file>`)
// are there and no newer than the graph planned over it. No edge of the graph
// reads them, and the sweeps of the trees do not reach one that a quoted
// include or a link names outside them (mcpp#1174).
bool tool_reads_newer_than(const BuildCacheEntry& e, std::filesystem::file_time_type ninjaTime) {
    const auto list = std::filesystem::path(e.outputDir) / e.planState / "uses.list";
    return std::ranges::any_of(mcpp::build::uses_of(list, "read"), [&](const std::string& file) {
        std::error_code ec;
        const auto at = std::filesystem::last_write_time(mcpplibs::os::fs::from_utf8(file), ec);
        return ec || at > ninjaTime;
    });
}

// Every xlings payload the entry's build read is still installed (#716). A
// cache written before the field was recorded declines once.
bool xlings_payloads_present(const BuildCacheEntry& e) {
    if (!e.xlingsPayloadsRecorded) return false;
    std::error_code ec;
    return std::ranges::all_of(e.xlingsPayloads, [&](const std::string& p) {
        return std::filesystem::is_directory(std::filesystem::path(p), ec);
    });
}

// The payloads the entry's build read hold the files they held: none was
// packaged again (mcpp#1140). A build whose list names none was made before
// the list did.
bool payloads_unchanged(const BuildCacheEntry& e) {
    std::ifstream in(std::filesystem::path(e.outputDir) / e.planState / "uses.list", std::ios::binary);
    for (std::string line; std::getline(in, line);) {
        const auto tab = line.rfind('\t');
        if (!line.starts_with("payload ") || tab == std::string::npos) continue;
        const std::filesystem::path dir(line.substr(8, tab - 8));
        if (line.substr(tab + 1) != std::format("{}", std::max(0, mcpp::provider::revision_of(dir).value_or(0)))) return false;
    }
    return true;
}

// A toolchain named by path (mcpp#755) is unchanged since the entry's build:
// each of its programs has the size and modification time prepare recorded
// beside the build. A managed toolchain changes in place only when it is
// packaged again (`payloads_unchanged`), and a build without the record used
// none.
bool local_toolchain_unchanged(const std::filesystem::path& outputDir) {
    std::ifstream in(outputDir / "local-toolchain.stamp", std::ios::binary);
    if (!in) return true;
    std::string line;
    while (std::getline(in, line)) {
        auto t1 = line.find('\t');
        auto t2 = t1 == std::string::npos ? t1 : line.find('\t', t1 + 1);
        if (t2 == std::string::npos) return false;
        const std::filesystem::path p(line.substr(t2 + 1));
        std::error_code ec;
        const auto size = std::filesystem::file_size(p, ec);
        if (ec) return false;
        const auto time = std::filesystem::last_write_time(p, ec);
        if (ec) return false;
        // `std::format`, not `std::to_string`: the clock's rep and
        // `uintmax_t` both convert to two integer overloads of the latter, and
        // libc++ calls that ambiguous.
        if (std::format("{}", static_cast<std::uint64_t>(size)) != line.substr(0, t1)
            || std::format("{}", static_cast<std::int64_t>(time.time_since_epoch().count()))
                   != line.substr(t1 + 1, t2 - t1 - 1))
            return false;
    }
    return true;
}

// Why a fast path declined, under `-v` (#734 E5). Each refusal names its
// condition, so a platform on which the fast path never serves shows which
// precondition it fails instead of only the slower build.
std::optional<int> fast_path_declined(std::string_view path, std::string_view why) {
    mcpp::log::verbose("fast-path", std::format("{} declined: {}", path, why));
    return std::nullopt;
}

// WHAT A RECORDED BUILD MUST SATISFY BEFORE ANY FAST PATH REPLAYS IT.
//
// `try_fast_build`, `try_fast_workspace_build` and `try_fast_run` each carried
// a list of declines of their own, 23, 30 and 30 of them, and a property added
// to one had to be added to the others by hand. #757 is the case in which no
// path received the property at all: the engine that wrote a graph was recorded
// nowhere and compared nowhere. The gates the three share are this one
// function, and a path keeps only what is its own: the selection a workspace
// command matches, a program to run, a runner, the run tier, and the project's
// own sources. A field added to the record is then checked in one place.
//
// The order is the cost of the question: the record itself first, then the
// files it names, then the sweeps of the trees it names, and last the snapshot
// of the artifacts, which reads the build directory.
export struct ReplayAsk {
    // What the graph must have been planned for (`request_tag`): a project's
    // features, or a workspace group's members.
    std::string request;
    // The manifest whose edit re-plans, and how a decline names it: the
    // project's, or the workspace's.
    std::filesystem::path manifest;
    std::string_view      manifestName = "mcpp.toml";
    // How a decline names the trees the recorded roots stand for: a project
    // has path dependencies, a workspace has members besides.
    std::string_view      treesName = "a path dependency's";
    // The project's own tree, for the paths that sweep one: asked with the time
    // of build.ninja, true when a source of it is newer. Empty for a path whose
    // trees are all recorded roots, which is what a workspace's members are.
    std::function<bool(std::filesystem::file_time_type)> projectSourcesNewer;
    // The graph replayed: the build's, or the tests' (`test.ninja`, written by
    // `mcpp test` beside it). The tests' graph links no artifact a program
    // runs, so it records no validated snapshot and is not asked for one.
    std::string_view      graphFile = "build.ninja";
};

// What a path needs of an admitted record to go on: where the graph is, the
// ninja that drives it, and the artifacts' state before ninja runs, which is
// what tells afterwards whether an artifact was relinked.
export struct ReplayableBuild {
    std::filesystem::path outputDir;
    // The plan's own directory, `outputDir` for a plan that has none.
    std::filesystem::path stateDir;
    std::filesystem::path ninjaPath;
    std::string           ninjaProgram;
    mcpp::build::runtime_validation::ArtifactSnapshot validated;
};

// THE LOCKS A RECORDED BUILD IS REPLAYED UNDER are the ones its full path held
// (design 2026-11-27 §3.7.1): the configuration's directory alone, or the
// directory shared and the plan's own lock alone. Taken before admission: a
// build of the plan that held them may have rewritten the graph while this
// one waited, and the record is judged against what is there now. They are
// waited for under the project's limit, read from the manifest this replay
// read; a value that is not a duration states nothing here, and the full path,
// which the changed manifest sends the build to, refuses it.
using ReplayLocks = std::vector<std::shared_ptr<mcpp::home::FileLock>>;
std::expected<ReplayLocks, mcpp::home::LockFailure> replay_locks(const BuildCacheEntry& e,
                                                                 const FastPathIdentity& want) {
    if (!want.lockWait.empty())
        if (const auto limit = mcpp::home::parse_wait(want.lockWait))
            mcpp::home::state_wait_limit(mcpp::home::WaitSource::Project, limit, "[build] lock_wait in mcpp.toml");
    const std::filesystem::path outputDir(e.outputDir);
    ReplayLocks held;
    auto dir = mcpp::build::dirlock::acquire(outputDir, /*shared=*/!e.planState.empty());
    if (!dir) return std::unexpected(dir.error());
    held.push_back(std::move(*dir));
    if (e.planState.empty()) return held;
    auto plan = mcpp::build::dirlock::acquire_plan(outputDir, e.planState,
                                                   mcpp::build::dirlock::plan_named(e.group));
    if (!plan) return std::unexpected(plan.error());
    held.push_back(std::move(*plan));
    return held;
}

export std::expected<ReplayableBuild, std::string>
admit_recorded_build(const BuildCacheEntry& e, const ReplayAsk& ask) {
    // The engine that wrote the graph is the engine that replays it (#757).
    // First, because every later question is about a graph this engine did not
    // write when this one fails.
    if (auto why = engine_declined_because(e.engine, running_engine())) return std::unexpected(*why);

    // The runtime the recorded build ran under. An entry written before the
    // immutable snapshot cannot say which environment the program needs, and
    // running it with another is worse than not using the cache: it works once
    // and then silently stops finding its runtime data (mcpp#352).
    if (!e.runtimeBinding) return std::unexpected("the recorded build predates the runtime binding");
    if (e.runtimeEnvKey.empty())
        return std::unexpected("the recorded build predates the runtime environment key"); // regenerate build.ninja once

    // P1: verify fingerprint matches the outputDir basename.
    const std::filesystem::path outputDir(e.outputDir);
    if (!e.fingerprint.empty() && outputDir.filename().string() != e.fingerprint)
        return std::unexpected("the recorded build directory is not the one for this fingerprint");

    // What a machine that stopped during a build leaves is taken for up to date by the graph
    // (mcpp#1132); the full path empties the directory.
    if (mcpp::build::stopped::under(outputDir))
        return std::unexpected("the machine stopped during the last build of this directory");

    std::error_code ec;
    const bool testGraph = ask.graphFile != "build.ninja";
    // A plan of its own replays the graph in its directory (§3.7.1); a test
    // graph's record names the graph with that directory already.
    const auto stateDir = e.planState.empty() ? outputDir : outputDir / e.planState;
    const auto ninjaPath = testGraph ? outputDir / ask.graphFile : stateDir / ask.graphFile;
    if (!std::filesystem::exists(ninjaPath, ec)) return std::unexpected(std::format("{} does not exist", ask.graphFile));

    // The graph names the engine it runs, and that is asked of the graph, not
    // only of the record: another engine's `--configure-only` rewrites the
    // graph and leaves the record that names this one.
    if (const auto named = mcpp::build::read_engine_binding(ninjaPath);
        !named.empty() && !mcpp::build::graph_engine::is_this_engine(named))
        return std::unexpected(std::format("build.ninja runs another engine ({})", named));

    // #407. Freshness is measured against the SOURCES, which says nothing
    // about what kind of graph this is. `mcpp test` and
    // `mcpp build --configure-only` write their plan -- dev-deps, test targets,
    // `default` naming the test binaries and NOT the package's target -- into
    // this same file, because the fingerprint covers neither input. Replaying
    // that for a plain build linked the tests, never linked the target, and
    // printed `Finished`; and a broken file under tests/ (never scanned here)
    // failed a plain `mcpp build` outright.
    if (!testGraph && !mcpp::build::is_plain_build_graph(ninjaPath))
        return std::unexpected("build.ninja was written by another mode (test, pack or a named target)");
    if (testGraph && mcpp::build::read_shape(ninjaPath) != mcpp::build::GraphShape::WithTests)
        return std::unexpected(std::format("{} is not a test graph", ask.graphFile));
    // What the graph was planned for (workspace design 2026-09-29 §3): the
    // features no longer name the directory, so the graph says which it has.
    if (mcpp::build::read_request(ninjaPath) != ask.request)
        return std::unexpected("build.ninja was written for another request (features or workspace members)");

    const auto ninjaTime = std::filesystem::last_write_time(ninjaPath, ec);
    if (ec) return std::unexpected(std::format("the time of {} cannot be read", ask.graphFile));

    const auto runtimeTime = std::filesystem::last_write_time(
        mcpp::provider::layout().description(e.runtimeBinding->subosDir), ec);
    if (ec || runtimeTime > ninjaTime)
        return std::unexpected(std::format("the runtime environment's description is newer than {}", ask.graphFile));

    const auto manifestTime = std::filesystem::last_write_time(ask.manifest, ec);
    if (ec || manifestTime > ninjaTime)
        return std::unexpected(std::format("{} is newer than {}", ask.manifestName, ask.graphFile));
    if (e.lockDigest.empty())
        return std::unexpected("the recorded build predates the lock it was planned under");
    if (e.lockDigest != lock_digest(ask.manifest.parent_path()))
        return std::unexpected("mcpp.lock is not the one the recorded build was planned under");
    if (!e.programRecordsRecorded)
        return std::unexpected("the recorded build predates the list of its build programs' records");
    for (auto const& r : e.programRecords)
        if (!std::filesystem::exists(mcpplibs::os::fs::from_utf8(r), ec))
            return std::unexpected("a record of the build programs the graph was planned with is gone");

    // mcpp#225: bounded + vcs/build-dir-excluded walk (see sources_newer_than)
    // instead of a hand-rolled recursive_directory_iterator over src/.
    if (ask.projectSourcesNewer && ask.projectSourcesNewer(ninjaTime))
        return std::unexpected(std::format("a project source, build.mcpp, a build-program input or a resource script is newer than {}", ask.graphFile));

    // A cache written before this field existed cannot say whether the build
    // had `path` dependencies, and answering "assume none" is the wrong half of
    // that guess: it would keep replaying a stale graph for exactly the projects
    // the field was added for. Decline once; the write below records the list
    // and every later invocation is fast again. It has to be every path: `mcpp
    // run` reaches its binary through the same check, and a `run` that skipped
    // it would execute an artifact built from a source set that no longer
    // exists.
    if (!e.depSourceRootsRecorded)
        return std::unexpected("the recorded build predates the list of path-dependency roots and their extension tables");
    if (!e.rootCompileDbRecorded)
        return std::unexpected("the recorded build predates the location of the project's compile database");
    if (dep_sources_newer_than(e.depSourceRoots, ninjaTime))
        return std::unexpected(std::format("{} manifest or source is newer than {}", ask.treesName, ask.graphFile));
    if (tool_reads_newer_than(e, ninjaTime))
        return std::unexpected(std::format("a file the build of a host tool read is newer than {}", ask.graphFile));
    if (!xlings_payloads_present(e)) return std::unexpected("a recorded xlings payload is missing");
    if (!payloads_unchanged(e)) return std::unexpected("a payload the recorded build read was packaged again");
    if (!local_toolchain_unchanged(e.outputDir))
        return std::unexpected("a program of the toolchain named by path changed");

    auto validated = testGraph ? std::optional<mcpp::build::runtime_validation::ArtifactSnapshot>(
                                     mcpp::build::runtime_validation::ArtifactSnapshot{})
                               : mcpp::build::runtime_validation::validated_artifact_snapshot(
                                     outputDir, e.planState, *e.runtimeBinding);
    if (!validated) return std::unexpected("no validated artifact snapshot is recorded for this build");

    auto ninjaProgram = e.ninjaProgram;
    // Legacy caches stored a shell-quoted path; execvp needs the raw path.
    if (ninjaProgram.size() >= 2 && ninjaProgram.front() == '\''
                                 && ninjaProgram.back() == '\'')
        ninjaProgram = ninjaProgram.substr(1, ninjaProgram.size() - 2);
    // What this run states of the machine's tools comes before what the recorded build took.
    if (mcpp::invocation::get("MCPP_ALLOW_HOST_TOOLS")
        && recorded_graph(outputDir, std::string(ask.graphFile), ninjaProgram).program != mcpp::build::graph_run::program())
        return std::unexpected("MCPP_ALLOW_HOST_TOOLS names another ninja than the one that ran the recorded build");
    return ReplayableBuild{outputDir, stateDir, ninjaPath, std::move(ninjaProgram), std::move(*validated)};
}

// `profile` is the one the command names, empty for the project's own: a record
// names the profile it was planned with, so `mcpp build --release` with nothing
// to do is replayed as `mcpp build` is (mcpp#1174).
// `programs`, when given, receives the recorded build's programs (name, path)
// on success; a record that names none declines, so the caller builds them by
// the full path and learns them from its plan.
export std::optional<int> try_fast_build(const std::filesystem::path& projectRoot,
                                  std::string_view profile, bool verbose, bool no_cache,
                                  std::string_view currentTarget = "",
                                  std::vector<std::pair<std::string, std::string>>* programs = nullptr) {
    if (no_cache) return fast_path_declined("build", "the build cache is off (--no-cache)");

    // `--locked` MUST NOT MEET THE FAST PATH, OR IT ASSERTS NOTHING.
    //
    // The check it names lives at the resolution write point, and the fast path
    // exists precisely to skip resolution. Measured before this line existed: a
    // deliberately corrupted mcpp.lock passed `mcpp build --locked` and printed
    // "Finished" — the flag was accepted, the build was correct, and the
    // assertion never ran. A criterion that is skipped is worse than one that
    // is absent, because the green is read as a verification.
    //
    // Declining the fast path is the whole fix: `--locked` is for release
    // builds, audits and CI, none of which are the case the fast path serves.
    if (mcpp::invocation::get("MCPP_LOCKED").value_or("") == "1")
        return fast_path_declined("build", "MCPP_LOCKED=1 asks for a locked resolution");
    // `--managed-only` is checked against the sources prepare decides, which
    // a fast path does not run (mcpp#755).
    if (auto v = mcpp::invocation::get("MCPP_MANAGED_ONLY"); v && *v != "0")
        return fast_path_declined("build", "MCPP_MANAGED_ONLY asks for the sources to be checked");

    // The full path refuses a denied write and names it (design 2026-10-26 §5.5).
    if (mcpp::effects::effect_denied("write-project"))
        return fast_path_declined("build", "the caller denied write-project");
    auto want = fast_path_identity(projectRoot, profile);
    if (!want) return fast_path_declined("build", "the manifest or the request could not be read");
    if (want->strict) return fast_path_declined("build", "reproducibility = \"strict\" asks for the inputs to be checked");

    // #496. A project with build hooks always takes the full path. The fast
    // path is defined as "skip preparation", and `build_start` is specified to
    // run AFTER it — a hook program installed as an `[xlings] deps` entry does
    // not exist until preparation has run. Declining here rather than in
    // cmd_build keeps the decision next to the manifest that answers it; the
    // full path then runs the hooks around run_build_plan.
    if (want->hooksActive) return fast_path_declined("build", "the project declares [hooks], which run on every build");

    // P3: read multi-entry cache and find the entry matching this
    // (target, profile, cache mode) triple. Matching on the target alone served
    // the wrong profile's artifacts, and ignoring the cache mode replayed a
    // cache-reading graph for a request that asked not to read the cache.
    auto entries = read_build_cache(projectRoot);
    const BuildCacheEntry* match = nullptr;
    // A workspace's root package is planned as the workspace's member `.`
    // (selection and group `.`): its record is the project's own.
    for (auto& e : entries) {
        if (e.targetTriple == currentTarget && e.profile == want->profile
            && e.cacheMode == want->cacheMode && e.features == want->features
            && e.toolchainRecorded && e.toolchainRequest == want->toolchainRequest
            && ((e.selection.empty() && e.group.empty()) || (e.selection == "." && e.group == "."))) {
            match = &e;
            break;
        }
    }
    if (!match) return fast_path_declined("build", "no recorded build matches this request");
    if (programs && match->runTargets.empty())
        return fast_path_declined("build", "the recorded build names no program");
    // A STATED TARGET BASE IS A TREE THIS PATH CANNOT SEE CHANGE (design
    // 2026-10-23 §4.9): its identity is measured by prepare, and a sysroot
    // rewritten in place is a different base.
    if (match->runtimeBinding && !match->runtimeBinding->baseIdentity.empty())
        return fast_path_declined("build", "a stated target base is measured on the full path");

    // The directory is written by ninja below, under its locks (mcpp#839,
    // replay_locks). Not taken (the wait limit, or a directory that cannot be
    // locked): the command refuses here rather than waiting again on the full
    // path.
    auto buildLock = replay_locks(*match, *want);
    if (!buildLock) {
        mcpp::ui::error(mcpp::build::dirlock::refused(buildLock.error()));
        return 1;
    }

    // The gates every fast path shares (see admit_recorded_build); what is left
    // here is the project's own tree.
    auto admitted = admit_recorded_build(*match, {
        .request = mcpp::build::request_tag(match->group, want->features),
        .manifest = projectRoot / "mcpp.toml",
        .projectSourcesNewer = [&](std::filesystem::file_time_type ninjaTime) {
            return sources_newer_than(projectRoot, ninjaTime, want->resourceScripts,
                                      want->sources, want->extTable);
        },
    });
    if (!admitted) return fast_path_declined("build", admitted.error());
    const auto& outputDir = admitted->outputDir;
    const auto& ninjaPath = admitted->ninjaPath;
    const auto& validatedBefore = admitted->validated;
    auto runtimeEnvKey = match->runtimeEnvKey;
    auto runtimeEnvValue = match->runtimeEnvValue;

    // All inputs are older than build.ninja → fast-path: just run ninja.
    // C1: this configuration is confirmed current, so the root database is
    // restored here rather than left to whatever a NEXT full build happens to
    // do — a project that never edits a source again would otherwise never
    // see it back.
    restore_root_compile_commands(projectRoot, outputDir, match->rootCompileDb);
    std::chrono::milliseconds elapsed{};
    auto record = fast_path_begin(projectRoot, outputDir, admitted->stateDir);
    auto rc = run_ninja_fast(admitted->ninjaProgram, outputDir, ninjaPath, verbose,
                             runtimeEnvKey, runtimeEnvValue, &elapsed);
    if (!rc) return fast_path_declined("build", "ninja reported a stale graph");
    if (*rc != 0) {
        fast_path_end(record, false);
        return rc;
    }
    if (!mcpp::build::runtime_validation::artifact_snapshot_unchanged(
            validatedBefore))
        return fast_path_declined("build", "ninja relinked an artifact, whose closure the full path validates"); // relinked: full path reconstructs + validates closure
    if (!fast_path_end(record, true)) return 1;
    if (programs)
        for (auto const& [name, exe] : match->runTargets)
            programs->emplace_back(name, (std::filesystem::path(outputDir) / exe).lexically_normal().string());

    // The descriptor the plan recorded (revision 3, §7.3); empty for a record
    // written before it was carried.
    mcpp::build::progress::note_sources(admitted->stateDir);
    mcpp::build::progress::finished(want->profile,
                                    mcpp::build::progress::read_descriptor(outputDir));
    return 0;
}

// The fast path of a command on a workspace (workspace design 2026-09-29
// §15): one record per configuration group of the command's selection, each
// checked the way `try_fast_build` checks a project's record, and the groups'
// graphs replayed when every one is current. A build with nothing to do then
// costs one check per group instead of a plan. The freshness sweep covers the
// trees of the members and of the `path` dependencies each record names, not
// the workspace's whole tree.
export std::optional<int> try_fast_workspace_build(
        const std::filesystem::path& wsRoot,
        const std::vector<std::vector<std::string>>& groups,
        std::string_view requestedProfile, bool verbose, bool no_cache) {
    if (no_cache) return fast_path_declined("workspace", "the build cache is off (--no-cache)");
    if (mcpp::effects::effect_denied("write-project"))
        return fast_path_declined("workspace", "the caller denied write-project");
    if (mcpp::invocation::get("MCPP_LOCKED").value_or("") == "1")
        return fast_path_declined("workspace", "MCPP_LOCKED=1 asks for a locked resolution");
    // `--managed-only` is checked against the sources prepare decides, which
    // a fast path does not run (mcpp#755).
    if (auto v = mcpp::invocation::get("MCPP_MANAGED_ONLY"); v && *v != "0")
        return fast_path_declined("workspace", "MCPP_MANAGED_ONLY asks for the sources to be checked");
    auto join = [](const std::vector<std::string>& v) {
        std::string out;
        for (auto const& x : v) { if (!out.empty()) out += '\x1e'; out += x; }
        return out;
    };
    std::vector<std::string> request;
    for (auto const& g : groups) request.insert(request.end(), g.begin(), g.end());
    const auto selection = join(request);
    const auto entries = read_build_cache(wsRoot);

    struct Ready {
        std::filesystem::path outputDir, stateDir, ninjaPath;
        std::string ninjaProgram, runtimeEnvKey, runtimeEnvValue, rootCompileDb;
        mcpp::build::runtime_validation::ArtifactSnapshot validated;
    };
    std::vector<Ready> ready;
    std::vector<std::shared_ptr<mcpp::home::FileLock>> locks;
    std::string profile;
    std::error_code ec;
    const auto wsToml = std::filesystem::last_write_time(wsRoot / "mcpp.toml", ec);
    if (ec) return fast_path_declined("workspace", "the workspace's mcpp.toml cannot be read");
    for (auto const& g : groups) {
        auto want = fast_path_identity(wsRoot / g.front(), requestedProfile);
        if (!want) return fast_path_declined("workspace", "a member's manifest could not be read");
        if (want->strict)
            return fast_path_declined("workspace", "reproducibility = \"strict\" asks for the inputs to be checked");
        for (auto const& mp : g) {
            auto w = mp == g.front() ? want : fast_path_identity(wsRoot / mp, requestedProfile);
            if (!w) return fast_path_declined("workspace", "a member's manifest could not be read");
            if (w->hooksActive)
                return fast_path_declined("workspace", "a member declares [hooks], which run on every build");
        }
        const auto group = join(g);
        const BuildCacheEntry* match = nullptr;
        for (auto const& e : entries)
            if (e.targetTriple.empty() && e.profile == want->profile
                && e.cacheMode == want->cacheMode && e.features.empty()
                && e.toolchainRecorded && e.toolchainRequest == want->toolchainRequest
                && e.selection == selection && e.group == group) { match = &e; break; }
        if (!match) return fast_path_declined("workspace", "no recorded build matches this selection");
        // Each group's directory under its own locks (replay_locks). Groups
        // are visited in one order by every command, so two never wait on
        // each other.
        auto groupLock = replay_locks(*match, *want);
        if (!groupLock) {
            mcpp::ui::error(mcpp::build::dirlock::refused(groupLock.error()));
            return 1;
        }
        locks.insert(locks.end(), groupLock->begin(), groupLock->end());
        // The gates every fast path shares (see admit_recorded_build). A
        // workspace has no project tree of its own to sweep: its members are
        // recorded roots, each classified by its own package.
        auto admitted = admit_recorded_build(*match, {
            .request = mcpp::build::request_tag(group, {}),
            .manifest = wsRoot / "mcpp.toml",
            .manifestName = "the workspace's mcpp.toml",
            .treesName = "a member's or a path dependency's",
        });
        if (!admitted) return fast_path_declined("workspace", admitted.error());
        ready.push_back({admitted->outputDir, admitted->stateDir, admitted->ninjaPath,
                         admitted->ninjaProgram, match->runtimeEnvKey,
                         match->runtimeEnvValue, match->rootCompileDb, std::move(admitted->validated)});
        profile = want->profile;
    }

    if (ready.size() > 1) {
        std::vector<std::filesystem::path> dirs;
        for (auto const& r : ready) dirs.push_back(r.outputDir);
        publish_workspace_compile_commands(wsRoot, dirs, ready.front().rootCompileDb);
    }
    // With more than one configuration, a package's line names its own.
    mcpp::build::progress::configurations(ready.size());
    for (auto& r : ready) {
        if (ready.size() == 1) restore_root_compile_commands(wsRoot, r.outputDir, r.rootCompileDb);
        std::chrono::milliseconds elapsed{};
        // The group's record, restated as the single project's fast path
        // restates it: `--message-format json` reports the artifacts of a
        // workspace replayed as it reports those of a package (docs/50 §9).
        auto record = fast_path_begin(wsRoot, r.outputDir, r.stateDir);
        auto rc = run_ninja_fast(r.ninjaProgram, r.outputDir, r.ninjaPath,
                                 verbose, r.runtimeEnvKey, r.runtimeEnvValue, &elapsed);
        if (!rc) return fast_path_declined("workspace", "ninja reported a stale graph");
        if (*rc != 0) {
            fast_path_end(record, false);
            return rc;
        }
        if (!mcpp::build::runtime_validation::artifact_snapshot_unchanged(r.validated))
            return fast_path_declined("workspace", "ninja relinked an artifact, whose closure the full path validates");
        if (!fast_path_end(record, true)) return 1;
        mcpp::build::progress::note_sources(r.stateDir);
    }
    // The groups share the profile, and so its descriptor.
    mcpp::build::progress::finished(
        profile, ready.empty() ? std::string{}
                               : mcpp::build::progress::read_descriptor(ready.front().outputDir));
    return 0;
}

// THE BLANK LINE AFTER THE `Running` LINE BELONGS TO THAT LINE. It separates
// mcpp's narration from the program's output on a terminal, so it is narration
// as well: written to the stream the `Running` line was written to (standard
// error) and, like it, not under `--quiet`. It used to be a bare `println` to
// standard output, so `mcpp run -q` wrote one empty line in front of the
// program's own output, and `mcpp run -q > file` began with it (measured with
// 2026.9.30.2, `od -c`). Both streams are flushed after it, so that nothing
// mcpp wrote is still buffered when the program starts writing to the same
// terminal.
void run_separator() {
    mcpp::ui::line("");
    mcpp::ui::flush();
}

// THE PROGRAM OWNS THE TERMINAL FROM THE `Running` LINE ON, and nothing of
// mcpp runs after it: on POSIX mcpp is replaced by the program
// (process::run_foreground). The live report is closed, which restores the
// terminal's mode, and the run's closing notices are printed now, before the
// `Running` line, because after the program there is no mcpp left to print
// them.
void yield_terminal() {
    mcpp::build::progress::close();
    mcpp::diag::print_closing();
}

// A SCRIPT WHOSE `#!` INTERPRETER IS NOT THERE (#621), said before the
// artefact is executed directly: the refusal is the interpreter's own and
// comes after mcpp has handed the process over, so nothing of mcpp follows it.
// The PATH searched is the one the artefact receives -- the last value
// `childEnv` gives it, else this invocation's -- since that is the one `env`
// searches.
void note_missing_interpreter(const mcpp::build::BuildContext& ctx, const std::filesystem::path& exe,
                              const std::vector<std::pair<std::string, std::string>>& childEnv) {
    std::string path = mcpp::invocation::get("PATH").value_or("");
    for (auto const& [key, value] : childEnv)
        if (key == "PATH") path = value;
    // The managed spec the build used, which the remedy's commands name.
    std::string toolchain;
    for (auto const& s : ctx.sources)
        if (s.subject == "toolchain.build" && s.cls == mcpp::build::SourceClass::Managed) toolchain = s.value;
    if (auto note = mcpp::build::runner_lookup::missing_interpreter_note(exe, path, toolchain); !note.empty())
        mcpp::diag::note("run/missing-interpreter", note);
}

// mcpp#225 (E2): `mcpp run`'s fast path. Mirrors try_fast_build's
// fingerprint/freshness gate against the SAME cache entry `mcpp build`
// wrote (targetTriple == "" — a HOST build; see the precondition below), then
// on a hit runs ninja and execs the cached run-target directly — skipping
// prepare_build (toolchain resolution + full modgraph scan) entirely.
// Returns nullopt when there's no usable cache entry (build_run_target
// falls back to the full prepare_build path, which also refreshes the
// cache for next time), an exit code otherwise.
// `mcpp run --print-launch` (design 2026-10-26 §5.3): build, then print how
// the program would be started -- the `mcpp.launch` envelope -- instead of
// starting it. Read at the one point where `run` composes the spawn, so the
// description is the run's own composition, not a second derivation of it.
bool& print_launch_flag() {
    static bool on = false;
    return on;
}
export void set_print_launch(bool on) { print_launch_flag() = on; }

// `--print-launch --message-format json` (design 2026-11-07 §4.9): the build's
// events stream before the envelope, so the envelope is the stream's last line.
bool& launch_stream_flag() {
    static bool on = false;
    return on;
}
export void set_launch_stream(bool on) { launch_stream_flag() = on; }

void emit_launch(const mcpp::wire::Envelope& env) {
    if (launch_stream_flag()) mcpp::ui::terminal::write_protocol_stdout(mcpp::wire::text(mcpp::wire::to_json(env)) + "\n");
    else mcpp::wire::emit(env);
}

// THE LAUNCH THE FULL PATH COMPOSED, RECORDED FOR THE FAST PATH (design
// 2026-11-07 §4.9). A launch description is the run's own composition, and only
// the full path composes all of it: the runner, the execution host, the files
// a runner carries, the named runners of `configuration`. It is recorded in the
// configuration's directory, without this request's program arguments. The fast
// path describes the launch from the record only when the launch it composes
// itself -- the one `mcpp run` executes there -- is the recorded one, field for
// field; otherwise the full path describes it and records it again. The
// description is therefore the full path's by construction, and no list of the
// cases the fast path cannot compose is kept.
std::filesystem::path launch_record_path(const std::filesystem::path& outputDir,
                                         const std::filesystem::path& exe) {
    return outputDir / "launch" / (exe.filename().string() + ".json");
}

void record_launch(const std::filesystem::path& outputDir, const std::filesystem::path& exe,
                   nlohmann::json data, std::size_t arguments) {
    auto& argv = data["argv"];
    for (std::size_t i = 0; i < arguments && !argv.empty(); ++i) argv.erase(argv.size() - 1);
    data.erase("cwd");
    std::error_code ec;
    const auto path = launch_record_path(outputDir, exe);
    std::filesystem::create_directories(path.parent_path(), ec);
    const auto staged = std::filesystem::path(path.string() + ".tmp");
    {
        std::ofstream out(staged, std::ios::binary | std::ios::trunc);
        out << mcpp::wire::text(data);
        if (!out) return;   // a description without a record: the next one takes the full path
    }
    std::filesystem::rename(staged, path, ec);
}

std::expected<nlohmann::json, std::string>
recorded_launch(const std::filesystem::path& outputDir, const std::filesystem::path& exe,
                const nlohmann::json& composed) {
    std::ifstream in(launch_record_path(outputDir, exe), std::ios::binary);
    if (!in) return std::unexpected("no launch the full path composed is recorded");
    auto record = nlohmann::json::parse(in, nullptr, false);
    if (record.is_discarded() || !record.is_object())
        return std::unexpected("the recorded launch cannot be read");
    for (const char* field : {"argv", "env", "via", "program"})
        if (record.value(field, nlohmann::json()) != composed.value(field, nlohmann::json()))
            return std::unexpected(std::format("the recorded launch has another {}: {} where this path composes {}",
                field, record.value(field, nlohmann::json()).dump(), composed.value(field, nlohmann::json()).dump()));
    return record;
}

std::optional<int> try_fast_run(const std::filesystem::path& projectRoot, std::string_view profile,
                                const std::optional<std::string>& targetName,
                                std::span<const std::string> passthrough) {
    // Same reason as try_fast_build's: this path skips resolution, and
    // `--locked` is an assertion about resolution.
    if (mcpp::invocation::get("MCPP_LOCKED").value_or("") == "1")
        return fast_path_declined("run", "MCPP_LOCKED=1 asks for a locked resolution");
    if (!run_files_setting().empty())
        return fast_path_declined("run", "the run names files (--file): its working directory is prepared on the full path");
    // `--managed-only` is checked against the sources prepare decides, which
    // a fast path does not run (mcpp#755).
    if (auto v = mcpp::invocation::get("MCPP_MANAGED_ONLY"); v && *v != "0")
        return fast_path_declined("run", "MCPP_MANAGED_ONLY asks for the sources to be checked");
    if (mcpp::effects::effect_denied("write-project"))
        return fast_path_declined("run", "the caller denied write-project");
    auto want = fast_path_identity(projectRoot, profile);
    if (!want) return fast_path_declined("run", "the manifest or the request could not be read");
    if (want->strict) return fast_path_declined("run", "reproducibility = \"strict\" asks for the inputs to be checked");

    // THE precondition of this whole function: it exec's the cached
    // artifact itself, so it is only ever valid when that artifact is for THIS
    // machine.
    //
    // The header above used to justify matching `targetTriple == ""` with
    // "`mcpp run` never takes a --target flag". The caller does guard the
    // flag — but a project can name its target in the MANIFEST instead, and
    // that spelling never reaches the cache key, so a cross build's entry is
    // written as "" and read back as if it were a host build.
    //
    // Measured on the shipped 2026.8.19.2, on the first two commands a
    // bare-metal user runs after `mcpp new`:
    //
    //     $ mcpp build && mcpp run
    //          Running `target/riscv64-none-elf/…/bin/blinky`   ← no emulator
    //     exit=1
    //
    // `mcpp run` alone was correct; only build-then-run reached the cache. So
    // the fast path is off whenever a default target is declared, and the full
    // prepare — which is what resolves the runner — takes over.
    if (!want->defaultTarget.empty()) return fast_path_declined("run", "the manifest names a default target");
    if (!want->environmentTarget.empty()) return fast_path_declined("run", "the environment names a default target");

    auto entries = read_build_cache(projectRoot);
    const BuildCacheEntry* match = nullptr;
    for (auto& e : entries) {
        if (e.targetTriple.empty() && e.profile == want->profile
            && e.cacheMode == want->cacheMode && e.features == want->features
            && e.toolchainRecorded && e.toolchainRequest == want->toolchainRequest
            && e.selection.empty()) {
            match = &e;
            break;
        }
    }
    if (!match || match->runTargets.empty()) return fast_path_declined("run", "no recorded build has a program to run");
    // A runner declared for the host target (a wrapper such as valgrind, or
    // a triple that is native here but carries an emulator) is consulted on
    // the prepare path through choose_runner. This path has no manifest to
    // read the template from, and executing the artifact bare here while the
    // other door wraps it would make the second `mcpp run` behave differently
    // from the first. The entry records the fact; the fast path declines.
    if (match->runnerDeclared) return fast_path_declined("run", "a runner is declared");
    if (match->runtimeBinding && !match->runtimeBinding->baseIdentity.empty())
        return fast_path_declined("run", "a stated target base is measured on the full path");
    // The same reasoning one axis over: this entry was written by a verb that
    // installed less than a run needs, so taking it would execute with a
    // declared tool absent. prepare_build provisions the difference.
    if (match->runTierPending) return fast_path_declined("run", "the run tier is not yet decided");
    // The PATH is composed from what the build recorded (mcpp#926); an entry
    // that cannot say it would start the program with another PATH than the
    // full path gives.
    if (!match->runPathRecorded) return fast_path_declined("run", "the recorded build predates the program's PATH");

    // Locate the requested run-target before doing any filesystem freshness
    // work — an unrecognized name falls back to prepare_build, which gives
    // a proper "no binary target 'x' found" error instead of a silent miss.
    const std::pair<std::string, std::string>* chosen = nullptr;
    for (auto& rt : match->runTargets) {
        if (targetName && rt.first != *targetName) continue;
        chosen = &rt;
        if (targetName) break;
    }
    if (!chosen) return fast_path_declined("run", "the requested program is not among the recorded ones");

    // Under the directory's lock while ninja writes it, released before the
    // program starts: a program that runs for an hour holds nothing, and a
    // build of the same configuration meanwhile proceeds (mcpp#839).
    auto buildLock = replay_locks(*match, *want);
    if (!buildLock) {
        mcpp::ui::error(mcpp::build::dirlock::refused(buildLock.error()));
        return kRunBuildFailed;
    }

    // The gates every fast path shares (see admit_recorded_build), for the
    // reason `mcpp run` is among the paths that need them: it execs the
    // artifact itself, so an entry that cannot say which engine wrote it, or
    // which runtime the program needs, must not be taken. What is left here is
    // the project's own tree, as for try_fast_build; a graph that is not the
    // plain build's does not build the run target at all (#407), so ninja
    // against it would report success and then exec a stale or absent binary.
    auto admitted = admit_recorded_build(*match, {
        .request = mcpp::build::request_tag({}, want->features),
        .manifest = projectRoot / "mcpp.toml",
        .projectSourcesNewer = [&](std::filesystem::file_time_type ninjaTime) {
            return sources_newer_than(projectRoot, ninjaTime, want->resourceScripts,
                                      want->sources, want->extTable);
        },
    });
    if (!admitted) return fast_path_declined("run", admitted.error());
    const auto& outputDir = admitted->outputDir;
    const auto& ninjaPath = admitted->ninjaPath;
    const auto& validatedBefore = admitted->validated;

    // Fresh → run ninja (picks up any incremental object/link work) then
    // exec the cached exe path directly. C1, same reason as try_fast_build's.
    restore_root_compile_commands(projectRoot, outputDir, match->rootCompileDb);
    auto record = fast_path_begin(projectRoot, outputDir, admitted->stateDir);
    auto rc = run_ninja_fast(admitted->ninjaProgram, outputDir, ninjaPath, /*verbose=*/false,
                             match->runtimeEnvKey, match->runtimeEnvValue);
    if (!rc) return fast_path_declined("run", "ninja reported a stale graph");
    if (*rc != 0) {
        fast_path_end(record, false);
        return kRunBuildFailed;
    }
    if (!mcpp::build::runtime_validation::artifact_snapshot_unchanged(
            validatedBefore))
        return fast_path_declined("run", "ninja relinked an artifact, whose closure the full path validates"); // never execute an artifact not validated for this binding
    if (!fast_path_end(record, true)) return 1;
    buildLock->clear();

    // The cache records the program's path with `/`; the full path spells it
    // natively (`bin\app.exe` on Windows), and so does this one, so that the
    // two compose the same argv.
    auto exe = outputDir / std::filesystem::path(chosen->second).make_preferred();
    auto pathCtx = mcpp::fetcher::make_path_ctx(/*cfg=*/nullptr, projectRoot);
    std::vector<std::pair<std::string, std::string>> childEnv;
    if (!match->runEnvKey.empty() && !match->runEnvValue.empty())
        childEnv.emplace_back(match->runEnvKey, match->runEnvValue);
    // ...and exactly the environment declaration snapshot used by the build.
    // Installing/changing a provider invalidates the fast path via the SubOS
    // manifest mtime check; this invocation never mixes a new run contract
    // with objects built under the old one.
    for (auto& kv : mcpp::runtime::resolve_runtime_environment(
             *match->runtimeBinding,
             [](std::string_view v) -> std::optional<std::string> {
                 return mcpp::invocation::get(v);
             }))
        childEnv.push_back(std::move(kv));
    // ...and the PATH the full path composes, from the directories it recorded.
    {
        std::vector<std::filesystem::path> dirs(match->runPathDirs.begin(), match->runPathDirs.end());
        if (auto value = mcpp::runtime::launch_env::child_path(dirs, {}); !value.empty())
            childEnv.emplace_back("PATH", value);
    }

    // `--print-launch`: the recorded launch, when it is the one this path executes.
    if (print_launch_flag()) {
        nlohmann::json composed = mcpp::build::result::to_json(
            mcpp::build::result::Launch{{exe.string()}, childEnv, {}, ""});
        composed["program"] = exe.generic_string();
        auto described = recorded_launch(outputDir, exe, composed);
        if (!described) return fast_path_declined("run", described.error());
        yield_terminal();
        mcpp::ui::status("Running",
            std::format("`{}`", shown_program(projectRoot, outputDir, admitted->stateDir, exe, pathCtx)));
        run_separator();
        mcpp::wire::Envelope env{.kind = "mcpp.launch",
                                 .effects = {mcpp::wire::Effect::ReadProject,
                                             mcpp::wire::Effect::WriteProject}};
        env.data = std::move(*described);
        for (auto& a : passthrough) env.data["argv"].push_back(a);
        env.data["cwd"] = std::filesystem::current_path().generic_string();
        emit_launch(env);
        return 0;
    }

    yield_terminal();
    mcpp::ui::status("Running",
        std::format("`{}`", shown_program(projectRoot, outputDir, admitted->stateDir, exe, pathCtx)));
    run_separator();
    std::vector<std::string> argv;
    argv.push_back(exe.string());
    for (auto& a : passthrough) argv.push_back(a);

    // Same contract as the prepare path below: a refused spawn is reported and
    // exits in the 125-127 band, never folded into the artifact's own status.
    // No runner can be declared for an entry this path accepts (see the
    // `runnerDeclared` gate above), so the artifact is the only thing that
    // could have been refused.
    int spawnErr = 0;
    const int exitRc = mcpp::run::run_foreground(argv, childEnv, &spawnErr);
    if (spawnErr != 0) {
        using namespace mcpp::build::runner_lookup;
        const auto triple = mcpp::toolchain::triple::host_triple().str();
        if (classify(spawnErr) == SpawnClass::Unloadable)
            mcpp::ui::error(unrunnable_message(triple, exe, spawnErr));
        else
            mcpp::ui::error(spawn_failed_message(exe.string(), spawnErr));
        return launcher_status(spawnErr);
    }
    return exitRc;
}

// The runner-resolution + exec tail shared by every way `build_run_target`
// can arrive at an artifact to run: the ordinary link output, or (#622 A10)
// the distributable `mcpp pack --format <name>` reported. Everything from
// here on asks only `ctx` and `exe` — which runner applies is a property of
// the project and the resolved triple, not of how the artifact was produced,
// and that is the whole point of `--format` reusing this tail rather than
// inventing a second resolution.
int run_artifact_via_runner(mcpp::build::BuildContext& ctx,
                            const std::filesystem::path& exe,
                            std::span<const std::string> passthrough,
                            bool no_runner,
                            std::string_view runner_name,
                            // Non-empty when `exe` is the distributable a
                            // `--format` pack reported; `runner_from_format`
                            // says the named runner was chosen by that name
                            // rather than typed with `--runner`.
                            std::string_view format_name = {},
                            bool runner_from_format = false) {
    auto pathCtx = mcpp::fetcher::make_path_ctx(/*cfg=*/nullptr, ctx.projectRoot);
    std::vector<std::string> argv;
    // An artifact this machine cannot execute — a freestanding image by
    // construction, a hosted cross artifact by circumstance — needs something
    // to stand in front of it. The runner template says what; mcpp never
    // guesses one, because which emulator and which machine model are facts
    // about the board or the host (see mcpp.freestanding.runner and
    // mcpp.build.runner_lookup). One read point decides for both `run` and
    // `test`: choose_runner.
    //
    // Two producers, and the precedence is the ordinary one: what the author
    // of THIS project wrote beats what a dependency supplied. The dependency
    // is the normal case on bare metal — a board-support package knows the
    // emulator, its machine model and its firmware mode, and computes the
    // absolute path that a static manifest cannot. The explicit key exists for
    // the other case: swapping `-bios default` for `-bios none -semihosting`
    // while debugging, or naming `qemu-aarch64-static` for a cross target.
    const bool isRunSlot = runner_name.empty();
    const std::string slotName{runner_name};
    const bool namedRunner = !runner_name.empty() && !runner_from_format;
    auto choice = choose_device_action(ctx, runner_name, no_runner, namedRunner);
    if (choice.notEnabled) {
        mcpp::ui::error(not_enabled_message(choice));
        return 2;
    }
    if (!choice.missing.empty()) {
        if (auto why = install_runner_packages(choice); !why.empty()) {
            mcpp::ui::error(why);
            return 2;
        }
        choice = choose_device_action(ctx, runner_name, no_runner, namedRunner);
    }
    if (!choice.unplaced.empty()) {
        mcpp::ui::error(unplaced_message(choice));
        return 2;
    }
    if (choice.ignored)
        mcpp::ui::info("note", std::format(
            "--no-runner: ignoring the runner declared for {}", choice.tripleKey));
    if (choice.fromManifest)
        mcpp::ui::info("note", std::format(
            "[target.{}] overrides the {} a dependency supplied",
            choice.tripleKey,
            isRunSlot ? std::string("runner")
                      : std::format("runner '{}'", slotName)));
    // THE THREE NEW SLOTS HAVE NO FALLBACK, AND `run` STILL DOES.
    //
    // An artefact with no runner on a hosted target is executed directly, and
    // that is right: the host can run it. There is no such reading of "no
    // flasher" — nothing else writes an image to a device — so an empty
    // template is an error for those three on EVERY target, not only a
    // freestanding one. Saying "nothing is configured" beats doing something
    // that was never asked for.
    if (!isRunSlot && choice.tmpl.empty()) {
        // AND THE MESSAGE LISTS WHAT THIS PROJECT DOES HAVE. A name the
        // engine does not know is usually a typo or a missing feature, and
        // "no such runner" alone leaves the reader guessing which.
        std::string have;
        for (auto const& [n, _] : ctx.manifest.buildConfig.namedRunners)
            have += (have.empty() ? "" : ", ") + n;
        mcpp::ui::error(std::format("this project has no runner named '{}' for '{}'.\n"
            "       Available: {}\n"
            "       A package supplies one with `mcpp::runner(\"{}\", …)`, or a\n"
            "       project declares it:\n"
            "\n"
            "           [target.{}.runners]\n"
            "           {} = [\"<tool>\", \"<args>\", \"{{}}\"]\n"
            "\n"
            "       The artefact path is appended, or substituted for `{{}}`.",
            slotName, choice.tripleKey,
            have.empty() ? "(none — no package in this graph supplies a named runner)"
                         : have,
            slotName, choice.tripleKey, slotName));
        return 2;
    }
    if (isRunSlot && choice.freestanding && choice.tmpl.empty()) {
        mcpp::ui::error(mcpp::freestanding::no_runner_message(choice.tripleKey) + other_hosts_note(choice));
        return 2;
    }
    // A DISTRIBUTABLE THAT IS A DIRECTORY, AND NOTHING TO RUN IT (#634 B3).
    //
    // An application bundle is a directory. Handed to the kernel, it came back
    // as `could not be started: Permission denied (error 13)` with status 126
    // (measured on macos-15), a sentence about permissions for a request that
    // lacked a runner. The status stays 126 -- found, and not executable -- and
    // the sentence names the runner that would reach it, before any spawn.
    std::error_code dirEc;
    if (!format_name.empty() && choice.tmpl.empty()
        && std::filesystem::is_directory(exe, dirEc)) {
        mcpp::ui::error(std::format("--pkg-format {} produced a directory, '{}', and no runner reaches it.\n"
            "       A directory is not executed directly: a runner named '{}' runs\n"
            "       it. A package supplies one with `mcpp::runner(\"{}\", …)`, or the\n"
            "       project declares it:\n"
            "\n"
            "           [target.{}.runners]\n"
            "           {} = [\"<tool>\", \"{{}}\"]",
            format_name, mcpp::ui::shorten_path(exe, pathCtx),
            format_name, format_name, choice.tripleKey, format_name));
        return 126;
    }
    if (isRunSlot) {
        if (auto why = unreachable_execution(ctx, choice, no_runner)) {
            mcpp::ui::error(*why);
            return 2;
        }
    }
    // The execution host's wrapper, in front of everything (§3.7).
    // `--no-runner` states the triple is native here: neither applies.
    ExecutionHost host;
    if (!no_runner) {
        host = locate_run_under(ctx, choice.tripleKey);
        if (!host.error.empty()) {
            mcpp::ui::error(host.error);
            return 2;
        }
    }
    std::optional<std::filesystem::path> runtimeFilesList;
    std::vector<std::pair<std::string, std::filesystem::path>> carriedFiles;
    // THE RUN'S WORKING DIRECTORY (design 2026-11-16 §5.3): prepared when the
    // run names files, before the launch is composed, so that a launch
    // described instead of started (`--print-launch`) names a directory that
    // holds them.
    std::optional<PreparedRunDir> runDir;
    if (!run_files_setting().empty()) {
        static std::atomic<unsigned> serial{0};
        const auto self = mcpplibs::os::process::self();
        auto prepared = prepare_run_dir(ctx.outputDir, std::format("run-{}-{}", self ? self->id : 0, serial.fetch_add(1)),
                                        run_files_setting());
        if (!prepared) {
            mcpp::ui::error(prepared.error());
            return 2;
        }
        runDir = std::move(*prepared);
        mcpp::log::verbose("run", std::format("the working directory is {}", runDir->dir.generic_string()));
    }
    const std::vector<std::pair<std::string, std::filesystem::path>> noRunFiles;
    auto const& runFiles = runDir ? runDir->files : noRunFiles;
    if (!choice.tmpl.empty()) {
        // The program is located by mcpp, not by posix_spawnp: a declared
        // payload's bin/ and then its root, then PATH — see runner_lookup for the shim
        // measurement that makes the order matter. Not found anywhere is
        // decided here, before any spawn, and is an error rather than a
        // fallback to bare execution (#544, D1): running the artifact under a
        // different interpreter with different arguments is the failure the
        // runner key exists to prevent.
        auto tmpl = choice.tmpl;
        auto found = mcpp::build::runner_lookup::locate(
            tmpl.front(), ctx.xlingsDepBinDirs, mcpp::invocation::get("PATH").value_or(""));
        auto tool = runner_tool(ctx, tmpl.front(), choice.tripleKey, no_runner);
        if (!tool) {
            mcpp::ui::error(tool.error());
            return 2;
        }
        if (*tool) found.program = (*tool)->program;
        if (!found.program) {
            mcpp::ui::error(mcpp::build::runner_lookup::not_found_message(
                    choice.tripleKey, tmpl.front(), found.searched));
            return 2;
        }
        tmpl.front() = found.program->string();
        argv = mcpp::freestanding::expand(tmpl, exe);
        for (auto& a : passthrough) argv.push_back(a);
        // What the runner has to carry with the artifact. A distributable
        // holds its own files, so its list is empty and still exists.
        carriedFiles = format_name.empty() ? runtime_files_for(ctx, exe)
                                           : std::vector<std::pair<std::string, std::filesystem::path>>{};
        auto listedFiles = carriedFiles;
        listedFiles.insert(listedFiles.end(), runFiles.begin(), runFiles.end());
        auto listed = write_runtime_files_list(ctx, exe, listedFiles);
        if (!listed) {
            mcpp::ui::error(listed.error());
            return 1;
        }
        runtimeFilesList = *listed;
        // The status word is the NAME the package chose, capitalised. The
        // engine has no table of verbs to look one up in, which is the point:
        // `Serve`, `Submit` and `Flash` all read correctly and none is known
        // here. A runner the format's own name selected is still `mcpp run`
        // running something, and says so.
        std::string verb = (isRunSlot || runner_from_format) ? std::string("Running")
                                                             : slotName;
        if (!isRunSlot && !runner_from_format && !verb.empty())
            verb[0] = static_cast<char>(std::toupper(verb[0]));
        yield_terminal();
        mcpp::ui::status(verb, std::format("`{} … {}`", choice.tmpl.front(),
            shown_program(ctx.projectRoot, ctx.outputDir, ctx.plan.state_dir(), exe, pathCtx)));
    } else {
        argv.push_back(exe.string());
        for (auto& a : passthrough) argv.push_back(a);
        yield_terminal();
        mcpp::ui::status("Running", std::format("`{}`",
            shown_program(ctx.projectRoot, ctx.outputDir, ctx.plan.state_dir(), exe, pathCtx)));
    }
    std::optional<std::filesystem::path> runClosure;
    if (!host.prefix.empty()) {
        if (choice.tmpl.empty()) carriedFiles = runtime_files_for(ctx, exe);
        argv.insert(argv.begin(), host.prefix.begin(), host.prefix.end());
        std::string shown;
        for (auto const& a : ctx.runUnder) shown += (shown.empty() ? "" : " ") + a;
        mcpp::ui::status("Via", std::format("{}  [{}]", shown, ctx.runUnderOrigin));
    }
    if (!host.prefix.empty() || !choice.tmpl.empty()) {
        auto closure = write_run_closure(ctx, exe, carriedFiles, "run", choice.tripleKey, {}, runFiles);
        if (!closure) {
            mcpp::ui::error(closure.error());
            return 1;
        }
        runClosure = *closure;
    }

    std::vector<std::pair<std::string, std::string>> childEnv;
    auto [runEnvKey, runEnvValue] = compute_run_env(ctx.plan);
    if (!runEnvKey.empty() && !runEnvValue.empty())
        childEnv.emplace_back(runEnvKey, runEnvValue);
    // ...plus whatever the subos declares for the programs it hosts (#352).
    for (auto& kv : compute_subos_env(ctx.plan)) childEnv.push_back(std::move(kv));
    if (runtimeFilesList)
        childEnv.emplace_back(std::string(kRuntimeFilesEnv), runtimeFilesList->string());
    if (runClosure)
        for (auto& kv : run_contract_env(ctx, exe, "run", choice.tripleKey, *runClosure))
            childEnv.push_back(std::move(kv));
    // The child's PATH, as a build program's and a test's (mcpp#926).
    if (auto pathVal = child_path_of(ctx, Child::Run); !pathVal.empty()) childEnv.emplace_back("PATH", pathVal);
    for (auto const& kv : ctx.statedEnvironmentVars) childEnv.push_back(kv);
    if (choice.tmpl.empty() && host.prefix.empty() && !print_launch_flag())
        note_missing_interpreter(ctx, exe, childEnv);
    run_separator();

    // Direct exec (no /bin/sh): the loader env reaches ONLY the target child,
    // never mcpp or a host shell. Fixes the bundled-glibc-vs-host-libtinfo
    // crash on newer-glibc distros.
    //
    // A refused spawn is typed and reported here, and exits in the 125-127 band
    // — never inside the range the program itself owns. With a runner the
    // failure is the runner's own (verbatim errno, no advice); without one,
    // ENOEXEC is the kernel saying this host cannot load the artifact, and the
    // message carries the key that would change that. Anything else is reported
    // as itself — EACCES is a permission problem, not an absence.
    // The build directory's lock goes before the program starts (mcpp#839):
    // exec closes the descriptor on POSIX, but Windows waits for the child.
    ctx.buildLock.reset();
    if (print_launch_flag()) {
        mcpp::build::result::Launch launch{argv, childEnv,
                                           runDir ? runDir->dir.generic_string()
                                                  : std::filesystem::current_path().generic_string(),
                                           !host.prefix.empty() ? "run_under"
                                           : !choice.tmpl.empty() ? "runner" : ""};
        mcpp::wire::Envelope env{.kind = "mcpp.launch",
                                 .effects = {mcpp::wire::Effect::ReadProject,
                                             mcpp::wire::Effect::WriteProject}};
        env.data = mcpp::build::result::to_json(launch);
        env.data["program"] = exe.generic_string();
        env.data["configuration"] = launch_configuration(ctx);
        record_launch(ctx.outputDir, exe, env.data, passthrough.size());
        emit_launch(env);
        return 0;
    }
    int spawnErr = 0;
    int rc = 0;
    if (runDir) {
        // mcpp waits for the program, which runs in the prepared directory,
        // and removes the directory after it: the program is not exec'd.
        mcpp::run::Options o;
        o.env = childEnv;
        o.cwd = runDir->dir.string();
        o.input = mcpp::run::Input::inherit;
        o.streams = mcpp::run::Streams::inherit;
        o.report_spawn_failure = false;
        // The directory is the run's: removed after it, and by the interrupt
        // watcher when a request ends mcpp while the program runs, so no
        // `run-<pid>-<n>` is left behind (mcpp waits here; it cannot exec).
        const auto removeDir = [dir = runDir->dir] {
            std::error_code rmEc;
            std::filesystem::remove_all(dir, rmEc);
        };
        const int cleanup = mcpp::run::add_cleanup(removeDir);
        auto r = mcpp::run::execute(argv, o);
        mcpp::run::remove_cleanup(cleanup);
        rc = r.exit_code;
        spawnErr = r.spawn_error;
        removeDir();
    } else {
        rc = mcpp::run::run_foreground(argv, childEnv, &spawnErr);
    }
    if (spawnErr != 0) {
        using namespace mcpp::build::runner_lookup;
        if (!choice.tmpl.empty() || !host.prefix.empty())
            mcpp::ui::error(spawn_failed_message(argv.front(), spawnErr));
        else if (classify(spawnErr) == SpawnClass::Unloadable)
            mcpp::ui::error(unrunnable_message(choice.tripleKey, exe, spawnErr));
        else
            mcpp::ui::error(spawn_failed_message(exe.string(), spawnErr));
        return launcher_status(spawnErr);
    }
    return rc;
}

// `mcpp run` driver: build, locate the binary target, exec it with the
// resolved runtime environment. `package_filter` (`-p`/`--package`) scopes
// a workspace invocation to one member — single-member only, no
// `--workspace` fan-out (running N binaries in one invocation isn't a
// coherent "run"). Threaded straight to prepare_build's BuildOverrides,
// which already does the member switch (basename OR member path — the same
// rule mcpp::project::resolve_member_dir documents for build/test).
// THE LEG `mcpp run` RUNS (SPEC-015 §3.2). One program runs, so of several
// legs one is chosen: the first this machine reaches -- by the rule `mcpp
// run` refuses an unreachable target with (`unreachable_execution`) --
// trying this machine's architecture first. Each leg is planned to be asked,
// and only the chosen one is kept and built. A member of a set its platform
// does not serve is passed over, as the build of the set leaves it out.
struct ChosenLeg {
    std::string  triple;
    BuildContext ctx;
};
std::optional<ChosenLeg> choose_run_leg(std::span<const mcpp::toolchain::target_set::Leg> legs,
                                        const BuildOverrides& base, bool noRunner) {
    std::vector<const mcpp::toolchain::target_set::Leg*> order;
    for (int pass = 0; pass < 2; ++pass)
        for (auto const& l : legs) {
            auto t = mcpp::toolchain::triple::parse(l.triple);
            const bool native = t && t->arch == mcpp::toolchain::triple::host_triple().arch;
            if (native == (pass == 0)) order.push_back(&l);
        }
    std::vector<std::string> passed;
    for (auto const* leg : order) {
        BuildOverrides o = base;
        o.target_triple = leg->triple;
        o.will_run = true;
        (void)refusal::take();
        auto ctx = prepare_build(/*print_fp=*/false, /*includeDevDeps=*/false, {}, o);
        if (!ctx) {
            if (!leg->fromSet.empty() && refusal::take() == refusal::Code::PlatformTargetUnserved) {
                passed.push_back(std::format("{}: its platform does not serve it", leg->triple));
                continue;
            }
            mcpp::ui::error(std::format("the {} leg: {}", leg->triple, ctx.error()));
            return std::nullopt;
        }
        const auto chosen = choose_runner(*ctx, noRunner);
        const auto key = chosen.tripleKey;
        if (auto why = unreachable_execution(*ctx, chosen, noRunner)) {
            passed.push_back(std::format("{}: {}", leg->triple, why->substr(0, why->find('\n'))));
            continue;
        }
        for (auto const& p : passed) mcpp::diag::note("build", std::format("not run here -- {}", p));
        mcpp::ui::info("Leg", std::format("{} (of {} targets)", leg->triple, legs.size()));
        return ChosenLeg{leg->triple, std::move(*ctx)};
    }
    std::string why;
    for (auto const& p : passed) why += "\n    " + p;
    mcpp::ui::error(std::format("no leg of this run is reached on this {} machine:{}",
                                mcpp::toolchain::platform::host_arch, why));
    return std::nullopt;
}

export int build_run_target(const std::optional<std::string>& targetName,
                            std::span<const std::string> passthrough,
                            const std::string& package_filter = {},
                            const std::string& cache_mode = {},
                            bool no_cache = false,
                            const std::string& target_triple = {},
                            bool no_runner = false,
                            // The NAME of the way to reach the artefact.
                            // Empty is the default runner — `mcpp run`. Any
                            // other value came from `--runner <name>` and the
                            // engine has never seen it before.
                            std::string_view runner_name = {},
                            // THE TWO AXES `build` AND `test` HAVE ALWAYS
                            // TAKEN, AND `run` DID NOT.
                            //
                            // Both change WHAT IS BUILT, so a `run` that could
                            // not express them could only ever execute whatever
                            // a previous `build` happened to leave behind — and
                            // there is no spelling of `mcpp run` that runs a
                            // release artefact, or one built with a feature on.
                            //
                            // It is the shape the whole device surface is built
                            // around: a board package expresses "emulator" and
                            // "hardware" as features, so `mcpp run --features
                            // hardware` is the command a developer types when
                            // the board arrives. Without this it was the one
                            // scenario the design's own example could not run.
                            const std::string& features = {},
                            const std::string& profile = {},
                            // The device axis. `--no-accel` arrives as the
                            // "(none)" sentinel, as it does for `build`.
                            const std::string& accel = {},
                            // #622 A10: reused VERBATIM from `mcpp pack
                            // --format` — same value space, same refusal
                            // naming what the resolved graph provides. Empty
                            // is the ordinary run of the link output.
                            const std::string& format = {},
                            // SEVERAL LEGS (SPEC-015 §3.2): `--target` named
                            // more than one target, or a set. One is chosen
                            // and run; `target_triple` is then ignored.
                            std::span<const mcpp::toolchain::target_set::Leg> legs = {}) {
    // --format WITH --no-runner: refused before anything is built. A
    // distributable (an `.apk`, an `.msi`, this record's own `blob` fixture)
    // is not the link output, and "run it directly, ignoring the runner" has
    // no reading for a file this host was never going to execute on its own.
    if (!format.empty() && no_runner) {
        mcpp::ui::error("--pkg-format and --no-runner cannot be combined: a "
            "distributable is not something this host executes directly.");
        return 2;
    }

    std::string target = target_triple;
    std::optional<BuildContext> legCtx;
    if (legs.size() > 1) {
        BuildOverrides base;
        base.package_filter = package_filter;
        base.cache_mode     = cache_mode;
        base.features       = features;
        base.profile        = profile;
        base.accel          = accel;
        auto chosen = choose_run_leg(legs, base, no_runner);
        if (!chosen) return kRunBuildFailed;
        target = chosen->triple;
        // A pack plans the leg again, in the same directory: its lock is not
        // held across that plan.
        if (format.empty()) legCtx.emplace(std::move(chosen->ctx));
    }

    // mcpp#225 (E2): reuse the resolved build cache when it's still fresh,
    // skipping prepare_build's toolchain resolution + modgraph scan
    // entirely — mirrors cmd_build's try_fast_build fast path. The cached
    // entry was written for whichever package occupied the project root
    // last time; a `-p` filter always needs prepare_build's member switch,
    // so skip the fast path in that case (mirrors cmd_build's fast-path
    // bypass whenever ov.package_filter is set).
    // A --cache/--no-cache override also bypasses the fast path: the cached
    // build.ninja was generated under the previous mode, so reusing it would
    // silently ignore the flag. `--profile` does not: a record names its
    // profile, and one of another profile is no match.
    // `--no-runner` bypasses it too: the fast path executes the artifact bare,
    // and it only takes an entry that records no runner (see runnerDeclared),
    // so with the flag there is nothing for it to ignore — and it has no
    // manifest to print the note against.
    if (package_filter.empty() && cache_mode.empty() && !no_cache
        && target.empty() && !no_runner
        // AND NEITHER NEW AXIS IS SET. The cached entry was written for
        // whichever feature set the last build used; taking it here would
        // silently ignore the flag, which is the same reason `--cache`
        // bypasses it in `cmd_build`.
        && features.empty() && accel.empty()
        // THE FAST PATH IS `run`'s, AND ONLY `run`'s.
        //
        // It exec's the cached artefact directly — that IS its definition — so
        // for `flash`, `monitor` or `debug` it would run the program on the
        // BUILD HOST and report success, having done none of what was asked.
        // Measured while writing e2e 333: `mcpp flash` printed
        // "Running target/…/bin/p".
        //
        // The guard is the slot rather than a flag, because the property that
        // makes the fast path wrong here is what the slot means.
        && runner_name.empty()
        // #622 A10: `--format` runs a DISTRIBUTABLE, produced by the pack
        // pipeline below — the cached artefact this path would exec bare is
        // the link output, which is not that file.
        && format.empty()) {
        if (auto root = mcpp::project::find_manifest_root(std::filesystem::current_path())) {
            if (auto rc = try_fast_run(*root, profile, targetName, passthrough)) {
                return *rc;
            }
        }
    }

    // #622 A10: `mcpp run --format <name>` IS `mcpp pack --format <name>` --
    // the two prepares, the build, the staging, the provider's action --
    // followed by the ordinary run, with the artifact THAT reported as the
    // operand. Nothing here re-derives what the pack pipeline already
    // decided: whether the format is one the graph provides (refused by
    // `build_and_pack` naming what is available, exactly as `mcpp pack
    // --format bogus` is), the build, the staged tree, which action claimed
    // the request.
    // A SINGLE FILE IS A PROGRAM OF THIS SYSTEM, RUN AS IT IS (SPEC-014 §5.2,
    // §5.3): packed by the engine's own containers, not dispatched to a
    // provider, and started directly -- its runner, if the target has one, is
    // inside it. A polyglot file is started by `sh` on a POSIX system, which
    // does not execute it (ENOEXEC). The containers that are not programs are
    // not run.
    if (format == "single-file" || format == "polyglot") {
        mcpp::pack::Options popts;
        popts.targetTriple = target;
        popts.profile      = profile;
        popts.features     = features;
        popts.format       = mcpp::pack::Format::SingleFile;
        popts.formatStated = true;
        popts.polyglot     = format == "polyglot";
        popts.compression.algorithm = mcpp::pack::compress::Algorithm::Zstd;
        if (popts.polyglot) popts.systems = {"all"};
        auto outcome = mcpp::pack::build_and_pack(
            std::move(popts), /*modeFromUser=*/false, targetName.value_or(std::string{}));
        if (outcome.rc != 0) return kRunBuildFailed;
        if (outcome.artifacts.size() != 1) {
            mcpp::ui::error(std::format("--pkg-format {} produced {} files; mcpp run runs one", format,
                         outcome.artifacts.size()));
            return 1;
        }
        const auto file = outcome.artifacts.front();
        std::vector<std::string> argv;
        if (format == "polyglot" && (mcpplibs::os::host() != mcpplibs::os::platform::windows)) argv.push_back("sh");
        argv.push_back(file.string());
        for (auto const& a : passthrough) argv.push_back(a);
        yield_terminal();
        mcpp::ui::status("Running", std::format("`{}{}`", argv.front() == "sh" ? "sh " : "",
            mcpp::ui::shorten_path(file, mcpp::fetcher::make_path_ctx(nullptr, std::filesystem::current_path()))));
        run_separator();
        int spawnErr = 0;
        const int rc = mcpp::run::run_foreground(argv, {}, &spawnErr);
        if (spawnErr != 0) {
            mcpp::ui::error(mcpp::build::runner_lookup::spawn_failed_message(argv.front(), spawnErr));
            return launcher_status(spawnErr);
        }
        return rc;
    }
    if (format == "tar" || format == "zip" || format == "dir") {
        mcpp::ui::error(std::format("mcpp run --pkg-format runs a program, and {} is a container of one.\n"
            "       use: --pkg-format single-file | polyglot, or a format a package provides", format));
        return 2;
    }
    if (!format.empty()) {
        mcpp::pack::Options popts;
        popts.targetTriple = target;
        popts.profile      = profile;
        popts.format       = mcpp::pack::Format::Dispatched;
        popts.formatName   = format;
        // The pack passes build with the features this run was asked for; the
        // second prepare below already did, so without this the artifact and
        // the run disagreed about the graph (#641).
        popts.features     = features;
        auto outcome = mcpp::pack::build_and_pack(
            std::move(popts), /*modeFromUser=*/false, targetName.value_or(std::string{}));
        if (outcome.rc != 0) return kRunBuildFailed;
        if (outcome.artifacts.empty()) {
            // Not reached today: `build_and_pack` returns rc=0 only after
            // confirming at least one reported artifact exists on disk. Kept
            // as a named refusal rather than an assert, so a future format
            // shape that reports zero artifacts fails LOUDLY here instead of
            // dereferencing past the end of an empty vector below.
            mcpp::ui::error(std::format("--pkg-format {} reported success and named no artifact to run", format));
            return 1;
        }
        // THE RUNNER RESOLUTION NEEDS A BuildContext, AND build_and_pack's OWN
        // ONE DOES NOT ESCAPE IT — it is an internal detail of a function
        // whose contract is a CLI exit code plus the paths it packed. Preparing
        // again is not a second build: the ninja graph above is already up to
        // date, so this is the same "prepare, then drive a no-op graph scan"
        // shape the plain run path below always pays once.
        mcpp::build::BuildOverrides ov2;
        ov2.package_filter = package_filter;
        ov2.cache_mode     = cache_mode;
        ov2.target_triple  = target;
        ov2.features       = features;
        ov2.profile        = profile;
        ov2.accel          = accel;
        ov2.will_run       = true;
        auto ctx2 = prepare_build(/*print_fp=*/false, /*includeDevDeps=*/false,
                                  /*extraTargets=*/{}, ov2);
        if (!ctx2) { mcpp::ui::error(std::format("{}", ctx2.error())); return kRunBuildFailed; }
        if (run_build_plan(*ctx2, no_cache, target) != 0)
            return kRunBuildFailed;
        // ONE DISTRIBUTABLE, OR A SENTENCE. The pack pipeline reports the
        // terminal artifacts of the request (outputs no other introduced
        // action consumes); a format that ends in two files has no single
        // operand a runner can take.
        if (outcome.artifacts.size() != 1) {
            std::string names;
            for (auto const& a : outcome.artifacts) {
                if (!names.empty()) names += ", ";
                names += a.string();
            }
            mcpp::ui::error(std::format("--pkg-format {} produced {} distributables ({}); mcpp run needs "
                "exactly one to hand to the runner", format, outcome.artifacts.size(), names));
            return 1;
        }
        // THE NAMED RUNNER THE FORMAT'S OWN NAME SELECTS (#634 B3).
        //
        // A distributable is reached the way its format is reached, and the
        // name a package gives that way is the format's own: `dist-apple`
        // supplies `mcpp::runner("app", …)` for `--format app`. Without this,
        // `mcpp run --format app` took the DEFAULT runner -- the one a plain
        // `mcpp run` hands the link output -- and a project had to repeat the
        // format as `--runner app`. A typed `--runner` still wins, and a
        // format no runner is named after keeps the default runner.
        std::string effectiveRunner{runner_name};
        bool runnerFromFormat = false;
        if (effectiveRunner.empty()
            && !choose_device_action(*ctx2, format).tmpl.empty()) {
            effectiveRunner = format;
            runnerFromFormat = true;
        }
        return run_artifact_via_runner(*ctx2, outcome.artifacts.front(),
                                       passthrough, no_runner, effectiveRunner,
                                       format, runnerFromFormat);
    }

    // Build first. Single prepare_build → drive build → reuse ctx to locate
    // the binary, so we don't re-resolve the toolchain or re-scan modgraph.
    mcpp::build::BuildOverrides ov;
    ov.package_filter = package_filter;
    ov.cache_mode     = cache_mode;
    ov.target_triple  = target;
    ov.features       = features;
    ov.profile        = profile;
    ov.accel          = accel;
    // This verb executes what it builds, so the `when = "run"` tool tier is
    // part of what has to exist. `mcpp build` does not set it, which is the
    // whole of the difference the tier buys.
    ov.will_run       = true;
    // The chosen leg was planned to be chosen; it is not planned twice.
    auto ctx = legCtx ? std::expected<BuildContext, std::string>(std::move(*legCtx))
                      : prepare_build(/*print_fp=*/false, /*includeDevDeps=*/false,
                                      /*extraTargets=*/{}, ov);
    if (!ctx) { mcpp::ui::error(std::format("{}", ctx.error())); return kRunBuildFailed; }
    // `target_triple` IS PASSED, AND OMITTING IT WROTE A CROSS BUILD INTO
    // THE HOST'S CACHE SLOT.
    //
    // The last argument becomes the cache entry's `[target=]` key. `cmd_build`
    // supplies it at both of its call sites; this one did not, so
    // `mcpp run --target X` built X correctly and then recorded the result as a
    // HOST build. `try_fast_run` matches on `targetTriple.empty()`, so the very
    // next bare `mcpp run` took that entry and exec'd the cross artifact
    // directly — no build of the host target, and no runner:
    //
    //     $ mcpp run --target riscv64-none-elf   # correct, under qemu
    //     $ mcpp run
    //          Running `target/riscv64-none-elf/…/bin/openkal-same-source`
    //     exit=1
    //
    // The comment on `try_fast_run` records the same defect reached through the
    // MANIFEST's default target, and guards that door alone. This is the other
    // door: the flag. Measured on 2026.8.24.3, from a clean `target/`.
    if (run_build_plan(*ctx, no_cache, target) != 0)
        return kRunBuildFailed;
    // The program run is the selected member's (workspace design 2026-09-29
    // §15), with its closure's runtime.
    focus_on_member(*ctx);

    // Find binary target
    const mcpp::build::LinkUnit* chosen = nullptr;
    for (auto& lu : ctx->plan.linkUnits) {
        if (lu.kind != mcpp::build::LinkUnit::Binary) continue;
        if (!lu.artifactOf.empty()) continue;   // mcpp#711; see compute_run_targets
        if (targetName && lu.targetName != *targetName) continue;
        chosen = &lu;
        if (targetName) break;
    }
    if (!chosen) {
        // #622 A3/A10: an `app` whose form on THIS row is a shared library
        // never becomes a `LinkUnit::Binary`, so the loop above cannot find
        // it — that is correct (there is no executable to exec), but "no
        // binary target 'myapp' found" would blame the user for a name that
        // does exist. Read the manifest directly and, when that is exactly
        // why the search came up empty, name the actual reason and the way
        // out (`--format`, §2.10) instead.
        for (auto const& t : ctx->manifest.targets) {
            if (t.kind != mcpp::manifest::Target::Application) continue;
            if (targetName && t.name != *targetName) continue;
            auto triple = mcpp::toolchain::triple::parse(ctx->tc.targetTriple);
            if (mcpp::toolchain::triple::application_form(
                    triple ? *triple : mcpp::toolchain::triple::Triple{})
                != mcpp::toolchain::triple::ApplicationForm::SharedObject)
                continue;
            std::string formats;
            for (auto const& f : ctx->plan.providedPackFormats)
                formats += (formats.empty() ? "" : ", ") + f;
            mcpp::ui::error(std::format("'{}' is an application, and on {} an application is "
                "a shared library that a package installs. Run it through a "
                "distributable: mcpp run --pkg-format <name>, where <name> is "
                "one of: {}",
                t.name, ctx->tc.targetTriple,
                formats.empty() ? std::string("none declared") : formats));
            return 2;
        }
        mcpp::ui::error(std::format("no binary target {}",
            targetName ? std::format("'{}' found", *targetName) : "in this package"));
        return 2;
    }

    // `main = false` (mcpp#981): the image's host calls the names it exports,
    // and there is no program start for a run to begin at.
    if (chosen->noProgramStart) {
        mcpp::ui::error(std::format("'{}' has no program start on {} (`main = false`): the host that "
            "loads it calls the names it exports, and `mcpp run` starts a program. "
            "Load it from its host; `mcpp build` writes {}",
            chosen->targetName, ctx->tc.targetTriple,
            (ctx->outputDir / chosen->output).generic_string()));
        return 2;
    }
    auto exe = ctx->outputDir / chosen->output;
    return run_artifact_via_runner(*ctx, exe, passthrough, no_runner, runner_name);
}

export enum class TestMessageFormat { Human, Json };

export struct TestOptions {
    // The patterns a test is selected by: one that is a substring of its path-based name, or of a
    // part of it, selects it; none selects every test.
    std::vector<std::string> filters;
    // `--since <commit>` and `--changed <path>`: only the tests the change
    // affects (docs/08 "The tests a change affects").
    std::string              since;
    std::vector<std::string> changed;
    TestMessageFormat  format = TestMessageFormat::Human;
    bool               list = false;   // enumerate only, no build/run
    // `--no-runner`: run the test binaries directly, ignoring a declared
    // runner — the operator on this host stating that the triple is native
    // here, a fact the manifest has no axis for (#544, D3).
    bool               noRunner = false;
    std::string        runnerName;  // empty: the default runner, as in `mcpp run`
    // `--no-run`: build the tests for `--target` and stop. THE CLAIM IT MAKES
    // IS NARROWER THAN A PASS, AND IT IS STATED RATHER THAN INFERRED.
    //
    // Without it, a target this host cannot execute leaves every test `NotRun`
    // and the command exits 2, which is correct: mcpp did not establish
    // whether the tests pass, and a zero there is the false reading #544
    // records. But `2` is also what a broken runner returns, so a caller that
    // wanted only the build --- a compatibility sweep measuring a target no
    // runner exists for --- cannot tell "the tests built" from "the tests
    // built and the runner is missing" and must settle for `mcpp build`, which
    // builds the package and, for a package whose only sources are under
    // `tests/`, compiles NOTHING of it at all.
    //
    // `--no-run` makes the narrower claim available as its own answer: every
    // selected test compiled and linked for the target, and none was executed.
    bool               noRun = false;
    // `--no-programs`: the package's programs are planned for their names and
    // not built; the tests take each from the environment's MCPP_BIN_<NAME>,
    // of this run or, with `--no-run --archive`, of the archive's run (the
    // archive does not carry them). For programs built elsewhere -- a CI job
    // that tests the binary another job built.
    bool               noPrograms = false;
    // A target this machine's runner cannot reach -- a `same-arch` runner on
    // another architecture with no execution host named -- is reported built
    // and not run, as `--no-run` reports, rather than not run: `mcpp test` in
    // a platform package tests every target the package serves (SPEC-013
    // §16), and one of another architecture runs where an execution host is
    // named for it.
    bool               unreachableIsBuilt = false;
    // Per-test RUN deadline. The default is deliberately non-zero: `mcpp test`
    // is something CI runs unattended, and an unbounded default makes a single
    // hung test able to consume the whole job with nothing to show for it.
    // `--timeout 0` still means "no limit", it just has to be asked for.
    int                timeoutSecs = 300;
    // Per-ninja-invocation deadline (Phase A, the bulk pass, and each per-test
    // drive are timed separately). Covers the half `--timeout` never could:
    // a compile or link that never returns. POSIX only — see BuildOptions.
    //
    // Unlike timeoutSecs this defaults to OFF, and the asymmetry is measured,
    // not stylistic. A single test binary running longer than five minutes is
    // unusual; a cold dependency build taking longer than fifteen is ordinary —
    // one mcpp-index member (OpenCV from source) measures 1019s on Linux and
    // 1289s on Windows. A default ceiling would turn those slow-but-correct
    // builds red and blame mcpp for it. "How long may a build take" is a
    // property of the project, so the project says it; mcpp only has to make
    // saying it possible, which is what was missing.
    int                buildTimeoutSecs = 0;
    // `--archive <file>` (SPEC-015 §4). With `--no-run`: the tests built are
    // written to it, with what each needs beside it. Without: nothing is
    // built, and the tests it holds run here.
    std::filesystem::path archive;
    // THE CASES OF A PROGRAM THAT IMPLEMENTS THE TEST PROTOCOL (docs/08
    // "Cases"; mtest spec/protocol.md). `--case PATTERN` runs, of each such
    // program, the cases a pattern matches, and no program that has none or
    // does not implement the protocol; `--cases` builds the tests and lists
    // each program's cases instead of running them; `--seed N` is the seed a
    // case's randomness takes (MTEST_SEED).
    std::vector<std::string>      cases;
    bool                          listCases = false;
    // `--guide`: how this package's tests are written and run -- its test
    // frameworks, each with its guide and repository, and the commands that
    // list, select and explain cases -- for a person or an agent about to
    // write a test (docs/08 "Writing a test"). Plans; builds and runs nothing.
    bool                          guide = false;
    std::optional<std::uint64_t>  seed;
    // `--shard I/N`: of the run's tests, assigned to N shards longest first by
    // the durations the store measured, the I-th's (docs/08 "The order of a
    // run"). Every shard reads one store and one list, so the N shards run
    // every test once.
    std::optional<std::pair<int, int>> shard;
    // `--split MODE`: the invocation's `[test] split` (file, case, auto, none).
    std::string                   split;
};

// What one member's `run_tests` actually did. `--workspace` fans out over
// members and needs this to report per-member progress and a workspace total;
// the exit code alone cannot say how many tests ran or where the time went.
export struct TestRunSummary {
    int       passed    = 0;
    int       failed    = 0;
    // Tests that were built and not executed, with the one reason that applies
    // to all of them (#544): this host cannot load the artifacts, or the
    // declared runner could not be found or started. Not a failure — the
    // test did not run — and not a pass either: the exit code is 2.
    int         notRun  = 0;
    std::string notRunReason;
    // Built and deliberately not executed (`--no-run`). Counted apart from
    // `notRun` so the workspace total cannot add a stated build-only result to
    // a run that mcpp could not perform.
    int         built   = 0;
    // The wall time this member's tests waited for their build. Phase A + bulk
    // pass + per-test drives for a member planned alone; for a member planned
    // with others, the build of its whole group (`buildGroup`), plus its own
    // per-test drives.
    long long buildMs   = 0;
    long long runMs     = 0;   // the test binaries' own execution
    long long elapsedMs = 0;   // wall clock for the whole member
    // The package's programs, built before its tests (MCPP_BIN_<NAME>), whose
    // planning and build the summary states apart (mcpp#927, §18 P2).
    long long programsMs = 0;
    bool      packageError = false;   // Phase A failed: no test ever ran
    // The configuration group whose one build this member's tests waited for,
    // when `mcpp test` planned several members together; -1 for a member
    // planned and built alone. Members of one group report the same
    // `buildMs`, so a consumer that sums it over members deduplicates by this
    // number.
    int       buildGroup = -1;
};

// One selected member of a `mcpp test` over several members, as the command
// layer found it: the path `[workspace] members` spells, and what discovery
// read from the member's own directory (two members may each have a
// `tests/main.cpp`).
export struct WorkspaceTestMember {
    std::string                         path;
    std::vector<mcpp::manifest::Target> targets;
    // Discovery failed: the member fails alone, with this message, and the
    // others are planned without it.
    std::string                         error;
    // The line a member with no tests reports, naming where discovery looked.
    std::string                         noTests;
};

// What the command layer reports around each member's run. `begin` is asked
// before a member's tests start, and a member it answers false for is not run
// (`--workspace-timeout`); `end` receives the member's exit status and summary.
export struct WorkspaceTestHooks {
    std::function<bool(std::size_t, const std::string&)>                  begin;
    std::function<void(std::size_t, const std::string&, int, const TestRunSummary&)> end;
};

// A test's result, as the records and the summary read it.
struct TestResult {
    std::string name;
    // `NotRun` (#544): built, and not executed — the host cannot load the
    // artifact, or the declared runner could not be found or started.
    // Reporting that as `RunFail (exit 127)` states that the test ran and
    // returned 127, which is false and indistinguishable from a missing
    // program; reporting it as a pass would be read as one.
    // `Built` (`--no-run`): compiled and linked, and deliberately not
    // executed. Distinct from `NotRun`, which means mcpp tried and could
    // not --- the difference is whether anything was left unanswered.
    enum class St { Pass, CompileFail, RunFail, NotRun, Built } status;
    int         exitCode = 0;
    std::string compileOutput;
    std::string runOutput;
    // The wall time of the step that decided the status: the run for a test
    // that ran, the build for a `compile_fail`. The meaning `duration_ms` has
    // always had; the test binary's own build time is `buildMs`.
    long long   durationMs = 0;
    bool        timedOut = false;  // killed by --timeout
    std::string reason;            // NotRun only: why, in one sentence
    // The build time of this test's own binary in this invocation: the sum of
    // its link edge and its main unit's compile edge in `.ninja_log`, 0 when
    // neither was rebuilt (`build_ms`, 2026.10.1.1+).
    long long   buildMs = 0;
    // The test protocol the program implements (0: none), and what its report
    // said: each case's result, or its listing under `--cases`.
    int                                 protocol = 0;
    mcpp::build::test_protocol::Report  report;
    // The program this record is a part of (`[test] split`), empty for a
    // program run whole (feature `test-parts`), and the case the part divides
    // (P4.3), empty for a part of whole cases.
    std::string                         partOf;
    std::string                         divides;
    // The parts a listing (`--cases`) divides the program into: name and file.
    std::vector<std::pair<std::string, std::string>> parts;
    // Where it ran in the run's schedule, for the mtest store (P12): its start
    // after the command began, the worker that ran it, and the cases it
    // selected (a program run as a process per file of its cases).
    long long                           startedMs = -1;
    int                                 worker = -1;
    std::vector<std::string>            select;
    bool                                alone = false;   // it held the machine (P7.1)
    // The limit its process ran within (0: none), and each listed case's own
    // (seconds): a case's `limit_ms` in the store (B4).
    double                              limitSecs = 0;
    std::map<std::string, double>       caseSecs;
    // The run fixtures it used (P11.2), and whether one it uses was not ready: the machine's
    // failure, `infra` in the store (P11.4).
    std::vector<std::string>            fixtures;
    bool                                infra = false;
    // The program and the files it is compiled from, for a test built and not
    // run (`--no-run`): what a runner that selects by change reads (docs/50).
    std::string                         program;
    std::vector<std::string>            sources;
    // The guide of the framework the test is written with, when known.
    std::string                         guide;
    // How the program is started, for a test built and not run (`--no-run`,
    // mcpp test spec B5): what a launcher other than this command runs.
    std::optional<mcpp::build::result::Launch> launch;
};

// Whether `status` is the runner's word that it ran nothing (`runner.not_run_exit`): no board is connected, or its port
// belongs to another program. A program that spoke the test protocol ran, whatever its status.
static bool ran_nothing(const RunnerChoice& choice, bool underRunner, int status, int protocol) {
    return underRunner && choice.notRunExit != 0 && status == choice.notRunExit && protocol == 0;
}

// Why, as the runner said it: the last line it wrote.
static std::string ran_nothing_reason(const std::string& runner, int status, std::string_view said) {
    const auto end = said.find_last_not_of(" \t\r\n");
    said = end == std::string_view::npos ? std::string_view{} : said.substr(0, end + 1);
    const auto line = said.substr(said.find_last_of('\n') + 1);
    return std::format("{}, exit {}{}{}", std::filesystem::path(runner).filename().string(), status,
                       line.empty() ? "" : ": ", line);
}

// THE MACHINE'S CLASS (SPEC-017 P12.4): its processor's model, else its
// architecture and logical processors. A runner on a hosted pool lands on
// processors 1.6 times apart in speed (design 2026-11-20 §3.1); estimates
// compared within a class tell that from a regression.
static std::string machine_class() {
    if (auto model = mcpplibs::os::machine::processor_model(); model && !model->empty()) return *model;
    return std::format("{}/{}", mcpplibs::os::machine::arch(), mcpplibs::os::machine::processors().logical);
}

// The limit a case ran within, in seconds (0: none): what it or the listed
// case it is under states, else its process's when the process ran it alone.
static double case_limit(const TestResult& t, std::string_view id) {
    for (std::string_view at = id;;) {
        if (auto it = t.caseSecs.find(std::string(at)); it != t.caseSecs.end()) return it->second;
        const auto slash = at.rfind('/');
        if (slash == std::string_view::npos) break;
        at = at.substr(0, slash);
    }
    return t.report.cases.size() == 1 ? t.limitSecs : 0;
}

// THE RUN IN THE MTEST STORE (mtest spec P12; design 2026-11-09 §17.3): the
// run's record, a line per process of a program and a line per case, so that
// `mtest report|analyze|graph --store <dir>` read `mcpp test`'s runs as the
// engine's own. Written whole into `runs/<id>/` and then appended to the index.
void write_mtest_store(const std::filesystem::path& dir, const std::vector<TestResult>& results,
                       const std::vector<mcpp::build::test_fixture::Run>& fixtures,
                       std::chrono::system_clock::time_point started, long long ms, int jobs,
                       std::string_view selection, std::string_view shard = {}) {
    namespace fs = std::filesystem;
    using nlohmann::json;
    const auto finished = std::chrono::system_clock::now();
    auto iso = [](std::chrono::system_clock::time_point t) {
        return std::format("{:%Y-%m-%dT%H:%M:%SZ}", std::chrono::floor<std::chrono::seconds>(t));
    };
    static std::atomic<unsigned> serial{0};
    const auto id = std::format("{:%Y%m%dT%H%M%S}-{:04x}", std::chrono::floor<std::chrono::seconds>(started),
                                (std::random_device{}() ^ serial++) & 0xffff);
    const auto runDir = dir / "runs" / id;
    std::error_code ec;
    fs::create_directories(runDir, ec);
    if (ec) return;
    auto status_of = [](const TestResult& t) {
        switch (t.status) {
            case TestResult::St::Pass:        return "pass";
            case TestResult::St::RunFail:     return "fail";
            case TestResult::St::CompileFail: return "build-fail";
            case TestResult::St::NotRun:      return t.infra ? "infra" : "not-run";
            case TestResult::St::Built:       return "built";
        }
        return "fail";
    };
    std::map<std::string, int> counts;
    bool failed = false;
    {
        std::ofstream programs(runDir / "programs.ndjson", std::ios::binary);
        std::ofstream cases(runDir / "cases.ndjson", std::ios::binary);
        // B4 `fixtures.ndjson`: a fixture's preparation is its own, not its first user's.
        if (!fixtures.empty()) {
            std::ofstream rows(runDir / "fixtures.ndjson", std::ios::binary);
            for (auto const& f : fixtures)
                rows << json{{"name", f.name}, {"program", f.program}, {"started_ms", std::llround(f.startedMs)},
                             {"ready_ms", std::llround(f.readyMs)}, {"ended_ms", std::llround(f.endedMs)},
                             {"status", f.status}}.dump() << "\n";
        }
        for (auto const& t : results) {
            failed |= t.status == TestResult::St::RunFail || t.status == TestResult::St::CompileFail;
            json p{{"name", t.name}, {"argv", json::array({t.program.empty() ? t.name : t.program})},
                   {"status", status_of(t)}, {"exit", t.exitCode}, {"ms", t.durationMs},
                   {"started_ms", t.startedMs}, {"worker", t.worker}, {"select", t.select},
                   {"resources", t.alone ? json::array({"machine"}) : json::array()}, {"fixtures", t.fixtures}};
            if (t.buildMs > 0) p["build_ms"] = t.buildMs;
            // The program a part is of: what `--failed` builds again.
            if (!t.partOf.empty()) p["part_of"] = t.partOf;
            // The case it divides, so that a later run compares the division
            // with the case run whole (`test_schedule::division_pays`).
            if (!t.divides.empty()) p["divides"] = t.divides;
            if (t.report.usage.set) {
                auto u = mcpp::build::test_protocol::usage_json(t.report.usage);
                u["source"] = "program";
                p["usage"] = std::move(u);
            }
            // What it did outside every case (P5.6 within a scope).
            if (!t.report.steps.empty()) p["steps"] = mcpp::build::test_protocol::steps_json(t.report.steps);
            if (!t.report.exercised.empty()) p["exercised"] = t.report.exercised;
            if (!t.report.metrics.empty()) {
                json ms = json::array();
                for (auto const& m : t.report.metrics) ms.push_back(mcpp::build::test_protocol::metric_json(m));
                p["metrics"] = std::move(ms);
            }
            programs << mcpp::wire::text(p) << "\n";
            if (t.report.cases.empty()) {
                ++counts[status_of(t)];
                continue;
            }
            for (auto const& c : t.report.cases) {
                ++counts[c.status];
                json f = json::array();
                for (auto const& x : c.failures) {
                    json one{{"file", x.file}, {"line", x.line}, {"message", x.message}};
                    if (!x.expected.empty() || !x.actual.empty()) {
                        one["expected"] = x.expected;
                        one["actual"] = x.actual;
                    }
                    if (!x.source.empty()) one["source"] = x.source;
                    if (x.fatal) one["fatal"] = true;
                    f.push_back(std::move(one));
                }
                // P12: the case's kind, tags, start after the run began (its
                // program's start and the `begin` event's time in it), metrics
                // and bounds.
                json line{{"program", t.name}, {"id", c.id}, {"status", c.status}, {"ms", c.ms},
                          {"reason", c.reason}, {"failures", f}};
                if (!c.kind.empty()) line["kind"] = c.kind;
                if (!c.tags.empty()) line["tags"] = c.tags;
                if (c.t >= 0 && t.startedMs >= 0)
                    line["started_ms"] = static_cast<long long>(t.startedMs + c.t);
                if (!c.metrics.empty()) {
                    json ms = json::array();
                    for (auto const& m : c.metrics) ms.push_back(mcpp::build::test_protocol::metric_json(m));
                    line["metrics"] = std::move(ms);
                }
                if (!c.bounds.empty()) line["bounds"] = mcpp::build::test_protocol::bounds_json(c.bounds);
                if (c.checks) line["checks"] = {{"held", c.checks->held}, {"failed", c.checks->failed}};
                // P5.6 and the case's processor time and limit (SPEC-017 B4, 2.5).
                if (c.cpuMs) line["cpu_ms"] = *c.cpuMs;
                if (!c.steps.empty()) line["steps"] = mcpp::build::test_protocol::steps_json(c.steps);
                if (!c.exercised.empty()) line["exercised"] = c.exercised;
                if (const auto limit = case_limit(t, c.id); limit > 0) line["limit_ms"] = limit * 1000;
                cases << mcpp::wire::text(line) << "\n";
            }
        }
    }
    json run{{"schema", "mtest.run/1"}, {"id", id}, {"started", iso(started)}, {"finished", iso(finished)},
             {"status", failed ? "fail" : "pass"},
             {"system", std::string(mcpplibs::os::name(mcpplibs::os::host()))},
             {"arch", std::string(mcpplibs::os::name(mcpplibs::os::ARCH))}, {"machine", machine_class()},
             {"processors", mcpplibs::os::machine::processors().logical},
             {"memory", mcpplibs::os::machine::memory().value_or(0)}, {"budget", jobs},
             {"commit", mcpp::invocation::get("GITHUB_SHA").value_or("")},
             {"set", "mcpp test"}, {"selection", std::string(selection)},
             {"group", mcpp::invocation::get("GITHUB_RUN_ID").value_or("")}, {"monitor", mcpp::build::test_protocol::monitor_level()},
             {"ms", ms}, {"jobs", jobs}, {"counts", counts}};
    if (!shard.empty()) run["shard"] = std::string(shard);
    // THE BUILDS OF THE RUN (SPEC-017 B4, design 2026-11-20 §5.6): every edge
    // this command ran, with its package, time, processor time and memory,
    // and a line per package the cache served.
    {
        std::string builds;
        for (const auto& b : mcpp::build::record::kept()) builds += mcpp::build::record::to_ndjson(b);
        if (!builds.empty()) std::ofstream(runDir / "builds.ndjson", std::ios::binary) << builds;
    }
    if (const auto jitter = mcpp::invocation::get("MTEST_JITTER"); jitter && !jitter->empty())
        run["jitter"] = {{"max_ms", std::atoi(jitter->c_str())},
                         {"seed", std::strtoull(mcpp::invocation::get("MTEST_JITTER_SEED").value_or("0").c_str(), nullptr, 10)}};
    { std::ofstream(runDir / "run.json", std::ios::binary) << mcpp::wire::text(run, 2) << "\n"; }
    std::ofstream(dir / "index.ndjson", std::ios::binary | std::ios::app) << mcpp::wire::text(run) << "\n";
}


// Streaming NDJSON: one record per test, emitted as it finishes — a
// consumer (e.g. the d2x provider) sees progress live, and a crash
// mid-run still leaves the completed records on stdout.
static void emit_test_json(const std::string& memberName, const TestResult& r) {
    const char* st = r.status == TestResult::St::Pass ? "pass"
                   : r.status == TestResult::St::CompileFail ? "compile_fail"
                   : r.status == TestResult::St::NotRun ? "not_run"
                   : r.status == TestResult::St::Built ? "built"
                                                        : "run_fail";
    nlohmann::ordered_json record = {
        {"member", memberName},
        {"test", r.name},
        {"status", st},
        {"exit_code", r.exitCode},
        {"signal", (r.exitCode > 128 && r.exitCode < 128 + 65) ? nlohmann::ordered_json(r.exitCode - 128)
                                                              : nlohmann::ordered_json(nullptr)},
        {"duration_ms", r.durationMs},
        {"timed_out", r.timedOut},
        {"compile_output", r.compileOutput},
        {"run_output", r.runOutput},
        {"reason", r.reason},
        {"build_ms", r.buildMs},
        // The test protocol (docs/50 §8, 2026.11.8.1+): the version the
        // program implements, or null; its cases' results; the identifiers a
        // selection named and the program does not have; its listing.
        {"protocol", r.protocol ? nlohmann::ordered_json(r.protocol) : nlohmann::ordered_json(nullptr)},
    };
    if (!r.partOf.empty()) record["part_of"] = r.partOf;
    if (!r.divides.empty()) record["divides"] = r.divides;
    if (!r.parts.empty()) {
        auto parts = nlohmann::ordered_json::array();
        for (auto const& [name, file] : r.parts) parts.push_back({{"name", name}, {"file", file}});
        record["parts"] = std::move(parts);
    }
    if (r.protocol) {
        if (r.report.usage.set) record["usage"] = mcpp::build::test_protocol::usage_json(r.report.usage);
        if (!r.report.listed.empty())
            record["listed"] = mcpp::build::test_protocol::listing_json(r.report);
        if (!r.report.cases.empty()) record["cases"] = mcpp::build::test_protocol::cases_json(r.report);
        if (!r.report.missing.empty()) record["missing"] = r.report.missing;
    }
    if (!r.program.empty()) {
        record["program"] = r.program;
        record["sources"] = r.sources;
    }
    if (!r.guide.empty()) record["guide"] = r.guide;
    if (r.launch) record["launch"] = mcpp::build::result::to_json(*r.launch);
    mcpp::ui::document(mcpp::wire::text(record) + "\n");
    std::fflush(libc::stdout());
}

// An edge ninja recorded in `.ninja_log`: what it made, and how long it took.
struct NinjaEdge {
    std::string output;
    long long   ms = 0;
};

// The edges ninja appended to `log` after byte `from`: the ones the drives
// since that point ran. The log accumulates across invocations, so an edge
// that was not rebuilt has an old entry that says how long it took once; the
// offset taken before the first drive is what tells this run's edges from
// those. A log that ninja rewrote (recompaction) is shorter than the offset
// and reads as no edges, which is an absent measurement and not a zero.
//
// Format (ninja log v5): `start_ms TAB end_ms TAB mtime TAB output TAB hash`.
static std::vector<NinjaEdge> ninja_edges_since(const std::filesystem::path& log,
                                                std::uintmax_t from) {
    std::vector<NinjaEdge> edges;
    std::error_code ec;
    const auto size = std::filesystem::file_size(log, ec);
    if (ec || size <= from) return edges;
    std::ifstream is(log, std::ios::binary);
    if (!is) return edges;
    is.seekg(static_cast<std::streamoff>(from));
    std::string line;
    while (std::getline(is, line)) {
        std::array<std::string_view, 5> f{};
        std::size_t n = 0, b = 0;
        std::string_view v = line;
        while (n < f.size()) {
            const auto t = v.find('\t', b);
            f[n++] = v.substr(b, t == std::string_view::npos ? std::string_view::npos : t - b);
            if (t == std::string_view::npos) break;
            b = t + 1;
        }
        if (n < 4) continue;
        long long start = 0, end = 0;
        auto [p1, e1] = std::from_chars(f[0].data(), f[0].data() + f[0].size(), start);
        auto [p2, e2] = std::from_chars(f[1].data(), f[1].data() + f[1].size(), end);
        if (e1 != std::errc{} || e2 != std::errc{} || end < start) continue;
        edges.push_back({std::string(f[3]), end - start});
    }
    return edges;
}

// HOW THIS PACKAGE'S TESTS ARE WRITTEN (`mcpp test --guide`, docs/08): its
// test frameworks with their guides, and the commands a writer of a test
// uses. With no framework, the contract mcpp holds and how to take one.
inline constexpr std::string_view kTestingDocs =
    "https://github.com/mcpp-community/mcpp/blob/main/docs/08-testing.md";
using mcpp::build::test_protocol::kMtestRelease;
using mcpp::build::test_protocol::kMtestRepo;

// `members`: how many members the frameworks were gathered from, when more
// than one (a workspace root, `--workspace`).
static void print_test_guide(std::span<const mcpp::build::TestFramework> frameworks, bool json,
                             std::size_t members = 0) {
    if (json) {
        nlohmann::ordered_json list = nlohmann::ordered_json::array();
        for (auto const& f : frameworks)
            list.push_back({{"package", f.package}, {"version", f.version}, {"entry", f.entry},
                            {"protocol", f.protocol ? nlohmann::ordered_json(f.protocol) : nlohmann::ordered_json(nullptr)},
                            {"guide", f.guide.empty() ? nlohmann::ordered_json(nullptr) : nlohmann::ordered_json(f.guide)},
                            {"repo", f.repo}, {"capabilities", f.capabilities},
                            {"session", f.session.empty() ? nlohmann::ordered_json(nullptr) : nlohmann::ordered_json(f.session)}});
        nlohmann::ordered_json g = {
            {"frameworks", list},
            {"commands", {{"list", "mcpp test --cases"}, {"one", "mcpp test <test> --case <id>"},
                          {"records", "mcpp test --message-format json"}, {"debug", "mcpp test <test> --print-launch"}}},
            {"docs", kTestingDocs},
        };
        if (frameworks.empty()) g["suggest"] = {{"dev-dependency", std::format("mcpplibs.mtest = \"{}\"", kMtestRelease)}, {"repo", kMtestRepo}};
        if (members > 1) g["members"] = members;
        mcpp::ui::document(nlohmann::ordered_json{{"guide", g}}.dump() + "\n");
        std::fflush(libc::stdout());
        return;
    }
    mcpp::ui::Report out;
    if (frameworks.empty()) {
        out.line("No test framework: a test is a program under tests/, judged by its exit status");
        out.line("  a framework of cases (mtest): [dev-dependencies] mcpplibs.mtest = \"{}\"  ({})", kMtestRelease, kMtestRepo);
    } else {
        if (members > 1) out.line("Test frameworks of {} members (one member's: mcpp test -p <member> --guide):", members);
        else out.line("Test frameworks:");
        for (auto const& f : frameworks) {
            out.line("  {} {} ({}{})", f.package, f.version, f.entry,
                         f.protocol ? std::format(", test protocol {}", f.protocol) : std::string{});
            if (!f.guide.empty()) out.line("    guide  {}", f.guide);
            if (!f.repo.empty()) out.line("    repo   {}", f.repo);
            if (!f.capabilities.empty()) {
                std::string list;
                for (auto const& c : f.capabilities) list += (list.empty() ? "" : ", ") + c;
                out.line("    implements  {}", list);
            }
            if (!f.session.empty()) {
                std::string argv;
                for (auto const& a : f.session) argv += (argv.empty() ? "" : " ") + a;
                out.line("    session  {}", argv);
            }
        }
    }
    out.line("Commands:");
    out.line("  mcpp test --cases                  each test's cases");
    out.line("  mcpp test <test> --case <id>       the cases an identifier or a pattern names");
    out.line("  mcpp test --message-format json    each case's result, a failure's place and both sides");
    out.line("  mcpp test <test> --print-launch    how the test starts, for a debugger");
    out.line("Testing in mcpp: {}", kTestingDocs);
}

// `mcpp test --guide` (#932): the frameworks are declared data, read from the
// resolved graph -- with the dev-dependencies, where frameworks are -- and
// nothing is planned or built: no toolchain after the graph, no build program,
// no scan, no build lock. It is the command a failing test names next, and in
// a workspace of 140 members a plan of the tests took minutes before it.
// `groups`: the configuration groups of several selected members, each
// resolved as `mcpp test` plans it, and their frameworks united; empty for one
// package, resolved with `base`.
export int print_test_guide_of(const BuildOverrides& base, const std::filesystem::path& wsRoot,
                               const std::vector<std::vector<std::string>>& groups, bool json) {
    std::vector<TestFramework> frameworks;
    std::set<std::string> seen;
    auto gather = [&](BuildOverrides ov) -> bool {
        // The resolution's narration ("Workspace building ...") describes a
        // build, which this is not; its refusal is still said.
        const bool wasQuiet = mcpp::ui::is_quiet();
        mcpp::ui::set_quiet(true);
        auto packages = resolve_graph(/*includeDevDeps=*/true, std::move(ov));
        mcpp::ui::set_quiet(wasQuiet);
        if (!packages) { mcpp::ui::error(packages.error()); return false; }
        std::vector<TestFramework> found;
        for (auto const& p : *packages) collect_test_frameworks(p.manifest, p.root, found);
        for (auto& f : found)
            if (seen.insert(f.package + '\x1f' + f.version + '\x1f' + f.entry).second) frameworks.push_back(std::move(f));
        return true;
    };
    std::size_t members = 0;
    if (groups.empty()) {
        if (!gather(base)) return 2;
    } else {
        std::vector<std::string> request;
        for (auto const& g : groups) request.insert(request.end(), g.begin(), g.end());
        members = request.size();
        for (auto const& g : groups) {
            BuildOverrides ov = base;
            ov.package_filter.clear();
            ov.project_root = wsRoot;
            ov.workspace_members = g;
            ov.workspace_request = request;
            ov.member_targets.clear();
            if (!gather(std::move(ov))) return 2;
        }
    }
    print_test_guide(frameworks, json, members);
    return 0;
}

// A planned test build, and what the tests run against it need: the plan, the
// backend that drives it, how long planning and the build took, and how the
// test binaries are executed. One per configuration group of a `mcpp test`
// over several members; `run_tests` holds one for its one member.
// WHETHER A PATTERN NAMES A TEST: its program, or a part of one run as a
// process per file of its cases (`<program>/<file>'), as the run names them.
//
// A PART'S NAME is its file's path below the program's directory, the common
// directory of the program's own files, without the extension: the stem in a
// program of one directory, and `unit/b` for `tests/unit/b.cpp` in a package's
// program, where two directories may each hold a `b.cpp` (2026.11.13.1+).
static std::filesystem::path part_root(const std::vector<std::filesystem::path>& own) {
    if (own.size() < 2) return {};
    std::filesystem::path root = own.front().parent_path();
    for (auto const& f : own) {
        const auto dir = f.parent_path();
        std::filesystem::path common;
        for (auto a = root.begin(), b = dir.begin(); a != root.end() && b != dir.end() && *a == *b; ++a, ++b)
            common /= *a;
        root = std::move(common);
    }
    return root;
}

static std::string part_label(const std::filesystem::path& root, const std::filesystem::path& file) {
    if (!root.empty()) {
        auto below = file.lexically_relative(root);
        if (!below.empty() && *below.begin() != "..") return below.replace_extension().generic_string();
    }
    return file.stem().generic_string();
}

// The patterns of a selection are read by mcpp.build.test_select.
namespace ts_select = mcpp::build::test_select;
// The patterns of a command once the programs they may name are known.
template <std::ranges::input_range Programs>
void settle_patterns(TestOptions& o, Programs&& programs) {
    if (o.filters.empty()) return;
    std::vector<std::string> names;
    for (auto const& p : programs) names.push_back(p.name);
    o.filters = ts_select::settled(std::move(o.filters), names);
}

static bool test_matches(const LinkUnit& lu, const std::vector<std::string>& filters) {
    if (filters.empty()) return true;
    if (ts_select::left_out(filters, lu.targetName)) return false;
    if (ts_select::named(filters, lu.targetName)) return true;
    const auto root = part_root(lu.ownSources);
    return std::ranges::any_of(lu.ownSources, [&](const std::filesystem::path& f) {
        const auto part = std::format("{}/{}", lu.targetName, part_label(root, f));
        return ts_select::selects(filters, part);
    });
}

// A TEST PROGRAM TO RUN: built by this command, or read from an archive.
struct TestRunnable {
    std::string name;
    std::vector<std::string> argv;
    std::vector<std::pair<std::string, std::string>> env;
    long long buildMs = 0;   // this test's own edges in .ninja_log
    std::filesystem::path program;   // the test's own artifact
    // The test protocol the program implements (0: none, P1.1), and the
    // files of its run under it: the report, the selection, the cases'
    // directory (docs/08 "Cases").
    int protocol = 0;
    std::filesystem::path protocolDir;
    std::optional<std::filesystem::path> select;
    std::vector<std::string> sources;
    std::string guide;   // its framework's guide (docs/08 "Writing a test")
    std::filesystem::path cwd;   // empty: mcpp's own
    // The files that are the test's own: a program of one file has no other
    // file to run its cases in, and is not listed to be split by file.
    std::size_t ownFiles = 1;
    // The program a part belongs to, when the run divides it (`[test] split`),
    // and the directory its parts are named below (`part_label`).
    std::string partOf;
    std::string divides;   // the case a part divides (P4.3)
    std::filesystem::path partRoot;
    // Its cases hold the machine (P7.1 `machine`): it runs with no other test
    // beside it.
    bool alone = false;
    // The duration the store's runs measured for it (-1: not yet estimated).
    double estimateMs = -1;
    // The seconds its cases state they may run, together (a case's
    // `timeout`, listed): the limit of its process is the larger of this and
    // `--timeout`, so that a test that states its length is not ended at the
    // limit the rest are held to (P-limit, docs/08).
    double declaredSecs = 0;
    // The time each listed case states it may run, by its identifier: the
    // limit a case is held to in the store (B4 `limit_ms`), for the report's
    // margin (design 2026-11-20 §5.8).
    std::map<std::string, double> caseSecs;
    // P11: the run fixtures each listed case uses, and those the program serves.
    std::map<std::string, std::vector<std::string>> caseUses;
    std::vector<std::string> serves;
};

// The run fixtures the cases a program selects use (P11.2): a listed case is selected by a line
// naming it or a case under it, plain or `?`; a `!` line selects nothing.
static std::vector<std::string> fixtures_used(const TestRunnable& r) {
    std::vector<std::string> lines;
    if (r.select) {
        std::ifstream in(*r.select);
        for (std::string line; std::getline(in, line);)
            if (!line.empty() && !line.starts_with('!')) lines.push_back(line.starts_with('?') ? line.substr(1) : line);
    }
    std::set<std::string> out;
    for (auto const& [id, uses] : r.caseUses) {
        const bool selected = !r.select || std::ranges::any_of(lines, [&](std::string_view l) {
            return l == id || (l.size() > id.size() && l.starts_with(id) && l[id.size()] == '/');
        });
        if (selected) out.insert(uses.begin(), uses.end());
    }
    return {out.begin(), out.end()};
}

// THE PROTOCOL A TEST PROGRAM IMPLEMENTS (P2.3): what its entry states, else
// the marker its file carries. A test that keeps what it reaches may have lost
// a marker nothing references (a framework before mtest 0.5.1) at the link;
// the objects it was linked from still carry it, and the program is read as it
// was before the link dropped anything. `objectMarkers` holds each object's
// answer, so that one is read once per run.
static int test_protocol_of(const BuildContext& ctx, const LinkUnit& lu,
                            std::map<std::filesystem::path, int>& objectMarkers) {
    namespace tp = mcpp::build::test_protocol;
    if (lu.testProtocol) return lu.testProtocol;
    if (const int v = tp::marker_version(ctx.outputDir / lu.output)) return v;
    const bool collected = std::ranges::any_of(lu.linkFlags, [](std::string_view f) {
        return f == "-Wl,--gc-sections" || f == "-Wl,-dead_strip";
    });
    if (!collected) return 0;
    for (auto const& o : lu.objects) {
        const auto path = o.is_absolute() ? o : ctx.outputDir / o;
        auto [it, fresh] = objectMarkers.try_emplace(path, 0);
        if (fresh) it->second = tp::marker_version(path);
        if (it->second == tp::kVersion) return it->second;
    }
    return 0;
}

struct TestBuild {
    // The tests of an archive (`mcpp test --archive`), composed by its reader:
    // nothing is built, and these run in place of the plan's.
    std::optional<std::vector<TestRunnable>> archived;
    std::optional<BuildContext>              ctx;
    // The tests a change affects (`--since`, `--changed`); none: every test.
    std::optional<std::set<std::string>>     affected;
    std::unique_ptr<Backend>                 backend;
    long long                                prepareMs = 0;
    // What the backend drove the test graph with, for the record of the test
    // fast path (`write_test_plan`).
    std::string                              ninjaProgram;
    std::string                              ninjaEnvKey;
    std::string                              ninjaEnvValue;
    // Phase A, the bulk pass, and any attribution drive.
    long long                                buildMs = 0;
    bool                                     bulkBuiltEverything = false;
    // `--shard`, assigned before the build (`shard_before_build`): the programs
    // of this shard, and of how many. None: the run assigns its tests.
    std::optional<std::set<std::string>>     shardPrograms;
    std::size_t                              shardOf = 0;
    // A test of this shard uses a run fixture that a program of another shard
    // serves: every program is built, and the run assigns its tests.
    bool                                     shardWhole = false;
    std::filesystem::path                    ninjaLog;
    std::uintmax_t                           logFrom = 0;
    // MCPP_BIN_<NAME> for each program of the package, built before the
    // tests (L5).
    std::vector<std::pair<std::string, std::string>> programEnv;
    // In a workspace plan, the same per member (the member's package name):
    // a member's tests are told its own programs, and two members may each
    // have a program of one name.
    std::map<std::string, std::vector<std::pair<std::string, std::string>>> memberProgramEnv;

    // How the test binaries are executed, resolved once for the build
    // (#544): every test of one build shares a target.
    RunnerChoice                             runnerChoice;
    std::vector<std::string>                 runnerTmpl;
    // The execution host's wrapper (`run_under`), located once (§3.7).
    std::vector<std::string>                 runUnderPrefix;
    // Non-empty ⇒ no test is spawned; every one is reported NotRun with it.
    std::string                              invocationNotRunReason;
    // The reason is printed once per build, in full, before the first test it
    // leaves not run; the summary of each member repeats its first line.
    bool                                     invocationReasonPrinted = false;
    // Non-zero: there is nothing to execute the tests with, and this is the
    // exit status every member of the build returns.
    int                                      runnerFatal = 0;
    // The tests are reported built and not run (`unreachableIsBuilt`).
    bool                                     builtNotRunHere = false;
    // Set by the first worker whose spawn the kernel refused; every worker
    // checks it before spawning. Workers already past the check may be
    // refused the same way — harmless, a refused spawn has no side effects —
    // and each such result is NotRun, not RunFail. The reason is printed once.
    std::atomic<bool>                        hostCannotRun{false};
    std::string                              hostCannotRunReason;
    // The first test executed directly was read for a missing `#!`
    // interpreter (#621); the note, if any, is printed once per build.
    bool                                     interpreterNoted = false;
};

// The sources the test programs state themselves: each program's entry and, of a
// program of several files, the others too. They are built with their program and
// never with the package: `mcpp test e2e/build` compiled the 90 files of the
// program `unit` beside it, eight minutes of one run (mcpp#1137).
static std::set<std::filesystem::path> test_sources(const BuildContext& ctx) {
    std::set<std::filesystem::path> own;
    for (auto& lu : ctx.plan.linkUnits) {
        if (lu.kind != mcpp::build::LinkUnit::TestBinary) continue;
        if (lu.entryMain) own.insert(*lu.entryMain);
        own.insert(lu.ownSources.begin(), lu.ownSources.end());
    }
    return own;
}

// Phase A goal set: every shared prerequisite — all package/dep compile
// units EXCEPT the tests' own sources, plus any non-test link outputs.
// In test mode the lib link unit is skipped entirely (plan.cppm), so the
// package's module objects are the only place shared breakage can show
// up; building them here is what keeps a broken src/ module a PACKAGE
// error instead of N identical per-test compile failures.
static std::vector<std::string> test_package_goals(const BuildContext& ctx) {
    const auto own = test_sources(ctx);
    std::vector<std::string> goals;
    for (auto& cu : ctx.plan.compileUnits)
        if (!own.contains(cu.source))
            goals.push_back(cu.object.generic_string());
    for (auto& lu : ctx.plan.linkUnits)
        if (lu.kind != mcpp::build::LinkUnit::TestBinary)
            goals.push_back(lu.output.generic_string());
    return goals;
}

// The part of Phase A that one member's tests need: the objects of the
// member's closure, which are the ones its test binaries link other than the
// tests' own sources. A member whose package does not build is found by
// building these alone, so that a group's other members still run.
static std::vector<std::string> member_package_goals(const BuildContext& ctx,
                                                    std::string_view owner) {
    const auto own = test_sources(ctx);
    std::set<std::filesystem::path> ownObjects;
    for (auto& cu : ctx.plan.compileUnits)
        if (own.contains(cu.source)) ownObjects.insert(cu.object);
    std::set<std::filesystem::path> seen;
    std::vector<std::string> goals;
    for (auto& lu : ctx.plan.linkUnits) {
        if (lu.kind != mcpp::build::LinkUnit::TestBinary || lu.memberOf != owner) continue;
        for (auto& o : lu.objects)
            if (!ownObjects.contains(o) && seen.insert(o).second)
                goals.push_back(o.generic_string());
    }
    return goals;
}

// Phase A, run against `tb` (see the note at its two callers): everything
// every test shares, built once. Nullopt when it built; else the failure,
// which the caller reports. Its wall time is added to the build's.
static std::optional<BuildError> test_phase_a(TestBuild& tb, const TestOptions& testOpts,
                                              bool json) {
    auto* ctx = &*tb.ctx;
    auto& backend = tb.backend;
    auto pkgTargets = test_package_goals(*ctx);
    if (pkgTargets.empty()) return std::nullopt;
    mcpp::build::BuildOptions aOpts;
    aOpts.ninjaTargets = pkgTargets;
    aOpts.buildTimeoutSecs = static_cast<unsigned>(testOpts.buildTimeoutSecs);
    // Phase A is the package's own build, and is reported as `mcpp build`
    // reports one (build progress design 2026-09-29); the tests' own
    // builds and runs below keep their per-test lines.
    std::optional<mcpp::build::progress::Build> phaseReport;
    if (!json && !mcpp::ui::is_quiet()) {
        phaseReport.emplace(ctx->outputDir);
        aOpts.progress = &*phaseReport;
    }
    auto tPhaseA = std::chrono::steady_clock::now();
    auto a = backend->build(ctx->plan, aOpts);
    tb.buildMs += std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - tPhaseA).count();
    if (!a) return std::move(a.error());
    tb.ninjaProgram = a->ninjaProgram;
    tb.ninjaEnvKey = a->runtimeEnvKey;
    tb.ninjaEnvValue = a->runtimeEnvValue;

    // M3.2: populate BMI cache for deps that did NOT hit cache — deps
    // are package-level artifacts, so this belongs right after Phase A.
    mcpp::build::populate_dependency_cache(*ctx);

    // No "Finished test" line here: Phase A only built the shared
    // prerequisites. Printing a success banner right before per-test
    // failures read as a contradiction; the final summary carries timing.
    return std::nullopt;
}

// The run store of a build, and the durations its earlier runs measured (docs/08
// "The order of a run"), read before anything runs.
static std::filesystem::path test_store(const BuildContext& ctx) {
    return ctx.projectRoot / (ctx.manifest.testStore.empty() ? std::string("target/mtest") : ctx.manifest.testStore);
}
static mcpp::build::test_schedule::History test_history(const BuildContext& ctx, const TestOptions& testOpts) {
    if (ctx.manifest.testStore == "none") return {};
    return mcpp::build::test_schedule::read_history(
        test_store(ctx), 30,
        testOpts.shard ? std::optional(mcpp::invocation::get("GITHUB_RUN_ID").value_or("")) : std::nullopt,
        testOpts.shard ? std::nullopt : std::optional(machine_class()));
}
// How a run divides a program of several files (`[test] split`).
static std::string test_split(const BuildContext& ctx, const TestOptions& testOpts) {
    if (!testOpts.split.empty()) return testOpts.split;
    return ctx.manifest.testSplit.empty() ? std::string("file") : ctx.manifest.testSplit;
}

// THE SHARD, ASSIGNED BEFORE THE BUILD (mcpp#1137, SPEC-017 O10 item 4). Where
// each selected program runs whole, the assignment reads what is known now --
// the programs' names and the store -- and the shard builds its own programs
// alone. A run that divides programs, or selects cases, knows its tests only
// from the programs' lists, and is assigned when they are built; why is said
// under --verbose.
template <class Keep>
static void shard_before_build(TestBuild& tb, const TestOptions& testOpts, Keep&& keep) {
    if (!testOpts.shard) return;
    const auto after = [](std::string_view why) {
        mcpp::log::verbose("test", std::format("the shard is assigned after the build: {}", why));
    };
    if (!testOpts.cases.empty() || testOpts.listCases) return after("cases are selected (--case, --cases)");
    const auto split = test_split(*tb.ctx, testOpts);
    if (split == "case") return after("[test] split = \"case\" gives each case a process");
    const auto history = test_history(*tb.ctx, testOpts);
    if (split == "auto" && !history.empty()) return after("[test] split = \"auto\" divides programs by their measured cases");
    std::vector<double> estimates;
    std::vector<std::string> names;
    for (auto const& lu : tb.ctx->plan.linkUnits) {
        if (!keep(lu)) continue;
        if (split != "none" && lu.ownSources.size() >= 2)
            return after(std::format("{} is divided by its files ([test] split = \"{}\")", lu.targetName, split));
        names.push_back(lu.targetName);
        estimates.push_back(mcpp::build::test_schedule::estimate(history, lu.targetName, {}));
    }
    const auto [index, count] = *testOpts.shard;
    const auto bin = mcpp::build::test_schedule::assign(estimates, names, static_cast<std::size_t>(count));
    tb.shardPrograms.emplace();
    tb.shardOf = names.size();
    for (std::size_t i = 0; i < names.size(); ++i)
        if (bin[i] == static_cast<std::size_t>(index - 1)) tb.shardPrograms->insert(names[i]);
}

// 6. Phase B. First a single keep-going bulk build over every selected
//    test goal — ninja parallelizes across tests and a failing test does
//    not stop the rest (-k 0). The result is deliberately ignored: the
//    per-test loop below re-drives each goal so a failure is attributed to
//    exactly one test.
//
//    ...but ONLY when this bulk build failed. A re-drive was assumed to be
//    a near no-op, and it is not: a drive re-emits build.ninja, rewrites
//    compile_commands.json, spawns ninja and re-validates the runtime
//    closure. Measured on the 83-test suite AFTER the rule E fix, that is
//    still ~39ms x 83 = 3.2s of a 5.3s hot run — spent re-asking a question
//    the bulk build just answered for every test at once.
//
//    `-k 0` means the bulk exit code is 0 IFF every selected goal built, so
//    it carries exactly the information the loop was re-deriving. When it
//    is non-zero the loop runs as before and each failure still names its
//    own test.
// `keep` says which test binaries are goals.
// `--since`/`--changed`: the tests of this plan the change affects, told
// before they are built (docs/08). 2 when the change cannot be read.
static int select_by_change(TestBuild& tb, const TestOptions& testOpts, bool json) {
    if (testOpts.since.empty() && testOpts.changed.empty()) return 0;
    std::vector<std::string> paths = testOpts.changed;
    if (!testOpts.since.empty()) {
        auto since = mcpp::build::test_impact::changed_since(tb.ctx->projectRoot, testOpts.since);
        if (!since) {
            mcpp::ui::error(std::format("--since {}: {}", testOpts.since, since.error()));
            return 2;
        }
        paths.insert(paths.end(), since->begin(), since->end());
    }
    for (auto& p : paths) std::ranges::replace(p, '\\', '/');
    const auto a = mcpp::build::test_impact::affected_tests(tb.ctx->plan, paths);
    tb.affected.emplace();
    for (auto const& [name, _] : a.tests) tb.affected->insert(name);
    std::size_t total = 0;
    for (auto const& lu : tb.ctx->plan.linkUnits) total += lu.kind == LinkUnit::TestBinary;
    if (json) {
        std::string tests;
        for (auto const& [name, why] : a.tests)
            tests += std::format("{}{{\"test\":\"{}\",\"why\":\"{}\"}}", tests.empty() ? "" : ",",
                                 mcpp::libs::json_fields::escaped(name), mcpp::libs::json_fields::escaped(why));
        std::println("{{\"affected\":[{}],\"of\":{},\"changed\":{}}}", tests, total, paths.size());
    } else {
        mcpp::ui::info("Affected", std::format("{} of {} test{} by {} changed path{}", a.tests.size(), total,
                                                total == 1 ? "" : "s", paths.size(), paths.size() == 1 ? "" : "s"));
        for (auto const& n : a.notes) mcpp::ui::plain(std::format("    {}", n));
    }
    return 0;
}

template <class Keep>
static void test_bulk(TestBuild& tb, const TestOptions& testOpts, Keep&& keep) {
    auto* ctx = &*tb.ctx;
    auto& backend = tb.backend;
    mcpp::build::BuildOptions bulk;
    bulk.report = mcpp::build::BuildOptions::Report::Caller;   // a test's own lines
    bulk.keepGoing = true;
    bulk.buildTimeoutSecs = static_cast<unsigned>(testOpts.buildTimeoutSecs);
    for (auto& lu : ctx->plan.linkUnits)
        if (keep(lu) && (!tb.affected || tb.affected->contains(lu.targetName)))
            bulk.ninjaTargets.push_back(lu.output.generic_string());
    if (!bulk.ninjaTargets.empty()) {
        auto tBulk = std::chrono::steady_clock::now();
        auto built = backend->build(ctx->plan, bulk);
        tb.bulkBuiltEverything = built.has_value();
        if (built) {
            if (auto placed = mcpp::build::products::publish(ctx->projectRoot, ctx->outputDir, ctx->plan.state_dir());
                !placed)
                mcpp::diag::degraded("build/products", placed.error(),
                                     "the product paths show an earlier build; the tests run the files of this one");
            tb.ninjaProgram = built->ninjaProgram;
            tb.ninjaEnvKey = built->runtimeEnvKey;
            tb.ninjaEnvValue = built->runtimeEnvValue;
        }
        tb.buildMs += std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - tBulk).count();
    }
}

// How the test binaries are executed — the SAME runner `mcpp run` uses,
// resolved ONCE per build (#544). One read point, two callers; and
// one lookup, because every test of a build shares a target, so
// "the runner's program is not there" is a fact about the build and
// is reported once rather than once per test.
//
// Nothing else about the test model changes, and that is a measured
// result rather than a simplification: semihosting propagates the
// firmware's `main` return value to the emulator's exit code
// (`return 7` → qemu exits 7, verified), so "exit code is the verdict"
// holds under a runner exactly as it does on the host.
static void test_resolve_runner(TestBuild& tb, const TestOptions& testOpts, bool json) {
    auto* ctx = &*tb.ctx;
    const bool namedRunner = !testOpts.runnerName.empty();
    tb.runnerChoice = choose_device_action(*ctx, testOpts.runnerName, testOpts.noRunner, namedRunner);
    // A runner that is not enabled leaves the tests built and not run, with
    // the way to enable it, as an artifact this machine does not reach does
    // (below); nothing is installed for it.
    if (tb.runnerChoice.notEnabled) {
        const auto why = not_enabled_message(tb.runnerChoice);
        if (testOpts.unreachableIsBuilt) {
            tb.builtNotRunHere = true;
            if (!json) mcpp::ui::info("note", std::format("built, not run on this host: {}", why));
            return;
        }
        tb.invocationNotRunReason = why;
        return;
    }
    if (!tb.runnerChoice.missing.empty()) {
        // A package that cannot be installed leaves the tests not run, said
        // once for the build as a missing program is.
        if (auto why = install_runner_packages(tb.runnerChoice); !why.empty()) {
            tb.invocationNotRunReason = why;
            mcpp::ui::error(why);
            tb.runnerFatal = 2;
            return;
        }
        tb.runnerChoice = choose_device_action(*ctx, testOpts.runnerName, testOpts.noRunner, namedRunner);
    }
    if (!tb.runnerChoice.unplaced.empty()) {
        tb.invocationNotRunReason = unplaced_message(tb.runnerChoice);
        mcpp::ui::error(tb.invocationNotRunReason);
        tb.runnerFatal = 2;
        return;
    }
    auto& runnerChoice = tb.runnerChoice;
    if (!testOpts.runnerName.empty() && runnerChoice.tmpl.empty()) {
        tb.invocationNotRunReason = std::format("no runner named '{}' for '{}'",
                                                testOpts.runnerName, runnerChoice.tripleKey);
        mcpp::ui::error(tb.invocationNotRunReason);
        tb.runnerFatal = 2;
        return;
    }
    if (runnerChoice.ignored && !json)
        mcpp::ui::info("note", std::format(
            "--no-runner: ignoring the runner declared for {}", runnerChoice.tripleKey));
    if (runnerChoice.fromManifest && !json)
        mcpp::ui::info("note", std::format(
            "[target.{}].runner overrides the runner a dependency supplied",
            runnerChoice.tripleKey));
    if (runnerChoice.freestanding && runnerChoice.tmpl.empty()) {
        mcpp::ui::error(mcpp::freestanding::no_runner_message(runnerChoice.tripleKey) + other_hosts_note(runnerChoice));
        tb.runnerFatal = 2;
        return;
    }
    // Not run, with the reason, as a missing runner is: the tests built. Or,
    // where the caller asks, built and not run (a platform package's targets).
    if (auto why = unreachable_execution(*ctx, runnerChoice, testOpts.noRunner)) {
        if (testOpts.unreachableIsBuilt) {
            tb.builtNotRunHere = true;
            if (!json) mcpp::ui::info("note", std::format("built, not run on this host: {}", *why));
            return;
        }
        tb.invocationNotRunReason = *why;
    }
    if (!testOpts.noRunner) {
        auto host = locate_run_under(*ctx, runnerChoice.tripleKey);
        if (!host.error.empty()) tb.invocationNotRunReason = host.error;
        tb.runUnderPrefix = std::move(host.prefix);
    }
    tb.runnerTmpl = runnerChoice.tmpl;
    auto& runnerTmpl = tb.runnerTmpl;
    if (!runnerTmpl.empty()) {
        auto found = mcpp::build::runner_lookup::locate(
            runnerTmpl.front(), ctx->xlingsDepBinDirs, mcpp::invocation::get("PATH").value_or(""));
        // The program the execution host runs is built once for the build
        // when it is another architecture's, and only when the tests run.
        auto tool = runner_tool(*ctx, runnerTmpl.front(), runnerChoice.tripleKey, testOpts.noRunner,
                                /*build=*/tb.invocationNotRunReason.empty() && !testOpts.noRun);
        if (!tool) {
            tb.invocationNotRunReason = tool.error();
        } else {
            if (*tool) found.program = (*tool)->program;
            if (found.program) runnerTmpl.front() = found.program->string();
            else tb.invocationNotRunReason = mcpp::build::runner_lookup::not_found_message(
                runnerChoice.tripleKey, runnerTmpl.front(), found.searched);
        }
    }
}

// A CASE THAT DECLARES CASES (a suite run as a case) is told by them: neither a
// program's line nor the run's summary counts it beside them, so that the two
// counts of one run agree (an mtest program of one suite and seven cases read
// `8 cases` on its line and `7 passed` in the summary).
bool declares_cases(const mcpp::build::test_protocol::Report& rep, const std::string& id) {
    return std::ranges::any_of(rep.cases, [&](const auto& c) {
        return c.id.size() > id.size() && c.id.starts_with(id) && c.id[id.size()] == '/';
    });
}

// A failed test whose file imports a module no package of this build provides:
// the compiler says only that the module was not built. A test's framework is a
// `[dev-dependencies]` entry (docs/08), which a manifest written over the
// skeleton's leaves out.
void print_unprovided_test_imports(const BuildPlan& plan, const std::vector<std::string>& failures) {
    auto primary = [](std::string_view n) { return std::string(n.substr(0, n.find(':'))); };
    std::set<std::string> provided{"std", "std.compat"};
    std::map<std::filesystem::path, const CompileUnit*> unitOf;
    for (auto const& cu : plan.compileUnits) {
        if (!cu.providesModule.empty()) provided.insert(primary(cu.providesModule));
        unitOf.emplace(cu.source, &cu);
    }
    std::vector<std::string> lines;
    for (auto const& lu : plan.linkUnits) {
        if (lu.kind != LinkUnit::TestBinary || !lu.entryMain
            || std::ranges::find(failures, lu.targetName) == failures.end())
            continue;
        auto it = unitOf.find(*lu.entryMain);
        if (it == unitOf.end()) continue;
        for (auto const& name : it->second->imports)
            if (!name.empty() && name.front() != '<' && name.front() != '"' && !provided.contains(primary(name)))
                lines.push_back(std::format("{} imports '{}', which no package of this build provides",
                                            lu.entryMain->filename().generic_string(), primary(name)));
    }
    if (lines.empty()) return;
    std::println("");
    for (auto const& l : lines) mcpp::ui::sentence(l);
    mcpp::ui::sentence(std::format("a test's framework is a [dev-dependencies] entry, e.g. mcpplibs.mtest = \"{}\" (docs/08)", kMtestRelease));
}

// One member's tests, against a build that exists: the per-test builds that
// the bulk pass did not answer, then the runs, then the member's summary.
// `owner` is the member's package name in the plan, which picks its test
// binaries out of a plan that holds several members' (empty: every test
// binary of the plan). `carriedMs` is the time the member has already spent
// on planning and building, which `elapsed_ms` counts; `summary.buildMs`
// arrives holding the build's wall time.
static int test_run_member(TestBuild& tb, const TestOptions& testOpts,
                           std::span<const std::string> passthrough, bool json,
                           const std::string& memberName, const std::string& owner,
                           long long carriedMs, TestRunSummary& summary) {
    auto* ctx = &*tb.ctx;
    auto& backend = tb.backend;
    const auto tLoop = std::chrono::steady_clock::now();
    const auto testStartedWall = std::chrono::system_clock::now();
    if (tb.runnerFatal) return tb.runnerFatal;
    const auto& runnerChoice = tb.runnerChoice;
    auto& runnerTmpl = tb.runnerTmpl;
    auto& invocationNotRunReason = tb.invocationNotRunReason;
    auto& hostCannotRun = tb.hostCannotRun;
    auto& hostCannotRunReason = tb.hostCannotRunReason;
    const bool bulkBuiltEverything = tb.bulkBuiltEverything;

    // Filter guard. The filter selects at the build/run stage ONLY — the plan
    // always contains every test, so build.ninja and compile_commands.json
    // stay complete (clangd depends on the latter; a filtered run must not
    // clobber it down to one entry).
    auto filter_match = [&](const mcpp::build::LinkUnit& lu) {
        return lu.kind == mcpp::build::LinkUnit::TestBinary
            && (owner.empty() || lu.memberOf == owner)
            && (!tb.affected || tb.affected->contains(lu.targetName))
            && (!tb.shardPrograms || tb.shardPrograms->contains(lu.targetName))
            && test_matches(lu, testOpts.filters);
    };
    std::vector<TestResult> results;
    auto emit_json = [&](const TestResult& r) {
        if (!json) return;
        emit_test_json(memberName, r);
    };

    // The runtime of THIS member: in a plan of several members, the plan's own
    // directories are the union over every member, and a member's tests are
    // told about its closure's alone.
    auto runtimeEnvKey = mcpp::runtime::launch_env::runtime_library_path_key();
    std::string runtimeEnvValue;
    bool hasRuntimeDirs = false;
    with_member(*ctx, owner, [&] {
        runtimeEnvValue = mcpp::runtime::launch_env::prepend_path_list(
            runtimeEnvKey, ctx->plan.runtimeLibraryDirs);
        hasRuntimeDirs = !ctx->plan.runtimeLibraryDirs.empty();
    });
    // Read once for the whole run rather than per test: it is one file, and
    // every test in a run belongs to the same subos.
    const auto subosEnv = compute_subos_env(ctx->plan);

    // macOS deliberately has no runtime-library-path key (env.cppm): injecting
    // DYLD_LIBRARY_PATH would reach every executable ninja launches and can
    // make system frameworks load a private libc++. The consequence is that a
    // test needing `[runtime] library_dirs` passes on Linux/Windows and fails
    // here with a dyld error that names neither the cause nor the platform —
    // so say it out loud rather than leaving the difference silent.
    if (mcpplibs::os::host() == mcpplibs::os::platform::macos) {
        if (runtimeEnvKey.empty() && hasRuntimeDirs) {
            mcpp::diag::warning("test/runtime-path",
                "macOS does not inject a runtime library path for test binaries "
                "(DYLD_LIBRARY_PATH is deliberately not set); dependencies must be "
                "reachable through the binary's rpath. A dyld 'image not found' "
                "failure below is this difference, not a broken test.");
        }
    }

    // How many test binaries run at once.
    //
    // The tests themselves were never the slow part — MEASURED on the 83-test
    // suite, the whole run phase is 1.8s against a 190s total — so this is the
    // tail, not the fix. It is still worth having: after the build-side work
    // (rule E, the per-test re-drive) the run phase is HALF of what is left.
    //
    // ONE test runs in the foreground, unbuffered. That is the debugging case:
    // a single long test streaming its progress is worth more than the ~0ms
    // concurrency would save on it, and capturing would hold that output back
    // until the test ended — including when it hangs, which is exactly when a
    // reader needs it.
    const int runJobs = [&] {
        // The machine's `[build] default_jobs` applies HERE TOO, and that is a
        // decision rather than an inheritance. A test runner at ten concurrent
        // processes has the same memory shape as a compile at ten, so someone
        // who set a machine-wide number almost certainly meant it for both;
        // `docs/04-mcpp-toml.md` says so, because one key with two
        // behaviours has to be stated. Absent, this path takes the processors
        // mcpp may use rather than the backend's default, since there is no
        // backend to defer to.
        const int j = mcpp::build::schedule::resolve_jobs(ctx->manifest, {},
                                                          ctx->globalDefaultJobs);
        return j > 0 ? j : static_cast<int>(mcpplibs::os::machine::processors().logical);
    }();

    // THE DURATIONS EARLIER RUNS MEASURED (docs/08 "The order of a run"): the
    // run store, read once before anything runs. A run orders its tests
    // longest first by them, `[test] split = "auto"` divides a part longer
    // than its share, and `--shard` assigns the tests to shards. Measured on
    // the e2e programs (design 2026-11-14): one file of two cases ran 807 s at
    // the end of a 1931 s run while the other workers stood idle.
    const auto storeDir = test_store(*ctx);
    const auto history = test_history(*ctx, testOpts);

    using Runnable = TestRunnable;
    std::vector<Runnable> runnable;

    // Executes `list`, appending to `results` and emitting the per-test line.
    //
    // Output is CAPTURED whenever more than one test runs, and printed as one
    // contiguous block when that test finishes. Streaming N tests straight to
    // the terminal interleaves them line by line, which does not just look
    // untidy — it makes a failing assertion unattributable, and the whole
    // reason the per-test loop exists is attribution.

    // A run of a program under the protocol: its directory emptied, the
    // variables of `mode` (P2.1), the report beside them.
    auto protocol_run = [&](const Runnable& r, std::string_view mode) {
        std::error_code ec;
        const auto reportName = mode == "list" ? "list.ndjson" : "report.ndjson";
        std::filesystem::remove(r.protocolDir / reportName, ec);
        std::filesystem::remove_all(r.protocolDir / "tmp", ec);
        std::filesystem::create_directories(r.protocolDir / "tmp", ec);
        return mcpp::build::test_protocol::variables(mode, r.protocolDir / reportName,
                                                     mode == "list" ? std::nullopt : r.select,
                                                     r.protocolDir / "tmp", testOpts.seed);
    };
    // The variables of a run, stated whole: those mcpp states for it, and the
    // others removed, so that an outer runner's (mcpp test run by mtest, by
    // an e2e suite) do not reach the program (P2.2).
    auto state_protocol = [&](const Runnable& r, std::string_view mode, mcpp::run::Options& o) {
        auto stated = protocol_run(r, mode);
        for (auto v : mcpp::build::test_protocol::kVariables)
            if (std::ranges::none_of(stated, [&](const auto& kv) { return kv.first == v; }))
                o.unset.emplace_back(v);
        for (auto& kv : stated) o.env.push_back(std::move(kv));
    };
    const bool exclusiveDevice = (ctx->manifest.buildConfig.runExclusive
                                  || ctx->plan.platform.fields.runner.exclusive)
                              && !runnerChoice.tmpl.empty();
    std::vector<mcpp::build::test_fixture::Run> fixtureRuns;
    auto run_tests_now = [&](std::vector<Runnable>& list) {
        if (list.empty()) return;
        // THE RUN FIXTURES (SPEC-017 P11, design 2026-11-20 §5.10): the program that serves each,
        // taken before the shard keeps its own, since a shard's users need not include it.
        namespace tf = mcpp::build::test_fixture;
        std::map<std::string, tf::Provider> providers;
        for (auto const& r : list)
            for (auto const& f : r.serves)
                providers.try_emplace(f, tf::Provider{r.partOf.empty() ? r.name : r.partOf, r.argv, r.env, r.cwd});
        // Each test's measured duration: of the cases it selects, or of the
        // program whole.
        namespace ts = mcpp::build::test_schedule;
        for (auto& r : list) {
            if (r.estimateMs >= 0) continue;
            std::vector<std::string> ids;
            if (r.select) {
                std::ifstream in(*r.select);
                for (std::string line; std::getline(in, line);)
                    if (!line.empty()) ids.push_back(line);
            }
            // A part's cases are measured as cases of the program it is of.
            r.estimateMs = ts::estimate(history, r.partOf.empty() ? r.name : r.partOf, ids);
        }
        // THE SHARD: every test assigned, longest first, to the shard with the
        // least work; this command runs its own. The assignment reads only the
        // store and the list, so each shard computes the same one. One assigned
        // before the build is the list already.
        const auto said = [&](std::size_t mine, std::size_t all) {
            if (json) return;
            const auto [index, count] = *testOpts.shard;
            mcpp::ui::info("Shard", std::format("{}/{}: {} of {} test(s){}", index, count, mine, all,
                                               history.empty() ? ", no measured run in the store" : ""));
        };
        if (tb.shardPrograms) {
            for (auto const& r : list)
                for (auto const& f : fixtures_used(r))
                    tb.shardWhole = tb.shardWhole || !providers.contains(f);
            if (tb.shardWhole) return;
            said(tb.shardPrograms->size(), tb.shardOf);   // one that did not build is of the shard too
        } else if (testOpts.shard) {
            const auto [index, count] = *testOpts.shard;
            std::vector<double> est;
            std::vector<std::string> names;
            for (const auto& r : list) { est.push_back(r.estimateMs); names.push_back(r.name); }
            const auto bin = ts::assign(est, names, static_cast<std::size_t>(count));
            std::vector<Runnable> mine;
            for (std::size_t i = 0; i < list.size(); ++i)
                if (bin[i] == static_cast<std::size_t>(index - 1)) mine.push_back(std::move(list[i]));
            said(mine.size(), list.size());
            list = std::move(mine);
            if (list.empty()) return;
        }
        // The longest first, so that the longest work does not start last.
        std::ranges::stable_sort(list, std::greater{}, &Runnable::estimateMs);
        // Each fixture starts before its first user and ends after its last; a run whose cases
        // use none starts nothing.
        std::vector<std::vector<std::string>> usesOf(list.size());
        std::map<std::string, int> users;
        for (std::size_t i = 0; i < list.size(); ++i) {
            usesOf[i] = fixtures_used(list[i]);
            for (auto const& f : usesOf[i]) ++users[f];
        }
        std::optional<tf::Server> fixtures;
        if (!users.empty())
            fixtures.emplace(std::move(providers), std::move(users), tLoop,
                             std::chrono::seconds(testOpts.timeoutSecs > 0 ? testOpts.timeoutSecs : 3600));
        const bool capture = json || list.size() > 1;
        // The limit of one test's process: `--timeout`, or what its cases
        // state when that is longer; `--timeout 0` disables both.
        const auto limit_of = [&](const Runnable& r) {
            if (testOpts.timeoutSecs <= 0) return 0.0;
            return (std::max)(static_cast<double>(testOpts.timeoutSecs), r.declaredSecs);
        };
        // A PHYSICAL BOARD IS A MUTEX, AND NOTHING ELSE THIS POOL HAS EVER
        // SCHEDULED WAS ONE.
        //
        // An emulator takes N concurrent instances; a probe attached to one
        // board does not. Two `probe-rs` processes reaching for the same device
        // do not fail cleanly — they interleave, and the verdict they produce is
        // about neither test. Nothing in the argv says which case this is, so
        // the BOARD says it, once, with `mcpp:run-exclusive=1`, and the
        // project never has to remember `-j1`.
        //
        // Clamped rather than made an error: an exclusive target with one test
        // is an ordinary run, and refusing it would turn a correct
        // configuration into a failure.
        const int runJobsHere = exclusiveDevice ? 1 : runJobs;
        if (exclusiveDevice && runJobs > 1 && list.size() > 1) {
            mcpp::ui::info("note", std::format(
                "the target declares an exclusive device, so {} tests run one at "
                "a time", list.size()));
        }
        const int workers = capture
            ? std::min<int>(runJobsHere, static_cast<int>(list.size())) : 1;

        // A test that holds the machine (P7.1) runs with no other beside it:
        // those tests are queued last and take the gate whole, every other test
        // shares it. Queued last, no test that shares the gate starts after one
        // that waits for it.
        std::ranges::stable_partition(list, [](const Runnable& r) { return !r.alone; });
        std::shared_mutex machineGate;

        auto tRunPhase = std::chrono::steady_clock::now();
        std::atomic<std::size_t> next{0};
        std::mutex reportMutex;
        std::string ranNothingSaid;   // what the runner last said when it ran nothing

        // ONE BUDGET FOR THE MACHINE (SPEC-017 O11, design 2026-11-20 §5.5): a
        // directory of a slot file per job of the run; each worker holds one
        // while it runs tests and states it to them (MTEST_BUDGET,
        // MTEST_BUDGET_HELD), so a build a test starts runs its first compiler
        // on that slot and takes the others from the slots no worker holds.
        // Four shards' tests each building in parallel queued 7 to 9 processes
        // on 4 processors, and a step took 2.3 times its time alone (§3.1).
        // Inside another runner's budget (a test that runs `mcpp test`) that
        // one is used: the first worker has the slot held for this process.
        const auto outerBudget = mcpp::invocation::get("MTEST_BUDGET");
        const bool nestedBudget = outerBudget && !outerBudget->empty();
        const auto outerHeld = mcpp::invocation::get("MTEST_BUDGET_HELD").value_or("");
        std::filesystem::path budgetDir;
        if (nestedBudget) {
            budgetDir = mcpp::home::from_utf8(*outerBudget);
        } else {
            std::error_code ec;
            budgetDir = std::filesystem::temp_directory_path(ec)
                / std::format("mcpp-budget-{}-{}", mcpplibs::os::process::self() ? mcpplibs::os::process::self()->id : 0,
                              std::chrono::steady_clock::now().time_since_epoch().count());
            std::filesystem::create_directories(budgetDir, ec);
            for (int i = 0; i < std::max(1, runJobsHere); ++i)
                std::ofstream(budgetDir / std::format("slot-{}", i), std::ios::binary);
        }
        struct OwnedBudget {
            std::filesystem::path dir;
            ~OwnedBudget() { std::error_code ec; if (!dir.empty()) std::filesystem::remove_all(dir, ec); }
        } ownedBudget{nestedBudget ? std::filesystem::path{} : budgetDir};
        // `forTest`: the worker has a test to run and waits until a slot is free.
        auto take_slot = [&](int workerId, bool forTest = false) -> std::pair<std::string, std::optional<mcpplibs::os::fs::lock>> {
            if (nestedBudget && workerId == 0 && !outerHeld.empty()) return {outerHeld, std::nullopt};
            std::vector<std::filesystem::path> slots;
            std::error_code ec;
            for (const auto& e : std::filesystem::directory_iterator(budgetDir, ec))
                if (e.path().filename().string().starts_with("slot-") && mcpp::home::spelling(e.path()) != outerHeld)
                    slots.push_back(e.path());
            std::ranges::sort(slots);
            for (;;) {
                for (const auto& f : slots)
                    if (auto l = mcpplibs::os::fs::lock::acquire(f, mcpplibs::os::fs::lock::kind::exclusive, false))
                        return {mcpp::home::spelling(f), std::move(*l)};
                if (slots.empty()) return {{}, std::nullopt};
                // A worker that waits for a slot while the others have taken every test has none
                // to run. Inside another runner's budget every other slot can stay held until
                // this run ends: the first worker ran the whole list on the held slot, and the
                // others waited for a slot forever (measured: a `mcpp test` inside a case of a
                // four-worker shard ran out its 600 s).
                if (!forTest && next.load() >= list.size()) return {{}, std::nullopt};
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
        };

        auto worker = [&](int workerId) {
            auto taken = take_slot(workerId);
            std::string slotFile = std::move(taken.first);
            std::optional<mcpplibs::os::fs::lock> slotLock = std::move(taken.second);
            // A WORKER THAT WAITS AT THE GATE HOLDS NO SLOT (P7.1 with O11): the test that holds
            // the machine has the budget's slots, its worker's and those of the workers that wait
            // for it. Measured: with each worker keeping its slot while it waited, the build of a
            // test that holds the machine ran on the one slot its worker held, one compiler at a
            // time (cases 234 and 860 on four processors). In a budget of its own the run has a
            // slot per worker, so one given back is found again; inside another runner's budget a
            // slot given back may stay another's until that run ends, and the worker keeps it.
            const auto pass_gate = [&](auto& gate) {
                if (nestedBudget) { gate.lock(); return; }
                if (gate.try_lock()) return;
                slotLock.reset();
                slotFile.clear();
                gate.lock();
                auto again = take_slot(workerId, /*forTest=*/true);
                slotFile = std::move(again.first);
                slotLock = std::move(again.second);
            };
            for (;;) {
                std::size_t i = next.fetch_add(1);
                if (i >= list.size()) return;
                auto& r = list[i];
                std::unique_lock<std::shared_mutex> holdsMachine(machineGate, std::defer_lock);
                std::shared_lock<std::shared_mutex> besideOthers(machineGate, std::defer_lock);
                if (r.alone) pass_gate(holdsMachine);
                else pass_gate(besideOthers);
                // The schedule, recorded with the result (the mtest store).
                const auto stamp_schedule = [&, startedAt = std::chrono::steady_clock::now()] {
                    auto& t = results.back();
                    t.startedMs = std::chrono::duration_cast<std::chrono::milliseconds>(startedAt - tLoop).count();
                    t.worker = workerId;
                    t.partOf = r.partOf;
                    t.divides = r.divides;
                    t.alone = r.alone;
                    t.limitSecs = limit_of(r);
                    t.caseSecs = r.caseSecs;
                    if (r.select) {
                        std::ifstream in(*r.select);
                        for (std::string line; std::getline(in, line);)
                            if (!line.empty()) t.select.push_back(line);
                    }
                };

                // Stamped HERE, immediately before the exec — not when the
                // test was queued.
                //
                // Discovery, building and attribution all happen in a first
                // pass that completes before any test runs, and the workers
                // then take tests off a queue. A start time captured at queue
                // time therefore includes the whole preparation phase plus
                // however long this test waited for a worker, and `ok (2.30s)`
                // for a test that ran in 30ms is not a slow test, it is a
                // mislabelled one. The phase's own wall time is measured
                // separately by `tRunPhase` below.
                // Nothing to spawn when the invocation already knows the
                // answer: the runner is missing, or an earlier spawn was
                // refused by the kernel. Recorded as NotRun with that reason.
                if (!invocationNotRunReason.empty() || hostCannotRun.load()) {
                    std::scoped_lock lock(reportMutex);
                    if (!json) mcpp::ui::plain(std::format("{} ... not run", r.name));
                    results.push_back({r.name, TestResult::St::NotRun, 0, {}, {}, 0, false,
                                       invocationNotRunReason.empty() ? hostCannotRunReason
                                                                      : invocationNotRunReason});
                    std::fflush(libc::stdout());
                    emit_json(results.back());
                    continue;
                }

                const auto tStart = std::chrono::steady_clock::now();
                bool timedOut = false;
                int exitCode = 0;
                int spawnErr = 0;
                std::string spawnDetail;
                std::string runOutput;
                // The protocol's variables reach a program that implements
                // it, stated for this run, and no other program (P1.2, P2.2).
                mcpp::run::Options runOpts;
                runOpts.env = r.env;
                if (!slotFile.empty()) {
                    runOpts.env.emplace_back("MTEST_BUDGET", mcpp::home::spelling(budgetDir));
                    runOpts.env.emplace_back("MTEST_BUDGET_HELD", slotFile);
                }
                runOpts.cwd = r.cwd.string();
                runOpts.input = mcpp::run::Input::inherit;
                runOpts.streams = capture ? mcpp::run::Streams::merged : mcpp::run::Streams::inherit;
                runOpts.total = std::chrono::milliseconds(static_cast<long long>(limit_of(r) * 1000));
                runOpts.report_spawn_failure = false;
                if (r.protocol) {
                    state_protocol(r, "run", runOpts);
                } else {
                    for (auto v : mcpp::build::test_protocol::kVariables) runOpts.unset.emplace_back(v);
                }
                // A fixture that is not ready is the machine's failure: the program does not run
                // and its record says `infra` (P11.4).
                std::string notReady;
                for (auto const& f : usesOf[i]) {
                    auto endpoint = fixtures->acquire(f);
                    if (!endpoint) { notReady = endpoint.error(); break; }
                    runOpts.env.emplace_back(tf::variable(f), *endpoint);
                }
                const auto release_fixtures = [&] {
                    for (auto const& f : usesOf[i]) fixtures->release(f);
                };
                if (!notReady.empty()) {
                    release_fixtures();
                    std::scoped_lock lock(reportMutex);
                    if (!json) mcpp::ui::plain(std::format("{} ... not run ({})", r.name, notReady));
                    results.push_back({r.name, TestResult::St::NotRun, 0, {}, {}, 0, false, notReady, r.buildMs});
                    results.back().infra = true;
                    results.back().fixtures = usesOf[i];
                    stamp_schedule();
                    std::fflush(libc::stdout());
                    emit_json(results.back());
                    continue;
                }
                if (!capture) mcpp::ui::status("Running", std::format("bin/{}", r.name));
                // THE CASES AS THEY HAPPEN (feature `test-case-stream`): the
                // report is NDJSON the program appends event by event (P5.1),
                // so under `--message-format json` it is read while the program
                // runs and each case's beginning and end is a record of its own,
                // before the program's record. The program's record is unchanged.
                namespace tp = mcpp::build::test_protocol;
                tp::ReportReader reader;
                const auto reportFile = r.protocolDir / "report.ndjson";
                const long long programStartMs =
                    std::chrono::duration_cast<std::chrono::milliseconds>(tStart - tLoop).count();
                std::mutex readerMutex;
                auto stream_changes = [&] {
                    std::scoped_lock readerLock(readerMutex);
                    for (auto const& ch : reader.poll(reportFile)) {
                        auto const& c = reader.report().cases[ch.index];
                        nlohmann::ordered_json body = {{"member", memberName}, {"test", r.name}, {"id", c.id},
                                                       {"event", ch.ended ? "end" : "begin"}};
                        if (!ch.ended) {
                            if (c.t >= 0) body["t_ms"] = static_cast<long long>(programStartMs + c.t);
                        } else {
                            const auto one = tp::case_json(c);
                            for (auto it = one.begin(); it != one.end(); ++it)
                                if (it.key() != "id") body[it.key()] = *it;
                        }
                        std::scoped_lock lock(reportMutex);
                        mcpp::ui::document(mcpp::wire::text(nlohmann::ordered_json{{"case", std::move(body)}}) + "\n");
                        std::fflush(libc::stdout());
                    }
                };
                const bool streamCases = json && r.protocol;
                {
                    std::jthread watcher;
                    if (streamCases)
                        watcher = std::jthread([&](std::stop_token stop) {
                            while (!stop.stop_requested()) {
                                stream_changes();
                                // A tenth of a second: a case is stated as it ends, at a
                                // cost of one read of the new bytes per tick.
                                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                            }
                        });
                    auto rr = mcpp::run::execute(r.argv, runOpts);
                    if (watcher.joinable()) { watcher.request_stop(); watcher.join(); }
                    release_fixtures();
                    exitCode = rr.exit_code;
                    timedOut = rr.timed_out;
                    spawnErr = rr.spawn_error;
                    runOutput = std::move(rr.output);
                    spawnDetail = std::move(rr.spawn_detail);
                }
                auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - tStart).count();
                // What the program reported of its cases (P5); a report whose
                // cases failed is a failure though the program exited zero
                // (P5.5).
                mcpp::build::test_protocol::Report report;
                std::string casesNote;
                int spoken = r.protocol;
                if (r.protocol && spawnErr == 0) {
                    // What the watcher did not reach yet, then the report as
                    // `read_report` closes it (P5.4).
                    if (streamCases) stream_changes(); else reader.poll(reportFile);
                    report = reader.finish(exitCode);
                    // A CASE'S OWN OUTPUT (SPEC-017 O8, feature `test-output`):
                    // the program's `output` events, or, of a program that ran
                    // one case, all that it wrote. Several cases share a stream
                    // the program buffers, which no reading of it divides.
                    if (report.cases.size() == 1 && !report.cases.front().outputStated)
                        report.cases.front().output = runOutput;
                    std::error_code ec;
                    std::filesystem::remove_all(r.protocolDir / "tmp", ec);
                    if (!report.spoke && !timedOut) {
                        // The marker without the protocol: one case, its exit status.
                        report = {};
                        spoken = 0;
                    } else {
                        const auto told = std::ranges::count_if(report.cases, [&](const auto& c) {
                            return !declares_cases(report, c.id);
                        });
                        casesNote = std::format(", {} case{}", told, told == 1 ? "" : "s");
                        if (exitCode == 0 && !timedOut && report.failed()) exitCode = 1;
                    }
                }

                std::scoped_lock lock(reportMutex);
                if (spawnErr != 0) {
                    // Refused before it ran (#544). With a runner the failure
                    // is the runner's own; without one, ENOEXEC is the kernel
                    // saying this host cannot load the artifact. Either way
                    // it is a fact about the invocation, so it is printed once
                    // and every later test is NotRun without a spawn.
                    using namespace mcpp::build::runner_lookup;
                    std::string reason;
                    if (!runnerTmpl.empty())
                        reason = spawn_failed_message(r.argv.front(), spawnErr, spawnDetail);
                    else if (classify(spawnErr) == SpawnClass::Unloadable)
                        reason = std::format(
                            "this host cannot execute {} artifacts: {} (error {}); "
                            "declare [target.{}].runner, or pass --no-runner on a "
                            "host that can",
                            runnerChoice.tripleKey, errno_text(spawnErr), spawnErr,
                            runnerChoice.tripleKey);
                    else
                        reason = spawn_failed_message(r.argv.front(), spawnErr, spawnDetail);
                    if (!hostCannotRun.exchange(true)) {
                        hostCannotRunReason = reason;
                        if (!json) mcpp::diag::warning("build", reason);
                    }
                    if (!json) mcpp::ui::plain(std::format("{} ... not run", r.name));
                    results.push_back({r.name, TestResult::St::NotRun, 0, {}, {}, ms, false,
                                       reason, r.buildMs});
                    stamp_schedule();
                    std::fflush(libc::stdout());
                    emit_json(results.back());
                    continue;
                }
                if (timedOut) {
                    if (!json) mcpp::ui::plain(std::format(
                        "{} ... FAIL (timeout after {}s)", r.name, static_cast<long long>(limit_of(r))));
                    results.push_back({r.name, TestResult::St::RunFail, exitCode, {},
                                       runOutput, ms, true, {}, r.buildMs});
                } else if (ran_nothing(runnerChoice, !runnerTmpl.empty(), exitCode, spoken)) {
                    // The runner had nothing to run it on: the same words for every test it is asked to run, shown
                    // under the first.
                    if (!json) mcpp::ui::plain(std::format("{} ... not run", r.name));
                    if (std::exchange(ranNothingSaid, runOutput) == runOutput) runOutput.clear();
                    results.push_back({r.name, TestResult::St::NotRun, exitCode, {}, runOutput, ms, false,
                                       ran_nothing_reason(r.argv.front(), exitCode, ranNothingSaid), r.buildMs});
                } else if (exitCode == 0) {
                    if (!json) mcpp::ui::plain(std::format(
                        "{} ... ok ({:.2f}s{})", r.name, static_cast<double>(ms) / 1000.0, casesNote));
                    results.push_back({r.name, TestResult::St::Pass, 0, {},
                                       runOutput, ms, false, {}, r.buildMs});
                } else {
                    if (!json) mcpp::ui::plain(std::format(
                        "{} ... FAIL (exit {}, {:.2f}s{})", r.name, exitCode,
                        static_cast<double>(ms) / 1000.0, casesNote));
                    results.push_back({r.name, TestResult::St::RunFail, exitCode, {},
                                       runOutput, ms, false, {}, r.buildMs});
                }
                results.back().protocol = spoken;
                results.back().report = std::move(report);
                results.back().fixtures = usesOf[i];
                stamp_schedule();
                results.back().guide = r.guide;
                // The captured output belongs directly under its own line, or
                // it is attributable to nothing.
                if (!json && capture && !runOutput.empty()) {
                    std::fputs(runOutput.c_str(), libc::stdout());
                    if (runOutput.back() != '\n') std::fputc('\n', libc::stdout());
                }
                std::fflush(libc::stdout());
                emit_json(results.back());
            }
        };

        if (workers <= 1) {
            worker(0);
        } else {
            std::vector<std::thread> pool;
            pool.reserve(static_cast<std::size_t>(workers));
            for (int w = 0; w < workers; ++w) pool.emplace_back(worker, w);
            for (auto& t : pool) t.join();
        }
        if (fixtures) std::ranges::move(fixtures->finish(), std::back_inserter(fixtureRuns));
        // WALL time of the phase, not the sum of the per-test durations: with
        // N running at once that sum exceeds the elapsed time and the summary
        // would report a run phase longer than the whole command.
        summary.runMs += std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - tRunPhase).count();
    };

    // The build part of a test's duration is that test binary's own edges, its
    // main TU and its link, among the ones ninja logged for this build. Read
    // once when the bulk pass built every test; after each drive otherwise,
    // since a drive logs its own.
    std::map<std::string, long long> edgeMs;
    auto read_edges = [&] {
        edgeMs.clear();
        for (auto& e : ninja_edges_since(tb.ninjaLog, tb.logFrom)) edgeMs[e.output] += e.ms;
    };
    read_edges();
    std::map<std::filesystem::path, std::filesystem::path> objectOf;
    for (auto& cu : ctx->plan.compileUnits) objectOf[cu.source] = cu.object;
    // The files a test program is compiled from (docs/50 §8 `sources`): the
    // sources of its objects, and of the objects of each static library it
    // links. What a runner that selects tests by change reads.
    std::map<std::filesystem::path, std::filesystem::path> sourceOf;
    for (auto& cu : ctx->plan.compileUnits) sourceOf[cu.object] = cu.source;
    std::map<std::filesystem::path, const mcpp::build::LinkUnit*> archiveOf;
    for (auto& unit : ctx->plan.linkUnits)
        if (unit.kind == mcpp::build::LinkUnit::StaticLibrary) archiveOf[unit.output] = &unit;
    auto sources_of = [&](const mcpp::build::LinkUnit& unit) {
        std::set<std::string> files;
        auto add_objects = [&](const std::vector<std::filesystem::path>& objects) {
            for (auto& o : objects)
                if (auto it = sourceOf.find(o); it != sourceOf.end())
                    files.insert(it->second.generic_string());
        };
        add_objects(unit.objects);
        for (auto& input : unit.implicitInputs)
            if (auto a = archiveOf.find(input); a != archiveOf.end()) add_objects(a->second->objects);
        return std::vector<std::string>(files.begin(), files.end());
    };
    // The guide of the framework a test is written with: its entry's package,
    // else -- a protocol program with its own `main` -- the graph's one
    // framework that states a guide.
    auto guide_of = [&](const mcpp::build::LinkUnit& unit, int protocol) {
        std::vector<const mcpp::build::TestFramework*> guided;
        for (auto const& f : ctx->plan.testFrameworks) {
            if (f.guide.empty()) continue;
            if (!unit.testFramework.empty() && f.package == unit.testFramework) return f.guide;
            guided.push_back(&f);
        }
        return unit.testFramework.empty() && protocol && guided.size() == 1 ? guided.front()->guide
                                                                            : std::string{};
    };
    // Where a protocol program's report, selection and case directory are:
    // one directory per test under the configuration's output.
    // THE PROTOCOL FILES ARE THIS INVOCATION'S (`test-protocol/<pid>-<start>/<test>`).
    // The build directory's lock is released before the first test runs, so two
    // `mcpp test` of one configuration may run one program at once; each
    // reports into its own directory. The directory goes when the invocation
    // ends, and one whose process is no longer alive goes when the next starts.
    const auto protocolRoot = [&] {
        const auto root = ctx->outputDir / "test-protocol";
        std::error_code ec;
        for (auto const& e : std::filesystem::directory_iterator(root, ec)) {
            const auto name = e.path().filename().string();
            const auto dash = name.find('-');
            if (dash == std::string::npos) continue;
            mcpplibs::os::process::program who{};
            const auto a = std::from_chars(name.data(), name.data() + dash, who.id);
            const auto b = std::from_chars(name.data() + dash + 1, name.data() + name.size(), who.started_ns);
            if (a.ec != std::errc{} || b.ec != std::errc{} || b.ptr != name.data() + name.size()) continue;
            if (!mcpplibs::os::process::alive(who)) std::filesystem::remove_all(e.path(), ec);
        }
        const auto self = mcpplibs::os::process::self();
        return self ? root / std::format("{}-{}", self->id, self->started_ns)
                    : root / std::format("{}", mcpp::build::dirlock::process_id());
    }();
    struct ProtocolRootGuard {
        std::filesystem::path dir;
        ~ProtocolRootGuard() { std::error_code ec; std::filesystem::remove_all(dir, ec); }
    } protocolRootGuard{protocolRoot};
    auto protocol_dir = [&](std::string_view testName) {
        std::string leaf(testName);
        for (auto& ch : leaf)
            if (!std::isalnum(static_cast<unsigned char>(ch)) && ch != '-' && ch != '.') ch = '_';
        return protocolRoot / leaf;
    };
    std::map<std::filesystem::path, int> objectMarkers;

    // THE TESTS' RUN FILES (design 2026-11-16 §5.3): a working directory per
    // test program, `run/test-<name>/`, which the processes its split divides
    // it into share; prepared before the program's launch is composed, so a
    // launch described (`--no-run`) names a directory that holds them;
    // removed after the program passes, kept and named when it fails. Only a
    // package that states `[test] files` pays for the copies.
    std::vector<RunFile> testRunFiles;
    {
        auto entries = mcpp::build::test_run_files(ctx->manifest, ctx->tc.targetTriple);
        if (!entries) {
            mcpp::ui::error(entries.error());
            return 2;
        }
        for (auto const& e : *entries) {
            auto expanded = mcpp::build::expand_deploy_entry(ctx->projectRoot, e);
            if (!expanded) {
                mcpp::ui::error(std::format("[test] files: {}", expanded.error()));
                return 2;
            }
            for (auto const& x : *expanded) {
                const auto from = (ctx->projectRoot / x.from).lexically_normal();
                auto to = (x.to.empty() || x.to == ".") ? std::filesystem::path() : std::filesystem::path(x.to);
                to /= x.name.empty() ? from.filename() : std::filesystem::path(x.name);
                testRunFiles.push_back({from, to.generic_string()});
            }
        }
    }
    std::map<std::string, std::filesystem::path> testRunDirs;

    // An archive's tests are composed by its reader; they run as the plan's do.
    if (tb.archived) {
        runnable = *tb.archived;
        for (auto& r : runnable)
            if (r.protocol) r.protocolDir = protocol_dir(r.name);
    }
    for (auto& lu : ctx->plan.linkUnits) {
        if (tb.archived || !filter_match(lu)) continue;

        auto tTest = std::chrono::steady_clock::now();
        auto test_ms = [&tTest] {
            return std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - tTest).count();
        };

        // A test's line states work its build did: before its own drive (the
        // bulk pass failed, so this one compiles it and may print why it did
        // not), or once the bulk pass's log shows a step of its own.
        if (!bulkBuiltEverything) mcpp::ui::status("Compiling", std::format("{} (test)", lu.targetName));

        std::expected<mcpp::build::BuildResult, mcpp::build::BuildError> b{};
        if (!bulkBuiltEverything) {
            mcpp::build::BuildOptions bOpts;
            bOpts.report = mcpp::build::BuildOptions::Report::Caller;   // a test's own lines
            bOpts.ninjaTargets = {lu.output.generic_string()};
            bOpts.buildTimeoutSecs = static_cast<unsigned>(testOpts.buildTimeoutSecs);
            auto tBuild = std::chrono::steady_clock::now();
            b = backend->build(ctx->plan, bOpts);
            summary.buildMs += std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - tBuild).count();
        }
        if (!b) {
            if (!json) {
                // The test's own diagnostics, right under its FAIL line — a
                // reader fixes one test with one contiguous block of output.
                mcpp::ui::plain(std::format("{} ... FAIL ({}, {:.2f}s)",
                                            lu.targetName,
                                            b.error().timedOut
                                                ? std::format("build timeout after {}s",
                                                              testOpts.buildTimeoutSecs)
                                                : std::string{"compile"},
                                            static_cast<double>(test_ms()) / 1000.0));
                std::fflush(libc::stdout());
                if (!b.error().diagnosticOutput.empty()) {
                    std::fputs(b.error().diagnosticOutput.c_str(), libc::stderr());
                    if (b.error().diagnosticOutput.back() != '\n')
                        std::fputc('\n', libc::stderr());
                    std::fflush(libc::stderr());
                }
            }
            results.push_back({lu.targetName, TestResult::St::CompileFail, 0,
                               b.error().diagnosticOutput, {}, test_ms()});
            results.back().guide = guide_of(lu, lu.testProtocol);
            emit_json(results.back());
            continue;
        }

        auto exe = ctx->outputDir / lu.output;
        if (!bulkBuiltEverything) read_edges();
        bool builtHere = edgeMs.contains(lu.output.generic_string());
        long long buildMsOfTest = edgeMs[lu.output.generic_string()];
        if (lu.entryMain)
            if (auto o = objectOf.find(*lu.entryMain); o != objectOf.end()) {
                builtHere |= edgeMs.contains(o->second.generic_string());
                buildMsOfTest += edgeMs[o->second.generic_string()];
            }
        if (bulkBuiltEverything && builtHere) mcpp::ui::status("Compiling", std::format("{} (test)", lu.targetName));

        // Through the runner resolved once above, or bare. The runner's
        // program was located already; only the artifact changes per test.
        std::vector<std::string> argv;
        if (runnerTmpl.empty()) argv.push_back(exe.string());
        else                    argv = mcpp::freestanding::expand(runnerTmpl, exe);
        for (auto& a : passthrough) argv.push_back(a);
        argv.insert(argv.begin(), tb.runUnderPrefix.begin(), tb.runUnderPrefix.end());

        std::vector<std::pair<std::string, std::string>> childEnv;
        if (!runtimeEnvKey.empty() && !runtimeEnvValue.empty())
            childEnv.emplace_back(runtimeEnvKey, runtimeEnvValue);
        // ...and the subos's declared environment, same as `mcpp run` (#352).
        // A GL test that cannot find a driver fails the same way a GL program
        // does, so it must be told the same things.
        for (auto& kv : subosEnv) childEnv.push_back(kv);
        // ...and where the package's own programs are (L5): a workspace
        // member's, for a test of that member.
        for (auto& kv : tb.programEnv) childEnv.push_back(kv);
        if (auto mp = tb.memberProgramEnv.find(lu.memberOf); mp != tb.memberProgramEnv.end())
            for (auto& kv : mp->second) childEnv.push_back(kv);
        // Its working directory, when the package states run files.
        std::optional<PreparedRunDir> testDir;
        if (!testRunFiles.empty()) {
            std::string leaf(lu.targetName);
            for (auto& ch : leaf)
                if (!std::isalnum(static_cast<unsigned char>(ch)) && ch != '-' && ch != '.') ch = '_';
            auto prepared = prepare_run_dir(ctx->outputDir, "test-" + leaf, testRunFiles);
            if (!prepared) {
                if (invocationNotRunReason.empty()) invocationNotRunReason = prepared.error();
            } else {
                testDir = std::move(*prepared);
                testRunDirs[lu.targetName] = testDir->dir;
            }
        }
        // ...and, through a runner, the files the test carries with it, as
        // `mcpp run` hands them over (see `runtime_files_for`). Written here,
        // in the single-threaded pass, one list per test program.
        if (!runnerTmpl.empty() || !tb.runUnderPrefix.empty()) {
            std::vector<std::pair<std::string, std::filesystem::path>> carried;
            // The member's files: a plan selected to one member (`-p`) still
            // holds the member's link group, and its tests sit in the member's
            // own product directory with that group's deploy set.
            const std::string_view of = owner.empty() ? std::string_view(lu.memberOf) : owner;
            with_member(*ctx, of, [&] { carried = runtime_files_for(*ctx, exe, of); });
            const std::vector<std::pair<std::string, std::filesystem::path>> none;
            if (auto handoff = runner_handoff_env(*ctx, exe, carried, runnerChoice, {},
                                                  testDir ? testDir->files : none))
                for (auto& kv : *handoff) childEnv.push_back(std::move(kv));
            else if (invocationNotRunReason.empty())
                invocationNotRunReason = handoff.error();
        }

        // The child's PATH, as a build program's and a run's (mcpp#926).
        if (auto pathVal = child_path_of(*ctx, Child::Test); !pathVal.empty()) childEnv.emplace_back("PATH", pathVal);
        for (auto const& kv : ctx->statedEnvironmentVars) childEnv.push_back(kv);

        // Said once for the build, before any test runs: every test of one
        // build is executed the same way, so one script's missing interpreter
        // is every script's.
        if (runnerTmpl.empty() && tb.runUnderPrefix.empty() && !tb.interpreterNoted && !json
            && !print_launch_flag() && !testOpts.noRun && !tb.builtNotRunHere
            && invocationNotRunReason.empty()) {
            tb.interpreterNoted = true;
            note_missing_interpreter(*ctx, exe, childEnv);
        }

        runnable.push_back({lu.targetName, std::move(argv), std::move(childEnv),
                            buildMsOfTest, exe});
        // The protocol it implements: what its entry states, else the marker
        // its file carries (P2.3). A version this mcpp does not speak runs as
        // a program that implements none.
        auto& added = runnable.back();
        if (testDir) added.cwd = testDir->dir;
        const int version = test_protocol_of(*ctx, lu, objectMarkers);
        if (version == mcpp::build::test_protocol::kVersion) {
            added.protocol = version;
            added.protocolDir = protocol_dir(lu.targetName);
        }
        added.sources = sources_of(lu);
        added.guide = guide_of(lu, version);
        added.ownFiles = std::max<std::size_t>(lu.ownSources.size(), 1);
        added.partRoot = part_root(lu.ownSources);
    }
    // `mcpp test <name> --print-launch` (design 2026-10-30 part 2 §7.4): the one test the pattern
    // names, built, described as `mcpp run --print-launch` describes a program -- the `mcpp.launch`
    // envelope, composed here where the run composes it -- and not started. A debugger starts it.
    if (print_launch_flag()) {
        const auto asked = ts_select::text(testOpts.filters);
        if (runnable.size() != 1) {
            mcpp::ui::error(runnable.empty()
                ? std::format("--print-launch: no test that built is named '{}'", asked)
                : std::format("--print-launch describes one test, and '{}' names {}: name one", asked, runnable.size()));
            return 2;
        }
        const Runnable* chosen = &runnable.front();
        if (!invocationNotRunReason.empty()) {
            mcpp::ui::error(invocationNotRunReason);
            return 2;
        }
        ctx->buildLock.reset();
        mcpp::build::result::Launch launch{chosen->argv, chosen->env,
                                           std::filesystem::current_path().generic_string(),
                                           !tb.runUnderPrefix.empty() ? "run_under"
                                           : !runnerTmpl.empty() ? "runner" : ""};
        mcpp::wire::Envelope env{.kind = "mcpp.launch",
                                 .effects = {mcpp::wire::Effect::ReadProject,
                                             mcpp::wire::Effect::WriteProject}};
        env.data = mcpp::build::result::to_json(launch);
        env.data["program"] = chosen->program.generic_string();
        env.data["test"] = chosen->name;
        // The test protocol the program implements, or null (docs/08 "Cases"):
        // a debugger that starts it states the variables it wants.
        env.data["protocol"] = chosen->protocol ? nlohmann::json(chosen->protocol) : nlohmann::json(nullptr);
        env.data["configuration"] = launch_configuration(*ctx);
        emit_launch(env);
        return 0;
    }
    // EVERYTHING IS BUILT: THE BUILD DIRECTORY IS FREE (mcpp#915). What the
    // tests do from here -- list, run, report -- writes only this invocation's
    // protocol directory and the run store, so a build or another test of this
    // configuration need not wait for them. It was held until the run ended,
    // and an editor's second test, or a `mcpp build` beside a long test, waited
    // for the first to finish.
    ctx->buildLock.reset();
    // Pass 2: run them. Concurrently unless there is exactly one — see
    // `runJobs` for why the single-test case is deliberately different.
    //
    // UNDER `--no-run` THE LIST IS THE ANSWER. Everything that reaches
    // `runnable` compiled and linked; a test that did not is already a
    // `CompileFail` in `results` and keeps that status, so this path reports
    // what was built without also reporting anything about what it does.
    auto built_result = [&](const Runnable& r) {
        TestResult t{r.name, TestResult::St::Built, 0, {}, {}, 0, false, {}, r.buildMs};
        t.protocol = r.protocol;
        t.guide = r.guide;
        t.program = r.program.generic_string();
        t.sources = r.sources;
        // B5: the start a launcher repeats -- the argument vector through the
        // execution host or runner, the environment this command gives the
        // program, its directory. The protocol's variables are the launcher's
        // own (P2), as are the cases it selects.
        std::error_code ec;
        t.launch = mcpp::build::result::Launch{
            r.argv, r.env,
            (r.cwd.empty() ? std::filesystem::current_path(ec) : r.cwd).generic_string(),
            !tb.runUnderPrefix.empty() ? "run_under" : !runnerTmpl.empty() ? "runner" : ""};
        return t;
    };
    if (testOpts.noRun || tb.builtNotRunHere) {
        for (auto& r : runnable) {
            results.push_back(built_result(r));
            emit_json(results.back());
        }
    } else if (testOpts.listCases || !testOpts.cases.empty()) {
        // THE CASES (P3): each protocol program lists its cases without
        // running one. `--cases` reports the listings; `--case` runs, of each
        // program, the cases its patterns match (P4), and no program with
        // none or that implements no protocol.
        std::vector<Runnable> selected;
        int notSelected = 0;
        for (auto& r : runnable) {
            if (!r.protocol) {
                if (testOpts.listCases) {
                    results.push_back(built_result(r));
                    if (!json) mcpp::ui::plain(std::format("{}: one case, its exit status (no test protocol)", r.name));
                    emit_json(results.back());
                } else {
                    ++notSelected;
                }
                continue;
            }
            mcpp::run::Options listOpts;
            listOpts.env = r.env;
            listOpts.cwd = r.cwd.string();
            state_protocol(r, "list", listOpts);
            listOpts.streams = mcpp::run::Streams::merged;
            listOpts.total = std::chrono::milliseconds(static_cast<long long>(testOpts.timeoutSecs) * 1000);
            listOpts.report_spawn_failure = false;
            auto listed = mcpp::run::execute(r.argv, listOpts);
            auto report = mcpp::build::test_protocol::read_report(r.protocolDir / "list.ndjson", listed.exit_code);
            if (listed.exit_code == 0 && listed.spawn_error == 0 && !report.spoke) {
                // The marker without the protocol (a file of plain `main` beside a
                // framework's library): one case, as a program of no protocol.
                r.protocol = 0;
                if (testOpts.listCases) {
                    results.push_back(built_result(r));
                    if (!json) mcpp::ui::plain(std::format("{}: one case, its exit status (no test protocol)", r.name));
                    emit_json(results.back());
                } else {
                    ++notSelected;
                }
                continue;
            }
            if (listed.exit_code != 0 || listed.spawn_error != 0 || !report.done) {
                if (!json) mcpp::ui::plain(std::format("{} ... FAIL (listing its cases: exit {})", r.name, listed.exit_code));
                if (!json && !listed.output.empty()) mcpp::ui::plain(listed.output);
                results.push_back({r.name, TestResult::St::RunFail, listed.exit_code, {}, listed.output, 0, listed.timed_out,
                                   {}, r.buildMs});
                results.back().protocol = r.protocol;
                emit_json(results.back());
                continue;
            }
            if (testOpts.listCases) {
                results.push_back(built_result(r));
                // THE PARTS A RUN DIVIDES IT INTO (feature `test-parts`): under
                // `[test] split = "file"` a program of several files with cases
                // in several of them runs as one process per file, each named
                // `<program>/<file stem>` as the run's records name it.
                const auto split = test_split(*ctx, testOpts);
                if ((split == "file" || split == "auto") && r.ownFiles >= 2) {
                    std::set<std::string> files;
                    for (const auto& c : report.listed)
                        if (!c.file.empty()) files.insert(c.file);
                    if (files.size() >= 2)
                        for (const auto& f : files)
                            results.back().parts.emplace_back(
                                std::format("{}/{}", r.name, part_label(r.partRoot, f)), f);
                }
                if (!json) {
                    mcpp::ui::plain(std::format("{}: {} case{}", r.name, report.listed.size(),
                                                report.listed.size() == 1 ? "" : "s"));
                    for (const auto& c : report.listed)
                        mcpp::ui::plain(std::format("    {}  {}:{}", c.id, c.file, c.line));
                }
                results.back().report = std::move(report);
                emit_json(results.back());
                continue;
            }
            std::string lines;
            // The cases a run of the store measured under this program: what a glob under a
            // listed case names (P4.3).
            std::map<std::string, double> selectedSecs;   // listed case -> its declared time
            std::vector<std::string> declared;
            {
                const auto prefix = mcpp::build::test_schedule::case_key(r.name, "");
                for (auto it = history.cases.lower_bound(prefix);
                     it != history.cases.end() && it->first.starts_with(prefix); ++it)
                    declared.push_back(it->first.substr(prefix.size()));
            }
            for (const auto& id : mcpp::build::test_protocol::selection(report.listed, testOpts.cases,
                                                                         declared, report.selectsWithin)) {
                lines += id + "\n";
                // A selected case that holds the machine (P7.1) runs the program alone.
                for (const auto& c : report.listed)
                    if (c.id == id && std::ranges::find(c.resources, "machine") != c.resources.end()) r.alone = true;
                // THE TIME LIMIT IS THE ONE ITS SCOPE STATES (SPEC-017 O5, design 2026-11-20 §5.8): a
                // case selected under a listed case runs within that case's `timeout`, as the whole
                // case does; `--case 'sets/*'` ran within the run's 300 s (mcpp#976).
                const std::string_view bare = id.starts_with('?') ? std::string_view(id).substr(1) : std::string_view(id);
                for (const auto& c : report.listed)
                    if (c.timeout > 0 && (bare == c.id || (bare.size() > c.id.size() && bare.starts_with(c.id)
                                                           && bare[c.id.size()] == '/')))
                        selectedSecs.emplace(c.id, c.timeout);
            }
            for (const auto& [_, secs] : selectedSecs) r.declaredSecs += secs;
            selectedSecs.clear();
            for (const auto& c : report.listed) {
                if (c.timeout > 0) r.caseSecs[c.id] = c.timeout;
                if (!c.uses.empty()) r.caseUses[c.id] = c.uses;
            }
            r.serves = report.fixtures;
            if (lines.empty()) { ++notSelected; continue; }
            r.select = r.protocolDir / "select.txt";
            std::ofstream(*r.select, std::ios::binary) << lines;
            selected.push_back(std::move(r));
        }
        if (!json && notSelected && !testOpts.listCases)
            mcpp::ui::info("note", std::format(
                "--case: {} test program{} with no matching case, or implementing no test protocol, did not run",
                notSelected, notSelected == 1 ? "" : "s"));
        if (!testOpts.listCases) run_tests_now(selected);
    } else {
        // THE FULL REASON, ONCE (SPEC-013 §18, criterion 7). It carries the key
        // that changes it (`run_under`); it was recorded silently and the
        // summary printed its first line alone, so the hint never reached a
        // person (measured on 2026.10.28.1). `mcpp run` prints the same text.
        if (!json && !invocationNotRunReason.empty() && !runnable.empty()
            && !std::exchange(tb.invocationReasonPrinted, true))
            mcpp::diag::warning("build", invocationNotRunReason);
        // A PROGRAM OF SEVERAL FILES RUNS AS SEVERAL PROCESSES (design
        // 2026-11-09 §17.3): one per file of its cases, each selecting them
        // (P4), scheduled across the workers as the programs are -- the
        // parallelism and the isolation of a program per file, with one link.
        // `[test] split = "case"` gives each case its own process; "none" runs
        // the program once; "auto" divides by file, and a part the store
        // measured longer than its share of the run into groups of its cases.
        const auto split = test_split(*ctx, testOpts);
        const bool measured = split == "auto" && !history.empty();
        if (invocationNotRunReason.empty()) {
            const auto divides = [&](const Runnable& r) {
                if (split == "none") return false;
                return split == "case" || r.ownFiles >= 2 || measured;
            };
            // A program the run does not divide is listed only for its
            // resources; behind a runner (an emulator, a board) that start is
            // the runner's, and the program runs whole, as it did before.
            const auto listed_here = [&](const Runnable& r) {
                const bool direct = !r.argv.empty() && std::filesystem::path(r.argv.front()) == r.program;
                return r.protocol && (divides(r) || direct);
            };
            // The listings, each a process start, run on the run's workers.
            std::vector<std::optional<mcpp::build::test_protocol::Report>> listings(runnable.size());
            {
                std::atomic<std::size_t> nextListing{0};
                auto lister = [&] {
                    for (std::size_t i; (i = nextListing.fetch_add(1)) < runnable.size();) {
                        const auto& r = runnable[i];
                        if (!listed_here(r)) continue;
                        mcpp::run::Options listOpts;
                        listOpts.env = r.env;
                        listOpts.cwd = r.cwd.string();
                        state_protocol(r, "list", listOpts);
                        listOpts.streams = mcpp::run::Streams::merged;
                        listOpts.total = std::chrono::milliseconds(static_cast<long long>(testOpts.timeoutSecs) * 1000);
                        listOpts.report_spawn_failure = false;
                        auto listed = mcpp::run::execute(r.argv, listOpts);
                        auto report = mcpp::build::test_protocol::read_report(r.protocolDir / "list.ndjson", listed.exit_code);
                        if (listed.exit_code == 0 && report.done && !report.listed.empty()) listings[i] = std::move(report);
                    }
                };
                std::vector<std::jthread> listers;
                const int listJobs = exclusiveDevice ? 1 : std::min<int>(runJobs, static_cast<int>(runnable.size()));
                for (int w = 1; w < listJobs; ++w) listers.emplace_back(lister);
                lister();
            }
            // THE SHARE OF A PART (`split = "auto"`): the run's measured work
            // over its workers, and over the shards when the run is one of
            // several. A part longer than it is divided into groups of cases.
            namespace ts = mcpp::build::test_schedule;
            double share = 0;
            if (measured) {
                double total = 0;
                for (std::size_t at = 0; at < runnable.size(); ++at) {
                    if (!listings[at]) { total += ts::estimate(history, runnable[at].name, {}); continue; }
                    std::vector<std::string> ids;
                    for (auto const& c : listings[at]->listed) ids.push_back(c.id);
                    total += ts::estimate(history, runnable[at].name, ids);
                }
                share = total / (runJobs * (testOpts.shard ? testOpts.shard->second : 1));
            }
            std::vector<Runnable> expanded;
            for (std::size_t at = 0; at < runnable.size(); ++at) {
                auto& r = runnable[at];
                const bool divide = divides(r);
                if (!listings[at]) {
                    expanded.push_back(std::move(r));   // not listed, or its run reports what is wrong
                    continue;
                }
                const auto& report = *listings[at];
                for (const auto& c : report.listed) {
                    if (c.timeout > 0) r.caseSecs[c.id] = c.timeout;
                    if (!c.uses.empty()) r.caseUses[c.id] = c.uses;
                }
                r.serves = report.fixtures;
                // THE MACHINE, HELD ALONE (P7.1). A case that holds `machine`
                // states a property that holds only while nothing beside it
                // changes the machine (the shared home, its caches, the default
                // toolchain). The cases of a process run one after another, so
                // the property is the run's to keep across processes: the cases
                // that hold it are a part of their own, run with no other test
                // beside it, and the rest of their file runs as before; a file
                // of both kinds names that part `<part> (machine)`. Measured on
                // the e2e cases in one `mcpp test`: 234 and 1039 failed beside
                // the other programs, and passed alone.
                const auto holds_machine = [](const mcpp::build::test_protocol::Case& c) {
                    return std::ranges::find(c.resources, "machine") != c.resources.end();
                };
                // A program the run does not divide runs once, alone when one
                // of its cases holds the machine.
                // What the cases of `ids` (all, when none named) state they may run.
                const auto declared = [&](const std::vector<std::string>* ids) {
                    double s = 0;
                    for (auto const& c : report.listed)
                        if (!ids || std::ranges::find(*ids, c.id) != ids->end()) s += c.timeout;
                    return s;
                };
                if (!divide) {
                    r.alone = std::ranges::any_of(report.listed, holds_machine);
                    r.declaredSecs = declared(nullptr);
                    expanded.push_back(std::move(r));
                    continue;
                }
                std::map<std::pair<std::string, bool>, std::vector<std::string>> groups;
                for (auto const& c : report.listed) {
                    const auto key = split == "case" ? c.id : (c.file.empty() ? std::string("-") : c.file);
                    groups[{key, holds_machine(c)}].push_back(c.id);
                }
                // A group the store measured longer than its share, as groups
                // `(i/k)` of its cases of about equal measured duration.
                struct Part { std::string where; bool machine; std::vector<std::string> ids; std::size_t index = 0, of = 1;
                              std::string within; };
                std::vector<Part> parts;
                // A CASE LONGER THAN ITS SHARE, DIVIDED BY THE CASES IT DECLARES
                // (P3.4, P4.3). A list names only the cases a program declares
                // at its top; the store names the cases they declared when they
                // ran. Each part but the last selects the measured cases it was
                // given where they are still declared (`?`); the last selects
                // the case without them (`!`), so a case no run measured runs
                // once, in it. Only a program whose selection understands both
                // (mtest 0.9.0) is divided so, and a case only while the runs
                // measured its division shorter than the case whole
                // (`division_pays`): its cases may share what the first fills.
                // One that would not end within the time it states always is.
                if (measured && share > 0 && report.selectsWithin) {
                    for (auto& [key, ids] : groups) {
                        std::vector<std::string> rest;
                        for (auto& id : ids) {
                            const auto inner = ts::measured_within(history, r.name, id);
                            const std::vector<std::string> one{id};
                            std::size_t k = 1;
                            const auto stated = r.caseSecs.find(id);
                            const double limit = stated == r.caseSecs.end() ? 0 : stated->second * 1000;
                            if (inner.size() >= 2 && ts::division_pays(history, r.name, id, limit))
                                k = std::min<std::size_t>(inner.size(), static_cast<std::size_t>(
                                        std::ceil(ts::estimate(history, r.name, one) / share)));
                            if (k <= 1) { rest.push_back(id); continue; }
                            auto chunks = ts::divide(history, r.name, inner, k);
                            std::vector<std::string> last{id};
                            for (std::size_t i = 0; i + 1 < chunks.size(); ++i) {
                                std::vector<std::string> given;
                                for (auto const& c : chunks[i]) {
                                    last.push_back("!" + c);
                                    given.push_back("?" + c);
                                }
                                parts.push_back({key.first, key.second, std::move(given), i + 1, chunks.size(), id});
                            }
                            parts.push_back({key.first, key.second, std::move(last), chunks.size(), chunks.size(), id});
                        }
                        ids = std::move(rest);
                    }
                    std::erase_if(groups, [](auto const& g) { return g.second.empty(); });
                }
                for (auto& [key, ids] : groups) {
                    std::size_t k = 1;
                    if (measured && share > 0 && ids.size() > 1)
                        k = std::min<std::size_t>(ids.size(), static_cast<std::size_t>(
                                                                  std::ceil(ts::estimate(history, r.name, ids) / share)));
                    if (k <= 1) { parts.push_back({key.first, key.second, std::move(ids)}); continue; }
                    auto chunks = ts::divide(history, r.name, ids, k);
                    for (std::size_t i = 0; i < chunks.size(); ++i)
                        parts.push_back({key.first, key.second, std::move(chunks[i]), i + 1, chunks.size()});
                }
                if (parts.size() < 2) {
                    r.alone = parts.front().machine;
                    r.declaredSecs = declared(nullptr);
                    expanded.push_back(std::move(r));
                    continue;
                }
                // The largest first; the run orders them again by measured duration.
                std::ranges::stable_sort(parts, std::greater{}, [](auto const& p) { return p.ids.size(); });
                std::size_t n = 0;
                // A pattern that named a part, not its program, keeps that part.
                const bool whole = ts_select::selects(testOpts.filters, r.name);
                for (auto& [where, machine, ids, index, of, within] : parts) {
                    Runnable part = r;
                    const auto label = split == "case" ? where : part_label(r.partRoot, where);
                    part.name = std::format("{}/{}", r.name, label);
                    // A part of a divided case is named by it as well.
                    if (!within.empty()) part.name += std::format(" [{}]", within);
                    // Named apart only when its file has cases of both kinds.
                    if (machine && groups.contains({where, false})) part.name += " (machine)";
                    if (of > 1) part.name += std::format(" ({}/{})", index, of);
                    part.partOf = r.name;
                    part.divides = within;
                    part.alone = machine;
                    {
                        // A part of a divided case may run as long as the case states.
                        const std::vector<std::string> whose{within};
                        part.declaredSecs = declared(within.empty() ? &ids : &whose);
                    }
                    if (ts_select::left_out(testOpts.filters, part.name) || (!whole && !ts_select::selects(testOpts.filters, part.name))) continue;
                    part.protocolDir = r.protocolDir / "split" / std::to_string(n++);
                    std::error_code ec;
                    std::filesystem::create_directories(part.protocolDir, ec);
                    std::string lines;
                    for (auto const& id : ids) lines += id + "\n";
                    part.select = part.protocolDir / "select.txt";
                    std::ofstream(*part.select, std::ios::binary) << lines;
                    expanded.push_back(std::move(part));
                }
            }
            runnable = std::move(expanded);
        }
        run_tests_now(runnable);
    }
    // Nothing ran: the caller builds the other shards' programs and asks again.
    if (tb.shardWhole) return 0;
    // The run, kept in the mtest store's form (`[test] store`): one that ran a
    // program, and not a listing.
    if (const auto& st = ctx->manifest.testStore; st != "none" && !testOpts.listCases
        && std::ranges::any_of(results, [](const TestResult& r) { return r.status != TestResult::St::Built; }))
        write_mtest_store(storeDir, results, fixtureRuns,
                          testStartedWall,
                          std::chrono::duration_cast<std::chrono::milliseconds>(
                              std::chrono::steady_clock::now() - tLoop).count(),
                          runJobs, ts_select::text(testOpts.filters),
                          testOpts.shard ? std::format("{}/{}", testOpts.shard->first, testOpts.shard->second)
                                         : std::string{});
    summary.elapsedMs = carriedMs + std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - tLoop).count();

    // 7. Summary.
    int passed = 0;
    int failed = 0;
    int notRun = 0;
    std::string notRunReason;
    std::vector<std::string> failures;
    int built = 0;
    for (auto& r : results) {
        if (r.status == TestResult::St::Pass) ++passed;
        else if (r.status == TestResult::St::Built) ++built;
        else if (r.status == TestResult::St::NotRun) {
            ++notRun;
            if (notRunReason.empty()) notRunReason = r.reason;
        }
        else { ++failed; failures.push_back(r.name); }
    }
    // A passed program's working directory goes; a failed one's stays, for the
    // reader to look into, and is named (design 2026-11-16 §5.3). A launch only
    // described (`--no-run`) keeps every directory for the program it names.
    if (!testOpts.noRun)
        for (auto const& [name, dir] : testRunDirs) {
            const bool failedHere = std::ranges::any_of(failures, [&](std::string const& f) {
                return f == name || f.starts_with(name + "/");
            });
            std::error_code rmEc;
            if (!failedHere) std::filesystem::remove_all(dir, rmEc);
            else if (!json) mcpp::ui::info("Kept", std::format("the working directory of {}: {}", name, dir.generic_string()));
        }

    summary.passed = passed;
    summary.failed = failed;
    summary.notRun = notRun;
    summary.notRunReason = notRunReason;
    summary.built  = built;

    // Each segment rather than one merged number: on a member whose tests are
    // cheap but whose link is not, those are orders of magnitude apart, and
    // only the split says which one to go look at. The segments add up to the
    // total (mcpp#927, §18 P2): planning is what the others leave, as
    // `Finished` reads its `plan`; the programs appear when there were any.
    auto secs = [](long long ms) { return static_cast<double>(ms) / 1000.0; };
    const long long planMs = std::max(0LL, summary.elapsedMs - summary.programsMs
                                               - summary.buildMs - summary.runMs);
    auto timing = std::format("{:.2f}s (plan {:.2f}s{} · build {:.2f}s · run {:.2f}s)",
                              secs(summary.elapsedMs), secs(planMs),
                              summary.programsMs >= 5
                                  ? std::format(" · programs {:.2f}s", secs(summary.programsMs))
                                  : std::string{},
                              secs(summary.buildMs), secs(summary.runMs));

    // 1 keeps meaning "a test ran and failed". 2 is "could not establish the
    // answer": the code the freestanding no-runner path already returns for
    // the same situation, and never 0 — a green exit with N tests not run is
    // the reading this repository has recorded as its most frequent false
    // pass (#544, D2).
    const int rc = failed ? 1 : (notRun ? 2 : 0);

    if (json) {
        // `build_group` names the configuration group whose one build this
        // member's tests waited for, when it was planned with others; its
        // `build_ms` is then the group's (docs/50 §8).
        const auto group = summary.buildGroup >= 0
            ? std::format(",\"build_group\":{}", summary.buildGroup) : std::string{};
        std::println("{{\"summary\":{{\"member\":\"{}\",\"passed\":{},\"failed\":{},"
                     "\"not_run\":{},\"not_run_reason\":\"{}\","
                     "\"built\":{},"
                     "\"elapsed_ms\":{},\"build_ms\":{},\"run_ms\":{}{}}}}}",
                     mcpp::libs::json_fields::escaped(memberName), passed, failed,
                     notRun, mcpp::libs::json_fields::escaped(notRunReason), built,
                     summary.elapsedMs, summary.buildMs, summary.runMs, group);
        std::fflush(libc::stdout());
        return rc;
    }

    // The count is in the summary line at the same weight as failures, with
    // its reason: a quiet skip is read as a pass. First line of the reason
    // only — the full text was printed once, before the tests it left not run.
    auto counts = std::format("{} passed; {} failed", passed, failed);
    if (built) counts += std::format("; {} built, not run", built);
    if (notRun) {
        auto firstLine = notRunReason.substr(0, notRunReason.find('\n'));
        counts += std::format("; {} not run ({})", notRun, firstLine);
    }

    // THE CASES, BESIDE THE PROGRAMS THE COUNT ABOVE IS OF. A case that
    // declared cases (a suite run as a case) is told by them, not counted.
    int casesPassed = 0, casesFailed = 0, casesSkipped = 0;
    for (auto& r : results)
        for (const auto& c : r.report.cases) {
            if (declares_cases(r.report, c.id)) continue;
            if (c.status == "pass" || c.status == "xfail") ++casesPassed;
            else if (c.status == "fail" || c.status == "xpass") ++casesFailed;
            else if (c.status == "skip") ++casesSkipped;
        }
    const auto caseLine = casesPassed + casesFailed + casesSkipped == 0 ? std::string{}
        : std::format("cases: {} passed, {} failed, {} skipped (in {} program{})",
                      casesPassed, casesFailed, casesSkipped, passed + failed + notRun + built,
                      passed + failed + notRun + built == 1 ? "" : "s");

    std::println("");
    if (rc == 0) {
        mcpp::ui::result("test result",
            std::format("ok. {}; finished in {}", counts, timing));
        if (!caseLine.empty()) mcpp::ui::sentence(caseLine, 13);
        return 0;
    }
    mcpp::ui::error(std::format(
        "test result: {}. {}; finished in {}",
        failed ? "FAILED" : "NOT RUN", counts, timing));
    if (!caseLine.empty()) mcpp::ui::sentence(caseLine, 7);
    if (failed) {
        // EACH FAILED PROGRAM, AND UNDER IT THE CASES THAT FAILED WITH THE
        // PLACE OF THEIR FIRST FAILURE: an index of what is shown in full
        // under the program's own line above.
        auto shown = [&](const std::string& file) {
            std::error_code ec;
            const std::filesystem::path p(file);
            auto rel = std::filesystem::proximate(p, ctx->projectRoot, ec);
            return !p.is_absolute() || ec || rel.empty() || *rel.begin() == ".."
                ? file : rel.generic_string();
        };
        std::println("");
        std::println("failures:");
        for (auto& r : results) {
            if (r.status != TestResult::St::RunFail && r.status != TestResult::St::CompileFail)
                continue;
            std::println("    {}", r.name);
            for (const auto& c : r.report.cases) {
                if ((c.status != "fail" && c.status != "xpass") || declares_cases(r.report, c.id)) continue;
                if (c.failures.empty())
                    std::println("        {}  {}", c.id, c.status == "xpass" ? "passed, expected to fail"
                                 : c.reason.empty() ? std::string("failed") : c.reason);
                else
                    std::println("        {}  {}:{}{}", c.id, shown(c.failures.front().file),
                                 c.failures.front().line,
                                 c.failures.size() > 1 ? std::format(" (+{} more)", c.failures.size() - 1)
                                                       : std::string{});
            }
            for (const auto& id : r.report.missing)
                std::println("        {}  the program has no such case", id);
        }
        // (Each compile failure's diagnostics already printed inline under its
        // FAIL line in Phase B — the summary stays a compact name list.)
        print_unprovided_test_imports(ctx->plan, failures);
        // Where to read how these tests are written (docs/08).
        if (!ctx->plan.testFrameworks.empty()) {
            std::string names;
            for (auto const& f : ctx->plan.testFrameworks)
                names += std::format("{}{} {}", names.empty() ? "" : ", ", f.package, f.version);
            std::println("");
            mcpp::ui::sentence(std::format("how these tests are written: mcpp test --guide ({})", names));
        }
    }
    return rc;
}

// ─── the test archive (SPEC-015 §4) ─────────────────────────────────────────

// The variable a test finds the package's program `name` in: MCPP_BIN_ and the
// name, upper-cased, every other character `_` (docs/08; mtest e2e::program).
std::string program_env_key(std::string_view name) {
    std::string key = "MCPP_BIN_";
    for (char c : name)
        key += (c >= 'a' && c <= 'z') ? char(c - 'a' + 'A')
             : ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) ? c : '_';
    return key;
}

// `--no-programs`: each of the package's programs, planned and not built, is
// the one the environment's MCPP_BIN_<NAME> names -- at the run of an archive
// written so, or at this run. One the environment does not name is refused,
// before a test could take another program of that name from PATH.
std::optional<std::string>
programs_from_environment(std::vector<std::pair<std::string, std::string>>& programEnv) {
    for (auto& [key, path] : programEnv) {
        if (!path.empty()) continue;
        auto v = mcpp::invocation::get(key);
        if (!v || v->empty())
            return std::format("the package's program {} is not built here (--no-programs): "
                               "name it in the environment, {}=<path>", key, key);
        std::error_code ec;
        path = std::filesystem::absolute(*v, ec).lexically_normal().string();
    }
    return std::nullopt;
}

// One leg's built tests, for the archive. A program of `programEnv` with no
// path was planned and not built (`--no-programs`): the run names it.
struct ArchiveLeg {
    std::string                                             triple;
    BuildContext*                                           ctx = nullptr;
    const std::vector<std::pair<std::string, std::string>>* programEnv = nullptr;
};

// THE TESTS OF THE LEGS, WRITTEN AS ONE ARCHIVE (`mcpp test --no-run
// --archive`). Every test program that built, with the files it loads from its
// own directory -- the runtime files `mcpp run` hands a runner -- beside it, and
// the package's programs a test finds as MCPP_BIN_<NAME>. The directory the
// tests run in is the one this command was run in, relative to the project.
int write_test_archive(const TestOptions& o, std::span<const ArchiveLeg> legs) {
    namespace ta = mcpp::build::test_archive;
    namespace fs = std::filesystem;
    if (legs.empty()) return 0;
    auto const& first = *legs.front().ctx;
    ta::Manifest m;
    m.package = first.manifest.package.name;
    std::error_code ec;
    auto cwd = fs::current_path(ec).lexically_normal();
    auto rel = cwd.lexically_relative(first.projectRoot.lexically_normal());
    if (!rel.empty() && *rel.begin() != ".." && rel != ".") m.cwd = rel.generic_string();
    std::vector<ta::Copy> copies;
    std::map<fs::path, int> objectMarkers;
    std::size_t count = 0;
    for (auto const& l : legs) {
        ta::Leg leg;
        leg.triple = l.triple;
        for (auto const& lu : l.ctx->plan.linkUnits) {
            if (lu.kind != LinkUnit::TestBinary) continue;
            if (!test_matches(lu, o.filters)) continue;
            const auto exe = l.ctx->outputDir / lu.output;
            if (!fs::is_regular_file(exe, ec)) continue;
            ta::Test t{lu.targetName, ta::test_dest(l.triple, lu.targetName, exe.filename().string()), {},
                       test_protocol_of(*l.ctx, lu, objectMarkers),
                       static_cast<int>(std::max<std::size_t>(lu.ownSources.size(), 1)),
                       part_root(lu.ownSources).generic_string()};
            copies.push_back({exe, t.program});
            // The files of the test's member, placed in its product directory.
            std::vector<std::pair<std::string, fs::path>> carried;
            with_member(*l.ctx, lu.memberOf, [&] { carried = runtime_files_for(*l.ctx, exe, lu.memberOf); });
            std::set<std::string> placed;
            for (auto const& [dest, source] : carried) {
                // A file the program reads above its own directory goes beside
                // it under its own name, as a shared library must: the archive
                // keeps one directory per test. A second file of that name (two
                // packages' `licenses/<package>/LICENSE.txt`) keeps its path less
                // the steps up, below the test's directory. A name is the same
                // as the archive's reader compares it, case aside: mwrap's
                // notices hold `LICENSE.txt` (imgui) and `LICENSE.TXT`
                // (freetype), and the archive refused itself as holding one twice.
                const bool above = dest.starts_with("../");
                std::string where = above ? fs::path(dest).filename().generic_string() : dest;
                if (above && placed.contains(mcpp::pack::distribution::member_key(where))) {
                    std::string_view below = dest;
                    while (below.starts_with("../")) below.remove_prefix(3);
                    where = std::string(below);
                }
                placed.insert(mcpp::pack::distribution::member_key(where));
                t.files.push_back(ta::test_dest(l.triple, lu.targetName, where));
                copies.push_back({source, t.files.back()});
            }
            leg.tests.push_back(std::move(t));
            ++count;
        }
        if (l.programEnv)
            for (auto const& [env, path] : *l.programEnv) {
                if (path.empty()) { leg.named.push_back(env); continue; }
                auto dest = ta::program_dest(l.triple, fs::path(path).filename().string());
                copies.push_back({path, dest});
                leg.programs.emplace_back(env, dest);
            }
        m.legs.push_back(std::move(leg));
    }
    const auto archive = fs::absolute(o.archive, ec).lexically_normal();
    const auto stage = first.projectRoot / "target" / ".test-archive" / "stage";
    if (auto w = ta::write(m, copies, stage, archive); !w) {
        mcpp::ui::error(std::format("--archive {}: {}", o.archive.string(), w.error()));
        return 1;
    }
    fs::remove_all(stage, ec);
    mcpp::ui::info("Archived", std::format("{} test(s) of {} leg(s) -> {}", count, legs.size(),
                                           archive.generic_string()));
    return 0;
}

// THE TESTS OF AN ARCHIVE, RUN HERE (`mcpp test --archive`). Nothing is built:
// each leg's configuration is prepared to find how this machine starts its
// programs (the runner, the execution host) by the rule `mcpp test` uses, and
// the tests of a leg this machine does not reach are reported not run, with the
// reason. They run in the directory the archive names, inside this checkout of
// the project. No test run on any leg is a failure.
export int run_test_archive(std::span<const std::string> passthrough, BuildOverrides base,
                            TestOptions testOpts) {
    namespace ta = mcpp::build::test_archive;
    namespace fs = std::filesystem;
    const bool json = testOpts.format == TestMessageFormat::Json;
    if (json) mcpp::ui::set_quiet(true);
    auto root = mcpp::project::find_manifest_root(fs::current_path());
    if (!root) {
        mcpp::ui::error("mcpp test --archive runs in a checkout of the project the archive was built from: "
                        "no mcpp.toml found in the current directory or any parent");
        return 2;
    }
    std::error_code ec;
    const auto into = *root / "target" / ".test-archive" / "run";
    auto opened = ta::open(fs::absolute(testOpts.archive, ec), into);
    if (!opened) { mcpp::ui::error(std::format("--archive {}: {}", testOpts.archive.string(), opened.error())); return 2; }
    settle_patterns(testOpts, opened->manifest.legs | std::views::transform([](auto const& l) -> auto const& { return l.tests; })
                                                    | std::views::join);
    const auto cwd = opened->manifest.cwd.empty() ? *root : *root / opened->manifest.cwd;
    // THE PROGRAMS THE RUN NAMES: an archive written with `--no-programs`
    // carries none of the package's programs.
    int passed = 0, failed = 0, notRun = 0, notReached = 0;
    std::vector<std::string> reasons;
    for (auto const& leg : opened->manifest.legs) {
        if (json) std::println("{{\"leg\":{{\"triple\":\"{}\"}}}}", mcpp::libs::json_fields::escaped(leg.triple));
        else mcpp::ui::info("Testing", std::format("on {} (from {})", leg.triple, testOpts.archive.string()));
        auto ctx = prepare_configuration(leg.triple, PrepareIntent::RunBuilt);
        if (!ctx) {
            reasons.push_back(std::format("{}: {}", leg.triple, ctx.error().substr(0, ctx.error().find('\n'))));
            notRun += static_cast<int>(leg.tests.size());
            mcpp::ui::error(std::format("the {} leg: {}", leg.triple, ctx.error()));
            continue;
        }
        TestBuild tb;
        tb.ctx.emplace(std::move(*ctx));
        auto o = testOpts;
        o.unreachableIsBuilt = true;
        test_resolve_runner(tb, o, json);
        // A leg this machine does not reach is another machine's to run, as
        // `mcpp test` reports a leg it does not reach built and not run; a
        // runner that is missing is an answer not established (exit 2).
        if (tb.runnerFatal || tb.builtNotRunHere || !tb.invocationNotRunReason.empty()) {
            const auto why = tb.builtNotRunHere ? std::format("not reached on this {} machine",
                                                              mcpp::toolchain::platform::host_arch)
                                                : tb.invocationNotRunReason;
            reasons.push_back(std::format("{}: {}", leg.triple, why.substr(0, why.find('\n'))));
            (tb.builtNotRunHere ? notReached : notRun) += static_cast<int>(leg.tests.size());
            if (!json) mcpp::diag::note("build", std::format("the tests of {} are not run here: {}", leg.triple, why));
            continue;
        }
        std::vector<std::pair<std::string, std::string>> legEnv;
        for (auto const& [env, path] : leg.programs)
            legEnv.emplace_back(env, (opened->root / path).lexically_normal().string());
        // THE PROGRAMS THE LEG NAMES, from this run's environment, asked for
        // once the leg is known to run here: a leg another machine runs needs
        // none of them. One the environment does not name is refused before
        // any of the leg's tests run.
        if (!leg.named.empty()) {
            std::vector<std::pair<std::string, std::string>> named;
            for (auto const& env : leg.named) named.emplace_back(env, "");
            if (auto why = programs_from_environment(named)) {
                mcpp::ui::error(std::format("--archive {}: the {} leg: {}", testOpts.archive.string(),
                                            leg.triple, *why));
                return 2;
            }
            legEnv.insert(legEnv.end(), named.begin(), named.end());
        }
        // THE LEG'S TESTS, RUN AS A BUILD'S ARE: through the runner, the
        // protocol each implements, a process per file of its cases, the
        // workers, the store (SPEC-015 §4; docs/08).
        std::vector<TestRunnable> runs;
        for (auto const& t : leg.tests) {
            // As a build's run selects: the program, or a part of it (`e2e/openkal/trees`), whose
            // parts the run divides and selects after listing; an archive does not carry the
            // files a part is named by (design 2026-11-20 §5.14).
            const bool names_part = std::ranges::any_of(testOpts.filters, [&](const std::string& f) {
                return !ts_select::excludes(f) && f.starts_with(t.name + "/");
            });
            if (ts_select::left_out(testOpts.filters, t.name) || (!names_part && !ts_select::selects(testOpts.filters, t.name))) continue;
            TestRunnable r;
            r.name = t.name;
            r.program = (opened->root / t.program).lexically_normal();
            if (tb.runnerTmpl.empty()) r.argv.push_back(r.program.string());
            else                       r.argv = mcpp::freestanding::expand(tb.runnerTmpl, r.program);
            for (auto const& a : passthrough) r.argv.push_back(a);
            r.argv.insert(r.argv.begin(), tb.runUnderPrefix.begin(), tb.runUnderPrefix.end());
            r.env = legEnv;
            // The files beside the program are its own: the loader searches its
            // directory, and a runner reads the list it is handed. macOS names
            // no such variable (its programs keep their rpaths); an entry of an
            // empty name is refused by the system, and every program of a macOS
            // leg was "invalid argument" (e2e 989).
            std::array<fs::path, 1> dir{r.program.parent_path()};
            if (const auto key = mcpp::runtime::launch_env::runtime_library_path_key(); !key.empty())
                r.env.emplace_back(key, mcpp::runtime::launch_env::prepend_path_list(key, dir));
            // ...and, through a runner, what a build's test run hands one
            // (runner_handoff_env): the files the program carries, each named
            // by its place beside the program, as the archive keeps it. The
            // records are written in the archive's run directory, beside the
            // programs they describe, not among the checkout's build outputs.
            if (!tb.runnerTmpl.empty() || !tb.runUnderPrefix.empty()) {
                std::vector<std::pair<std::string, fs::path>> carried;
                for (auto const& f : t.files) {
                    const auto source = (opened->root / f).lexically_normal();
                    carried.emplace_back(source.lexically_relative(r.program.parent_path()).generic_string(), source);
                }
                auto handoff = runner_handoff_env(*tb.ctx, r.program, carried, tb.runnerChoice, opened->root);
                if (!handoff) {
                    reasons.push_back(std::format("{}: {}", t.name, handoff.error()));
                    ++notRun;
                    continue;
                }
                for (auto& kv : *handoff) r.env.push_back(std::move(kv));
            }
            r.protocol = t.protocol == mcpp::build::test_protocol::kVersion ? t.protocol : 0;
            r.ownFiles = static_cast<std::size_t>(std::max(t.ownFiles, 1));
            r.partRoot = t.partRoot;
            r.cwd = cwd;
            runs.push_back(std::move(r));
        }
        if (runs.empty()) continue;
        tb.archived = std::move(runs);
        TestRunSummary s;
        test_run_member(tb, o, passthrough, json, opened->manifest.package, {}, 0, s);
        passed += s.passed;
        failed += s.failed;
        notRun += s.notRun;
        if (s.notRun && !s.notRunReason.empty())
            reasons.push_back(std::format("{}: {}", leg.triple, s.notRunReason.substr(0, s.notRunReason.find('\n'))));
    }
    if (json) {
        std::println("{{\"archive_summary\":{{\"passed\":{},\"failed\":{},\"not_run\":{},"
                     "\"not_reached\":{}}}}}", passed, failed, notRun, notReached);
        std::fflush(libc::stdout());
    }
    // `--cases` lists the archive's cases and runs none: a listing is its answer (design 2026-11-20
    // §5.14; through 2026.11.20.1 it ended "no test ran").
    if (testOpts.listCases) return notRun ? 2 : 0;
    if (passed + failed == 0) {
        std::string why;
        for (auto const& r : reasons) why += "\n    " + r;
        mcpp::ui::error(std::format("no test of {} ran on this machine{}{}", testOpts.archive.string(),
                                    why.empty() ? std::string{} : ":", why));
        return 1;
    }
    const auto counts = std::format("{} passed; {} failed{}{}", passed, failed,
                                    notReached ? std::format("; {} not run here", notReached) : std::string{},
                                    notRun ? std::format("; {} not run", notRun) : std::string{});
    // The archive's result over its legs, each of which stated its own.
    if (failed) { mcpp::ui::error(std::format("archive result: FAILED. {}", counts)); return 1; }
    if (!json) mcpp::ui::result("archive result", std::format("ok. {}", counts));
    return notRun ? 2 : 0;
}

// ─── the test fast path (design 2026-11-10 supplement, T7) ──────────────────
//
// A test of a project nothing in which changed neither resolves nor scans: the
// full path records, beside `test.ninja`, what it planned for every test of
// the package (`test-plan.json`) and a build-cache entry for the test graph
// (selection `@test`). The next `mcpp test` admits that entry as `mcpp build`
// admits its own -- the engine, the lock, the manifests, the trees of the path
// dependencies, the toolchain, the sources -- and also asks that the tests the
// package discovers are the ones recorded, that no file under `tests/` is newer
// than the graph, and that ninja has nothing to do for the selected tests. Any
// other answer is the full path's: it builds, attributes a failure to its test
// and writes the record again.
//
// The record is the plan's, not the invocation's: the arguments after `--`, an
// execution host, the programs' places and the variables read from the
// environment are joined when the test runs. A plan with a runner or an
// execution host records nothing.

constexpr std::string_view kTestPlanSelection = "@test";
constexpr std::string_view kTestPlanFile = "test-plan.json";

std::string test_graph_stamp(const std::filesystem::path& graph) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(graph, ec);
    if (ec) return {};
    const auto time = std::filesystem::last_write_time(graph, ec);
    if (ec) return {};
    return std::format("{}:{}", size, time.time_since_epoch().count());
}

void write_test_plan(const TestBuild& tb, std::string_view targetOverride) {
    namespace fs = std::filesystem;
    using nlohmann::json;
    const auto& ctx = *tb.ctx;
    if (tb.ninjaProgram.empty() || !tb.runnerTmpl.empty() || !tb.runUnderPrefix.empty()
        || !tb.invocationNotRunReason.empty() || tb.archived)
        return;
    const auto graph = ctx.outputDir / ctx.plan.graphFile;
    json tests = json::array();
    std::map<fs::path, fs::path> sourceOf;
    for (auto const& cu : ctx.plan.compileUnits) sourceOf[cu.object] = cu.source;
    std::map<fs::path, const LinkUnit*> archiveOf;
    for (auto const& unit : ctx.plan.linkUnits)
        if (unit.kind == LinkUnit::StaticLibrary) archiveOf[unit.output] = &unit;
    for (auto const& lu : ctx.plan.linkUnits) {
        if (lu.kind != LinkUnit::TestBinary) continue;
        std::set<std::string> files;
        auto add_objects = [&](const std::vector<fs::path>& objects) {
            for (auto const& o : objects)
                if (auto it = sourceOf.find(o); it != sourceOf.end()) files.insert(it->second.generic_string());
        };
        add_objects(lu.objects);
        for (auto const& input : lu.implicitInputs)
            if (auto a = archiveOf.find(input); a != archiveOf.end()) add_objects(a->second->objects);
        json stems = json::array();
        const auto root = part_root(lu.ownSources);
        for (auto const& f : lu.ownSources) stems.push_back(part_label(root, f));
        const bool collected = std::ranges::any_of(lu.linkFlags, [](std::string_view f) {
            return f == "-Wl,--gc-sections" || f == "-Wl,-dead_strip";
        });
        json objects = json::array();
        if (collected)
            for (auto const& o : lu.objects) objects.push_back((o.is_absolute() ? o : ctx.outputDir / o).generic_string());
        auto guide = [&](int protocol) {
            std::vector<const TestFramework*> guided;
            for (auto const& f : ctx.plan.testFrameworks) {
                if (f.guide.empty()) continue;
                if (!lu.testFramework.empty() && f.package == lu.testFramework) return f.guide;
                guided.push_back(&f);
            }
            return lu.testFramework.empty() && protocol && guided.size() == 1 ? guided.front()->guide : std::string{};
        };
        tests.push_back({{"name", lu.targetName}, {"program", lu.output.generic_string()}, {"stems", stems},
                         {"sources", std::vector<std::string>(files.begin(), files.end())},
                         {"protocol", lu.testProtocol}, {"objects", objects},
                         {"guide", guide(mcpp::build::test_protocol::kVersion)}, {"guide_none", guide(0)},
                         {"own_files", std::max<std::size_t>(lu.ownSources.size(), 1)},
                         {"part_root", root.generic_string()}});
    }
    json frameworks = json::array();
    for (auto const& f : ctx.plan.testFrameworks)
        frameworks.push_back({{"package", f.package}, {"version", f.version}, {"guide", f.guide},
                              {"capabilities", f.capabilities}, {"session", f.session}});
    json runtimeDirs = json::array();
    for (auto const& d : ctx.plan.runtimeLibraryDirs) runtimeDirs.push_back(d.generic_string());
    json pathDirs = json::array();
    for (auto const& d : child_path_dirs(ctx, Child::Test)) pathDirs.push_back(d.generic_string());
    const json record{{"schema", "mcpp.test-plan/1"}, {"graph", ctx.plan.graphFile},
                      {"graph_stamp", test_graph_stamp(graph)}, {"tests", tests}, {"frameworks", frameworks},
                      {"runtime_dirs", runtimeDirs}, {"path_dirs", pathDirs},
                      {"split", ctx.manifest.testSplit}, {"store", ctx.manifest.testStore},
                      {"jobs", ctx.globalDefaultJobs}, {"group", ctx.workspaceGroup}};
    {
        const auto tmp = ctx.outputDir / std::format("{}.{:x}", kTestPlanFile, std::random_device{}());
        { std::ofstream(tmp, std::ios::binary) << mcpp::wire::text(record, 1) << "\n"; }
        std::error_code ec;
        fs::rename(tmp, ctx.outputDir / kTestPlanFile, ec);
        if (ec) { fs::remove(tmp, ec); return; }
    }
    write_build_cache(ctx.projectRoot, ctx.outputDir, tb.ninjaProgram, std::string(targetOverride),
                      ctx.outputDir.filename().string(),
                      tb.ninjaEnvKey.empty() ? "-" : tb.ninjaEnvKey, tb.ninjaEnvValue,
                      {}, "", "", ctx.profile, std::string(cache_mode_name(ctx.cacheMode)),
                      ctx.plan.runtimeBinding, ctx.depSourceRoots, false, ctx.runTierPending,
                      normalize_features(ctx.activeFeatureRequest), toolchain_request_identity(ctx.projectRoot),
                      [&] {
                          std::vector<std::string> v;
                          for (auto const& p : ctx.xlingsPayloads) v.push_back(p.generic_string());
                          return v;
                      }(),
                      std::string(kTestPlanSelection), {}, ctx.plan.rootCompileDb, {}, ctx.planStateDir);
}

// The tests of an unchanged project, from the record; nullopt: the full path.
std::optional<std::vector<TestRunnable>>
fast_test_plan(const std::filesystem::path& projectRoot, std::string_view profile, const TestOptions& testOpts,
               const std::vector<std::string>& discovered, std::span<const std::string> passthrough,
               const std::vector<std::pair<std::string, std::string>>& programEnv,
               BuildContext& ctx) {
    namespace fs = std::filesystem;
    auto declined = [](std::string_view why) {
        mcpp::log::verbose("fast-path", std::format("test declined: {}", why));
        return std::nullopt;
    };
    if (!testOpts.since.empty() || !testOpts.changed.empty()) return declined("a change selects the tests (--since, --changed)");
    if (!testOpts.archive.empty() || print_launch_flag()) return declined("an archive or a launch is asked for");
    if (!testOpts.runnerName.empty() || testOpts.noRunner) return declined("a runner is named");
    if (mcpp::invocation::get("MCPP_LOCKED").value_or("") == "1") return declined("MCPP_LOCKED=1 asks for a locked resolution");
    if (auto v = mcpp::invocation::get("MCPP_MANAGED_ONLY"); v && *v != "0") return declined("MCPP_MANAGED_ONLY asks for the sources to be checked");
    if (mcpp::effects::effect_denied("write-project")) return declined("the caller denied write-project");
    auto want = fast_path_identity(projectRoot, profile);
    if (!want) return declined("the manifest or the request could not be read");
    if (want->hooksActive) return declined("the project declares [hooks]");
    if (want->testFiles) return declined("the tests have run files ([test] files)");
    if (!want->defaultTarget.empty()) return declined("the project names a default target");
    if (!want->environmentTarget.empty()) return declined("the environment names a default target");
    // A test plan names the package's `[test] features` beside the request.
    const auto testRequest = normalize_features(want->features + "," + want->testFeatures);
    auto entries = read_build_cache(projectRoot);
    const BuildCacheEntry* match = nullptr;
    for (auto& e : entries)
        if (e.targetTriple.empty() && e.profile == want->profile && e.cacheMode == want->cacheMode
            && e.features == testRequest && e.toolchainRecorded && e.toolchainRequest == want->toolchainRequest
            && e.selection == kTestPlanSelection) { match = &e; break; }
    if (!match) return declined("no recorded test graph matches this request");
    if (match->runtimeBinding && !match->runtimeBinding->baseIdentity.empty())
        return declined("a stated target base is measured on the full path");
    const fs::path outputDir(match->outputDir);
    std::ifstream in(outputDir / kTestPlanFile, std::ios::binary);
    auto record = nlohmann::json::parse(in, nullptr, false);
    if (!record.is_object() || record.value("schema", "") != "mcpp.test-plan/1") return declined("no test plan is recorded");
    const std::string graphFile = record.value("graph", "test.ninja");
    // The tests the package has are the ones planned: a test added or removed
    // is a new plan.
    std::set<std::string> recordedNames, discoveredNames(discovered.begin(), discovered.end());
    for (auto const& t : record["tests"]) recordedNames.insert(t.value("name", ""));
    if (recordedNames != discoveredNames) return declined("the package's tests are not the recorded ones");

    // A lock not taken declines: the full path refuses with it.
    auto testLock = replay_locks(*match, *want);
    if (!testLock) return declined(testLock.error().message());
    ctx.buildLock = testLock->front();
    if (testLock->size() > 1) ctx.planLock = testLock->back();
    if (test_graph_stamp(outputDir / graphFile) != record.value("graph_stamp", ""))
        return declined("the test graph is not the one the record was written with");
    auto admitted = admit_recorded_build(*match, {
        .request = mcpp::build::request_tag(record.value("group", ""), testRequest),
        .manifest = projectRoot / "mcpp.toml",
        .projectSourcesNewer = [&](fs::file_time_type graphTime) {
            if (sources_newer_than(projectRoot, graphTime, want->resourceScripts, want->sources, want->extTable))
                return true;
            std::error_code ec;
            for (auto& f : mcpp::modgraph::expand_glob(projectRoot, "tests/**/*")) {
                auto ft = fs::last_write_time(f, ec);
                if (ec || ft > graphTime) return true;
            }
            return false;
        },
        .graphFile = graphFile,
    });
    if (!admitted) return declined(admitted.error());

    // The selected tests, and ninja asked whether anything of them is to do.
    std::vector<TestRunnable> runs;
    std::vector<std::string> goals;
    std::map<fs::path, int> markers;
    for (auto const& t : record["tests"]) {
        const std::string name = t.value("name", "");
        bool selected = ts_select::selects(testOpts.filters, name);
        for (auto const& stem : t["stems"])
            selected = selected || ts_select::selects(testOpts.filters, std::format("{}/{}", name, stem.get<std::string>()));
        if (!selected) continue;
        TestRunnable r;
        r.name = name;
        r.program = outputDir / t.value("program", "");
        goals.push_back(t.value("program", ""));
        r.argv.push_back(r.program.string());
        for (auto const& a : passthrough) r.argv.push_back(a);
        r.sources = t.value("sources", std::vector<std::string>{});
        r.ownFiles = t.value("own_files", std::size_t{1});
        r.partRoot = t.value("part_root", std::string{});
        r.protocol = t.value("protocol", 0);
        if (!r.protocol) {
            r.protocol = mcpp::build::test_protocol::marker_version(r.program);
            if (!r.protocol)
                for (auto const& o : t["objects"]) {
                    auto [it, fresh] = markers.try_emplace(fs::path(o.get<std::string>()), 0);
                    if (fresh) it->second = mcpp::build::test_protocol::marker_version(it->first);
                    if (it->second == mcpp::build::test_protocol::kVersion) { r.protocol = it->second; break; }
                }
        }
        if (r.protocol != mcpp::build::test_protocol::kVersion) r.protocol = 0;
        r.guide = r.protocol ? t.value("guide", "") : t.value("guide_none", "");
        runs.push_back(std::move(r));
    }
    if (runs.empty()) return declined("no recorded test matches the filter");
    {
        if (!mcpp::build::graph_run::up_to_date(recorded_graph(outputDir, graphFile, admitted->ninjaProgram), goals))
            return declined("ninja has work to do for the selected tests");
    }

    // The environment, joined now: the runtime directories and the tool
    // directory before what the environment holds, the runtime's variables,
    // the programs' places.
    std::vector<std::pair<std::string, std::string>> env;
    if (const auto key = mcpp::runtime::launch_env::runtime_library_path_key(); !key.empty()) {
        std::vector<fs::path> dirs;
        for (auto const& d : record["runtime_dirs"]) dirs.emplace_back(d.get<std::string>());
        if (auto value = mcpp::runtime::launch_env::prepend_path_list(key, dirs); !dirs.empty() && !value.empty())
            env.emplace_back(key, value);
    }
    if (match->runtimeBinding)
        for (auto& kv : mcpp::runtime::resolve_runtime_environment(*match->runtimeBinding,
                 [](std::string_view v) -> std::optional<std::string> { return mcpp::invocation::get(v); }))
            env.push_back(std::move(kv));
    for (auto const& kv : programEnv) env.push_back(kv);
    {
        std::vector<fs::path> dirs;
        for (auto const& d : record["path_dirs"]) dirs.emplace_back(d.get<std::string>());
        if (auto value = mcpp::runtime::launch_env::child_path(dirs, {}); !value.empty())
            env.emplace_back("PATH", value);
    }
    for (auto& r : runs) r.env = env;

    // What the run reads of the configuration.
    ctx.projectRoot = projectRoot;
    ctx.outputDir = outputDir;
    ctx.profile = want->profile;
    ctx.manifest.testSplit = record.value("split", "");
    ctx.manifest.testStore = record.value("store", "");
    ctx.globalDefaultJobs = record.value("jobs", 0);
    for (auto const& f : record["frameworks"]) {
        TestFramework tf;
        tf.package = f.value("package", "");
        tf.version = f.value("version", "");
        tf.guide = f.value("guide", "");
        tf.capabilities = f.value("capabilities", std::vector<std::string>{});
        tf.session = f.value("session", std::vector<std::string>{});
        ctx.plan.testFrameworks.push_back(std::move(tf));
    }
    mcpp::build::record_replay(outputDir, admitted->stateDir);
    mcpp::log::verbose("fast-path", std::format("test: {} of {} tests from the record", runs.size(), recordedNames.size()));
    return runs;
}

// `mcpp test` driver: discover tests/**/*.cpp, synthesize targets, build
// with dev-deps, run each test binary, summarize.
export int run_tests(std::span<const std::string> passthrough,
                     BuildOverrides overrides = {},
                     TestOptions testOpts = {},
                     TestRunSummary* summaryOut = nullptr) {
    const bool json = (testOpts.format == TestMessageFormat::Json);
    // The member this call is scoped to (empty outside a workspace). Threaded
    // into every JSON record so a `--workspace` stream can be attributed: a
    // bare test name is ambiguous the moment two members both have a `smoke`.
    const std::string memberName = overrides.package_filter;
    TestRunSummary summary;
    struct SummaryWriter {
        TestRunSummary* out; const TestRunSummary* src;
        ~SummaryWriter() { if (out) *out = *src; }
    } summaryWriter{summaryOut, &summary};
    // Wall clock for the WHOLE member, started before Phase A. The old `t0`
    // sat after Phase A and the bulk pass, so `finished in` reported only the
    // per-test loop: measured on one member, 6.53s printed against 93.5s
    // actual — a 14x understatement, and worst exactly on the build-heavy
    // members where the number matters.
    auto tMember = std::chrono::steady_clock::now();
    auto member_ms = [&tMember] {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - tMember).count();
    };
    // JSON mode: stdout carries NDJSON only. All ui::status/info lines print
    // to stdout, so silence them wholesale; errors already go to stderr.
    if (json) mcpp::ui::set_quiet(true);
    // The report covers the planning and the package's own build (Phase A);
    // it is closed before the tests' own lines.
    mcpp::build::progress::open(mcpp::log::is_verbose());

    auto root = mcpp::project::find_manifest_root(std::filesystem::current_path());
    if (!root) {
        mcpp::ui::error(mcpp::project::no_project_message());
        return 2;
    }

    auto discovered = mcpp::build::discover_test_targets(
        *root, overrides.package_filter, overrides.target_triple);
    if (!discovered) {
        mcpp::ui::error(discovered.error());
        return 2;
    }
    auto testRoot = discovered->packageRoot;
    auto testTargets = std::move(discovered->targets);
    settle_patterns(testOpts, testTargets);
    if (testTargets.empty()) {
        // Names where it looked when the manifest chose the place, so that a
        // glob that matches nothing is not read as a project without tests.
        if (discovered->discoverDeclared) {
            std::string globs;
            for (auto const& g : discovered->discover)
                globs += std::format("{}\"{}\"", globs.empty() ? "" : ", ", g);
            std::println("no tests found ([test] discover = [{}])", globs);
        } else {
            std::println("no tests found in tests/");
        }
        return 0;
    }
    // --list: enumerate (filtered) tests and stop — no toolchain resolution,
    // no build. Names/paths come straight from discovery, so this also works
    // on tests that do not currently compile.
    if (testOpts.list) {
        std::size_t total = 0;
        for (auto& t : testTargets) {
            if (!ts_select::selects(testOpts.filters, t.name)) continue;
            ++total;
            auto abs = std::filesystem::absolute(testRoot / t.main)
                           .lexically_normal().generic_string();
            if (json)
                std::println("{{\"member\":\"{}\",\"test\":\"{}\",\"main\":\"{}\"}}",
                             mcpp::libs::json_fields::escaped(memberName),
                             mcpp::libs::json_fields::escaped(t.name), mcpp::libs::json_fields::escaped(abs));
            else
                std::println("{}", t.name);
        }
        if (json) {
            std::println("{{\"summary\":{{\"total\":{}}}}}", total);
            std::fflush(libc::stdout());
        }
        return 0;
    }
    // THE PACKAGE'S PROGRAMS, BUILT BEFORE ITS TESTS AND NAMED TO THEM (L5).
    // A test that runs the program it tests finds it as MCPP_BIN_<NAME> (the
    // target's name, upper-cased, every other character `_`), the way a Cargo
    // integration test finds CARGO_BIN_EXE_<name>. Built by the pass `mcpp
    // build` runs -- its fast path when nothing changed -- so a program is
    // never linked against the tests' dev-dependencies. Before this a package
    // whose tests ran its own executable had to be built first by hand.
    std::vector<std::pair<std::string, std::string>> programEnv;
    // The conditions under which `mcpp build` takes its fast path (cmd_build):
    // no override that the recorded graphs do not name.
    const bool fastPossible = overrides.target_triple.empty() && !overrides.force_static
        && overrides.features.empty() && !overrides.strict
        && overrides.capabilities.empty() && overrides.package_filter.empty()
        && overrides.cache_mode.empty() && overrides.accel.empty();
    {
        bool hasPrograms = false;
        if (auto m = mcpp::manifest::load(testRoot / "mcpp.toml")) {
            hasPrograms = std::ranges::any_of(m->targets, [](auto const& t) {
                return t.kind == mcpp::manifest::Target::Binary
                    || t.kind == mcpp::manifest::Target::Application;
            });
            std::error_code ec;
            if (m->targets.empty() && std::filesystem::exists(testRoot / "src" / "main.cpp", ec))
                hasPrograms = true;
        }
        // The fast path `mcpp build` takes, under the conditions it takes it
        // (cmd_build): a test of an unchanged project neither resolves nor
        // scans to learn that its programs are current. Measured on a project
        // of 1,500 sources: 2.65 s of a 5.8 s test of one case, before it.
        const auto tPrograms = std::chrono::steady_clock::now();
        struct ProgramsTime {
            TestRunSummary& summary; std::chrono::steady_clock::time_point from;
            ~ProgramsTime() {
                summary.programsMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - from).count();
            }
        } programsTime{summary, tPrograms};
        std::vector<std::pair<std::string, std::string>> fastPrograms;
        if (hasPrograms && fastPossible && !testOpts.noPrograms) {
            if (auto rc = try_fast_build(testRoot, overrides.profile, mcpp::log::is_verbose(), false, "", &fastPrograms)) {
                if (*rc != 0) return *rc;
                hasPrograms = false;
                for (auto const& [name, exe] : fastPrograms) {
                    programEnv.emplace_back(program_env_key(name), exe);
                }
            }
        }
        if (hasPrograms) {
            auto binCtx = prepare_build(/*print_fp=*/false, /*includeDevDeps=*/false, {}, overrides);
            if (!binCtx) { mcpp::ui::error(binCtx.error()); return 2; }
            if (std::ranges::any_of(binCtx->plan.linkUnits,
                                    [](auto const& lu) { return lu.kind == LinkUnit::Binary; })) {
                // The target is the cache entry's `[target=]` key, as for
                // `mcpp run` (see `build_run_target`): without it this build
                // of another target was recorded as the host's, and the next
                // bare `mcpp run` warned "fingerprint changed" and rebuilt.
                // `--no-programs`: planned for their names, not built.
                if (!testOpts.noPrograms)
                    if (int rc = run_build_plan(*binCtx, false,
                                                overrides.target_triple); rc != 0)
                        return rc;
                for (auto const& lu : binCtx->plan.linkUnits) {
                    if (lu.kind != LinkUnit::Binary) continue;
                    programEnv.emplace_back(program_env_key(lu.targetName),
                        testOpts.noPrograms ? std::string{}
                                            : (binCtx->outputDir / lu.output).lexically_normal().string());
                }
            }
        }
        // Run here, the programs are the environment's; written into an
        // archive, its run's.
        if (testOpts.noPrograms && testOpts.archive.empty() && !testOpts.noRun)
            if (auto why = programs_from_environment(programEnv)) { mcpp::ui::error(*why); return 2; }
    }

    // 3. prepare_build with dev-deps enabled + synthetic targets.
    // A test binary is executed, so the run tier applies here exactly as it
    // does to `mcpp run` — `[xlings.workspace]` has no separate `test` tier
    // because there is no separate need.
    overrides.will_run = true;
    const std::string requested = overrides.target_triple;
    // THE TEST FAST PATH (T7): an unchanged project's tests, from the record
    // the last full path wrote, without planning.
    if (fastPossible) {
        std::vector<std::string> names;
        for (auto const& t : testTargets) names.push_back(t.name);
        BuildContext fastCtx;
        if (auto runs = fast_test_plan(testRoot, overrides.profile, testOpts, names, passthrough, programEnv, fastCtx)) {
            TestBuild tb;
            tb.ctx.emplace(std::move(fastCtx));
            // The record serves the host only and no runner: the target a
            // refusal to execute names is the host's.
            tb.runnerChoice.tripleKey = mcpp::toolchain::triple::host_triple().str();
            tb.archived = std::move(*runs);
            tb.bulkBuiltEverything = true;
            tb.programEnv = programEnv;
            mcpp::build::progress::programs_done();
            mcpp::build::progress::close();
            return test_run_member(tb, testOpts, passthrough, json, memberName, /*owner=*/"",
                                   member_ms(), summary);
        }
    }
    auto prepared = prepare_build(/*print_fp=*/false,
                                  /*includeDevDeps=*/true,
                                  std::move(testTargets),
                                  std::move(overrides));
    if (!prepared) { mcpp::ui::error(prepared.error()); return 2; }
    prepared->plan.graphFile = (prepared->plan.stateDir / "test.ninja").generic_string();
    TestBuild tb;
    tb.programEnv = std::move(programEnv);
    tb.ctx.emplace(std::move(*prepared));
    if (int rc = select_by_change(tb, testOpts, json)) return rc;
    tb.backend = mcpp::build::make_ninja_backend();
    tb.ninjaLog = tb.ctx->plan.state_dir() / ".ninja_log";
    {
        std::error_code ec;
        tb.logFrom = std::filesystem::file_size(tb.ninjaLog, ec);
        if (ec) tb.logFrom = 0;
    }
    auto* ctx = &*tb.ctx;

    // Filter guard. The filter selects at the build/run stage ONLY — the plan
    // above always contains every test, so build.ninja and
    // compile_commands.json stay complete (clangd depends on the latter; a
    // filtered run must not clobber it down to one entry).
    auto filter_match = [&](const mcpp::build::LinkUnit& lu) {
        return lu.kind == mcpp::build::LinkUnit::TestBinary
            && test_matches(lu, testOpts.filters);
    };
    if (!testOpts.filters.empty()) {
        bool any = false;
        for (auto& lu : ctx->plan.linkUnits)
            if (filter_match(lu)) { any = true; break; }
        if (!any) {
            if (json)
                std::println("{{\"error\":\"no-tests-matched\",\"filter\":\"{}\"}}",
                             mcpp::libs::json_fields::escaped(ts_select::text(testOpts.filters)));
            mcpp::ui::error(std::format("no tests match '{}'", ts_select::text(testOpts.filters)));
            return 2;
        }
    }

    // 4. A package is named by the build that compiles it: Phase A's report
    // writes its line the first time one of its steps runs, as `mcpp build`
    // does, and a test binary's line prints in Phase B beside its result. The
    // packages were named here before anything was built, so a run with
    // nothing to compile still read "Compiling" for every one of them.

    // 5. Two-phase build. Phase A: package-level artifacts (everything that
    //    is not a test binary — libs, deps). A failure here is the PACKAGE's
    //    fault, not any single test's: report it as a build error, never as
    //    N red tests. Phase B (below): each test is built as its own ninja
    //    goal, so a compile failure is attributed to exactly that test and
    //    the rest still build and run.
    mcpp::build::progress::programs_done();
    if (auto a = test_phase_a(tb, testOpts, json)) {
        summary.packageError = true;
        summary.buildMs = tb.buildMs;
        summary.elapsedMs = member_ms();
        std::fflush(libc::stdout());
        if (json)
            std::println("{{\"error\":\"package\",\"compile_output\":\"{}\"}}",
                         mcpp::libs::json_fields::escaped(a->diagnosticOutput));
        // Surface the compiler/linker stderr (parity with run_build_plan) —
        // otherwise `mcpp test` failures show only "build failed" with no
        // diagnostic, which is undebuggable (notably on CI). A failed step
        // was reported when it failed.
        if (!a->reported) mcpp::ui::error(a->message);
        mcpp::ui::block(a->diagnosticOutput);
        return 1;
    }
    // The tests' own lines follow, as they always have.
    mcpp::build::progress::close();

    shard_before_build(tb, testOpts, filter_match);
    test_bulk(tb, testOpts, [&](const mcpp::build::LinkUnit& lu) {
        return filter_match(lu) && (!tb.shardPrograms || tb.shardPrograms->contains(lu.targetName));
    });
    test_resolve_runner(tb, testOpts, json);
    summary.buildMs = tb.buildMs;
    int rc = test_run_member(tb, testOpts, passthrough, json, memberName, /*owner=*/"", member_ms(), summary);
    if (tb.shardWhole) {
        mcpp::diag::note("build", "a test of this shard uses a run fixture that a program of another shard serves: "
                                  "every selected program is built, and the shard is assigned to the run");
        auto again = mcpp::build::dirlock::acquire(ctx->outputDir);
        if (!again) { mcpp::ui::error(mcpp::build::dirlock::refused(again.error())); return 2; }
        ctx->buildLock = std::move(*again);
        tb.shardPrograms.reset();
        tb.shardWhole = false;
        test_bulk(tb, testOpts, filter_match);
        summary.buildMs = tb.buildMs;
        rc = test_run_member(tb, testOpts, passthrough, json, memberName, /*owner=*/"", member_ms(), summary);
    }
    if (fastPossible && tb.affected == std::nullopt && testOpts.archive.empty()) write_test_plan(tb, "");
    if (rc != 0 || testOpts.archive.empty()) return rc;
    // The leg an archive records: the requested target by its canonical name, else what the build is for.
    const auto asked = mcpp::toolchain::triple::parse(requested);
    const ArchiveLeg leg{asked ? asked->str() : requested.empty() ? target_name(*ctx) : requested, ctx, &tb.programEnv};
    return write_test_archive(testOpts, std::span<const ArchiveLeg>(&leg, 1));
}

// `mcpp test` OVER SEVERAL LEGS (SPEC-015 §3.2): a target set, several
// `--target`, or a platform package's own targets (SPEC-013 §16).
//
// Every leg is planned first, one after another -- the package's programs
// (L5) and then its tests with the dev-dependencies -- and the legs are then
// built at the same time, each leg on its own thread (mcpp.build.legs): the
// programs, the package's own build (Phase A) and the keep-going pass over
// the test goals. The tests then run leg by leg. A leg this machine does not
// reach is built and reported not run, with the reason, once; a set member
// its platform does not serve is left out. A command whose legs ran no test at
// all fails: a green exit that executed nothing is the false pass #544
// records, and `--no-run` is how a build-only result is asked for.
export struct TestLeg {
    std::string triple;
    std::string fromSet;   // empty: named on its own, or the platform's own target
};

export int run_test_legs(std::span<const std::string> passthrough,
                         BuildOverrides base, TestOptions testOpts,
                         std::vector<TestLeg> requested) {
    const bool json = (testOpts.format == TestMessageFormat::Json);
    if (json) mcpp::ui::set_quiet(true);
    mcpp::build::progress::open(mcpp::log::is_verbose());
    const std::string memberName = base.package_filter;
    auto root = mcpp::project::find_manifest_root(std::filesystem::current_path());
    if (!root) {
        mcpp::ui::error(mcpp::project::no_project_message());
        return 2;
    }
    auto discovered = mcpp::build::discover_test_targets(*root, base.package_filter, base.target_triple);
    if (!discovered) { mcpp::ui::error(discovered.error()); return 2; }
    settle_patterns(testOpts, discovered->targets);
    // Nothing to build, a listing, or a filter that selects nothing: the
    // answer does not depend on the target, and is the one-leg answer.
    const bool anyMatch = testOpts.filters.empty()
        || std::ranges::any_of(discovered->targets, [&](auto const& t) { return ts_select::selects(testOpts.filters, t.name); });
    if (discovered->targets.empty() || testOpts.list || !anyMatch) {
        base.target_triple = requested.front().triple;
        return run_tests(passthrough, std::move(base), testOpts);
    }
    // The environment names one program per MCPP_BIN_<NAME>, and each leg
    // tests a program of its own target.
    if (testOpts.noPrograms && requested.size() > 1) {
        mcpp::ui::error("--no-programs tests one target: the environment names each program once "
                        "(MCPP_BIN_<NAME>), and each leg tests a program of its own target");
        return 2;
    }
    bool hasPrograms = false;
    if (auto m = mcpp::manifest::load(discovered->packageRoot / "mcpp.toml")) {
        hasPrograms = std::ranges::any_of(m->targets, [](auto const& t) {
            return t.kind == mcpp::manifest::Target::Binary
                || t.kind == mcpp::manifest::Target::Application;
        });
        std::error_code ec;
        if (m->targets.empty() && std::filesystem::exists(discovered->packageRoot / "src" / "main.cpp", ec))
            hasPrograms = true;
    }

    struct Leg {
        std::string                 triple;
        std::optional<BuildContext> programs;
        std::vector<std::pair<std::string, std::string>> programEnv;
        TestBuild                   tb;
        std::optional<BuildError>   packageError;
        bool                        programsFailed = false;
        TestRunSummary              summary;
    };
    std::vector<std::unique_ptr<Leg>> legs;
    std::vector<std::string> leftOut;

    // ── planned, one leg after another ──
    for (auto const& r : requested) {
        auto leg = std::make_unique<Leg>();
        leg->triple = r.triple;
        BuildOverrides o = base;
        o.target_triple = r.triple;
        auto refused = [&](const std::string& why) -> int {
            if (!r.fromSet.empty() && refusal::take() == refusal::Code::PlatformTargetUnserved) {
                leftOut.push_back(std::format("{}: {}", r.triple, why));
                return 0;
            }
            mcpp::ui::error(std::format("the {} leg: {}", r.triple, why));
            return 2;
        };
        (void)refusal::take();
        if (hasPrograms) {
            auto bin = prepare_build(/*print_fp=*/false, /*includeDevDeps=*/false, {}, o);
            if (!bin) { if (int rc = refused(bin.error())) return rc; continue; }
            if (std::ranges::any_of(bin->plan.linkUnits,
                                    [](auto const& lu) { return lu.kind == LinkUnit::Binary; }))
                leg->programs.emplace(std::move(*bin));
        }
        o.will_run = true;
        auto prepared = prepare_build(/*print_fp=*/false, /*includeDevDeps=*/true,
                                      discovered->targets, std::move(o));
        if (!prepared) { if (int rc = refused(prepared.error())) return rc; continue; }
        prepared->plan.graphFile = (prepared->plan.stateDir / "test.ninja").generic_string();
        leg->tb.ctx.emplace(std::move(*prepared));
        if (int rc = select_by_change(leg->tb, testOpts, json)) return rc;
        leg->tb.backend = mcpp::build::make_ninja_backend();
        leg->tb.ninjaLog = leg->tb.ctx->plan.state_dir() / ".ninja_log";
        std::error_code ec;
        leg->tb.logFrom = std::filesystem::file_size(leg->tb.ninjaLog, ec);
        if (ec) leg->tb.logFrom = 0;
        legs.push_back(std::move(leg));
    }
    for (auto const& why : leftOut)
        mcpp::diag::note("build", std::format("left out of the target set, its platform does not serve it -- {}", why));
    if (legs.empty()) {
        mcpp::ui::error("no member of the target set is served by its platform");
        return 2;
    }

    auto filter_match = [&](const mcpp::build::LinkUnit& lu) {
        return lu.kind == mcpp::build::LinkUnit::TestBinary
            && test_matches(lu, testOpts.filters);
    };

    // ── built at the same time, a thread per leg ──
    mcpp::build::progress::programs_done();
    const bool reporting = mcpp::build::progress::is_open() && legs.size() > 1;
    if (reporting) {
        mcpp::build::progress::configurations(legs.size());
        mcpp::build::progress::defer_finished();
    }
    std::vector<std::filesystem::path> dirs;
    for (auto& l : legs) dirs.push_back(l->tb.ctx->outputDir);
    const std::size_t distinct = std::set<std::filesystem::path>(dirs.begin(), dirs.end()).size();
    for (auto& l : legs) {
        l->tb.ctx->plan.publishRootCompileDb = false;
        mcpp::build::legs::share_jobs(*l->tb.ctx, distinct);
        if (l->programs) mcpp::build::legs::share_jobs(*l->programs, distinct);
    }
    auto built = mcpp::build::legs::run_by_directory(dirs, [&](std::size_t i) -> int {
        auto& l = *legs[i];
        if (l.programs) {
            // `--no-programs`: planned for their names, not built.
            if (!testOpts.noPrograms
                && run_build_plan(*l.programs, false, l.triple) != 0) {
                l.programsFailed = true;
                return 1;
            }
            for (auto const& lu : l.programs->plan.linkUnits) {
                if (lu.kind != LinkUnit::Binary) continue;
                l.programEnv.emplace_back(program_env_key(lu.targetName),
                    testOpts.noPrograms ? std::string{}
                                        : (l.programs->outputDir / lu.output).lexically_normal().string());
            }
        }
        if (auto a = test_phase_a(l.tb, testOpts, json)) {
            l.packageError = std::move(*a);
            return 1;
        }
        test_bulk(l.tb, testOpts, filter_match);
        return 0;
    });
    if (reporting && mcpp::build::legs::first_failure(built) == 0)
        mcpp::build::progress::finish_deferred();
    mcpp::build::progress::close();
    mcpp::build::publish_workspace_compile_commands(*root, {legs.front()->tb.ctx->outputDir},
                                                    legs.front()->tb.ctx->plan.rootCompileDb);

    // ── run, one leg after another ──
    int rc = 0;
    int passed = 0, failed = 0, notRun = 0, builtNotRun = 0, unbuilt = 0;
    std::vector<std::string> reasons;
    auto worse = [&](int r) {
        // 1 (a test failed) outranks 2 (an answer not established), which
        // outranks 0.
        if (r == 1 || (r != 0 && rc == 0)) rc = r;
    };
    auto legOpts = testOpts;
    legOpts.unreachableIsBuilt = true;
    for (auto& lp : legs) {
        auto& l = *lp;
        if (json) std::println("{{\"leg\":{{\"triple\":\"{}\"}}}}", mcpp::libs::json_fields::escaped(l.triple));
        else mcpp::ui::info("Testing", std::format("on {}", l.triple));
        if (l.programsFailed) {
            mcpp::ui::error(std::format("the {} leg: the package's programs did not build", l.triple));
            ++unbuilt;
            worse(1);
            continue;
        }
        if (l.packageError) {
            if (json)
                std::println("{{\"error\":\"package\",\"compile_output\":\"{}\"}}",
                             mcpp::libs::json_fields::escaped(l.packageError->diagnosticOutput));
            // A build error reported as it happened is named again here, where the
            // leg's section would otherwise be empty.
            if (!l.packageError->reported)
                mcpp::ui::error(std::format("the {} leg: {}", l.triple, l.packageError->message));
            else mcpp::ui::error(std::format("the {} leg did not build (reported above)", l.triple));
            mcpp::ui::block(l.packageError->diagnosticOutput);
            ++unbuilt;
            worse(1);
            continue;
        }
        if (testOpts.noPrograms && testOpts.archive.empty() && !testOpts.noRun)
            if (auto why = programs_from_environment(l.programEnv)) {
                mcpp::ui::error(std::format("the {} leg: {}", l.triple, *why));
                worse(2);
                continue;
            }
        l.tb.programEnv = std::move(l.programEnv);
        test_resolve_runner(l.tb, legOpts, json);
        if (l.tb.builtNotRunHere) {
            reasons.push_back(std::format("{}: built, not run on this {} machine",
                                          l.triple, mcpp::toolchain::platform::host_arch));
        }
        worse(test_run_member(l.tb, legOpts, passthrough, json, memberName, /*owner=*/"",
                              l.tb.buildMs, l.summary));
        passed += l.summary.passed;
        failed += l.summary.failed;
        notRun += l.summary.notRun;
        builtNotRun += l.summary.built;
        if (l.summary.notRun)
            reasons.push_back(std::format("{}: {}", l.triple,
                l.summary.notRunReason.substr(0, l.summary.notRunReason.find('\n'))));
    }
    // NO TEST RAN ON ANY LEG: a failure, unless a build was all that was asked.
    const bool noneRan = !testOpts.noRun && passed + failed == 0 && rc != 1;
    if (json) {
        std::println("{{\"legs_summary\":{{\"legs\":{},\"passed\":{},\"failed\":{},"
                     "\"not_run\":{},\"built\":{},\"unbuilt\":{},\"none_ran\":{}}}}}",
                     legs.size(), passed, failed, notRun, builtNotRun, unbuilt, noneRan ? "true" : "false");
        std::fflush(libc::stdout());
    }
    if (noneRan) {
        std::string why;
        for (auto const& r : reasons) why += "\n    " + r;
        mcpp::ui::error(std::format("no test ran on any of the {} legs{}{}", legs.size(),
                                    why.empty() ? std::string{} : ":", why));
        return 1;
    }
    if (!json)
        mcpp::ui::result("legs result", std::format("{} legs; {} passed; {} failed{}{}{}",
            legs.size(), passed, failed,
            unbuilt ? std::format("; {} {} did not build", unbuilt, unbuilt == 1 ? "leg" : "legs")
                    : std::string{},
            builtNotRun ? std::format("; {} built, not run", builtNotRun) : std::string{},
            notRun ? std::format("; {} not run", notRun) : std::string{}));
    if (rc != 0 || testOpts.archive.empty()) return rc;
    std::vector<ArchiveLeg> archived;
    for (auto& l : legs) {
        auto t = mcpp::toolchain::triple::parse(l->triple);
        archived.push_back({t ? t->str() : l->triple, &*l->tb.ctx, &l->tb.programEnv});
    }
    return write_test_archive(testOpts, archived);
}

// `mcpp test` over several members: the members are planned once per
// configuration group, each group's Phase A and test goals are built once, and
// then each member's tests run in member order, continuing past a failing
// member (member-selection design 2026-09-30, S4 and D1).
//
// `groups` holds the selected members by configuration, as `mcpp build` groups
// them, and `members` the same members in `[workspace] members` order with
// what discovery found in each. A member with no tests, or whose discovery
// failed, is not planned, as it never was: it reports its own result when its
// turn comes. A group that fails to plan is halved until what remains plans, so
// a member that fails to plan fails alone, and the members that plan are
// planned together again without it.
//
// The answer is the number of plans the groups need and the number they took,
// with the reason of each plan more, for the summary at the end.
export struct WorkspacePlans {
    std::size_t needed = 0, taken = 0;
    std::vector<std::string> why;
};
export WorkspacePlans run_workspace_tests(std::span<const std::string> passthrough,
                                const BuildOverrides& base,
                                TestOptions testOpts,
                                const std::filesystem::path& wsRoot,
                                const std::vector<std::vector<std::string>>& groups,
                                std::vector<WorkspaceTestMember> members,
                                const WorkspaceTestHooks& hooks) {
    const bool json = (testOpts.format == TestMessageFormat::Json);
    settle_patterns(testOpts, members | std::views::transform(&WorkspaceTestMember::targets) | std::views::join);
    if (json) mcpp::ui::set_quiet(true);
    // The report covers the planning and the packages' own builds (Phase A);
    // it is closed before the tests' own lines.
    mcpp::build::progress::open(mcpp::log::is_verbose());

    // What each member has to say when its turn comes, decided before any
    // build: a member whose tests cannot be planned says why, and one with
    // nothing to run says so.
    struct Slot {
        int         session = -1;     // the build that holds the member's tests
        std::string owner;            // the member's package name in that plan
        std::string error;            // it failed before its tests could run
        std::string note;             // it has no tests
        bool        noMatch = false;  // no test matches the filter
        bool        packageFailed = false;
        std::string packageOutput;    // the diagnostics of its package's build
        // Whether `packageOutput` was already printed, as the group's Phase A
        // failure; a member's own failure that differs from it is printed at
        // the member's turn, so a second broken member is not reported bare.
        bool        packageOutputShown = false;
    };
    std::vector<Slot> slots(members.size());
    std::map<std::string, std::size_t> indexOf;
    std::vector<bool> planned(members.size(), false);
    for (std::size_t i = 0; i < members.size(); ++i) {
        indexOf[members[i].path] = i;
        if (!members[i].error.empty()) { slots[i].error = members[i].error; continue; }
        if (members[i].targets.empty()) { slots[i].note = members[i].noTests; continue; }
        // As `test_matches' asks of a planned test: the program, or a part of it.
        auto names_it = [&](const mcpp::manifest::Target& t) {
            if (ts_select::selects(testOpts.filters, t.name)) return true;
            std::vector<std::filesystem::path> own{std::filesystem::path(t.main)};
            for (auto const& f : t.testSources) own.emplace_back(f);
            const auto root = part_root(own);
            auto part = [&](const std::string& f) {
                return ts_select::selects(testOpts.filters, std::format("{}/{}", t.name, part_label(root, f)));
            };
            return part(t.main) || std::ranges::any_of(t.testSources, part);
        };
        if (!testOpts.filters.empty() && std::ranges::none_of(members[i].targets, names_it)) {
            slots[i].noMatch = true;
            continue;
        }
        planned[i] = true;
    }

    std::vector<std::unique_ptr<TestBuild>> sessions;
    std::vector<std::vector<std::size_t>>   sessionMembers;

    // One plan of the given members, with each member's tests.
    auto plan_session = [&](const std::vector<std::size_t>& who)
            -> std::expected<std::unique_ptr<TestBuild>, std::string> {
        (void)mcpp::build::refusal::take_members();   // this plan's own, below
        BuildOverrides mo = base;
        mo.package_filter.clear();
        mo.project_root = wsRoot;
        mo.will_run = true;
        mo.workspace_members.clear();
        mo.workspace_request.clear();
        mo.member_targets.clear();
        for (auto i : who) {
            mo.workspace_members.push_back(members[i].path);
            mo.member_targets[members[i].path] = members[i].targets;
        }
        for (auto const& m : members) mo.workspace_request.push_back(m.path);
        const auto t0 = std::chrono::steady_clock::now();
        auto prepared = prepare_build(/*print_fp=*/false, /*includeDevDeps=*/true,
                                      /*extraTargets=*/{}, std::move(mo));
        if (!prepared) return std::unexpected(prepared.error());
        prepared->plan.graphFile = (prepared->plan.stateDir / "test.ninja").generic_string();
        auto tb = std::make_unique<TestBuild>();
        tb->prepareMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t0).count();
        tb->ctx.emplace(std::move(*prepared));
        if (select_by_change(*tb, testOpts, json) != 0)
            return std::unexpected(std::format("--since {}: the change could not be read", testOpts.since));
        tb->backend = mcpp::build::make_ninja_backend();
        tb->ninjaLog = tb->ctx->plan.state_dir() / ".ninja_log";
        std::error_code ec;
        tb->logFrom = std::filesystem::file_size(tb->ninjaLog, ec);
        if (ec) tb->logFrom = 0;
        return tb;
    };
    auto attach = [&](std::unique_ptr<TestBuild> tb, const std::vector<std::size_t>& who) {
        mcpp::build::progress::programs_done();
        const int id = static_cast<int>(sessions.size());
        for (auto i : who) {
            slots[i].session = id;
            for (auto const& wm : tb->ctx->workspaceMembers)
                if (wm.memberPath == members[i].path) slots[i].owner = wm.name;
            // An empty owner selects every test binary of the plan, which is
            // another member's as well: a member the plan does not name runs
            // nothing.
            if (slots[i].owner.empty()) {
                slots[i].error = std::format(
                    "member '{}' is not among the members its plan holds", members[i].path);
                slots[i].session = -1;
            }
        }
        sessionMembers.push_back(who);
        sessions.push_back(std::move(tb));
    };

    WorkspacePlans plans;
    auto names_of = [&](const std::vector<std::size_t>& who) {
        std::string out;
        for (auto i : who) out += (out.empty() ? "" : ", ") + members[i].path;
        return out;
    };
    auto first_line = [](const std::string& text) { return text.substr(0, text.find('\n')); };

    // The member a joint plan was refused for, taken out of `who`. One whose tests
    // close a circle is left to a later plan (`apart`); one whose directory is a
    // file of another member's fails, in any plan beside it.
    std::vector<std::size_t> apart;
    std::string circles;
    auto take_out = [&](std::vector<std::size_t>& who, const std::string& refused) {
        const auto named = mcpp::build::refusal::take_members();
        const auto it = std::ranges::find_if(who, [&](std::size_t i) {
            return std::ranges::any_of(named.roots, [&](auto const& root) {
                return mcpp::libs::path_identity::same(wsRoot / members[i].path, root); }); });
        if (it == who.end()) return false;
        if (named.code == mcpp::build::refusal::Code::ProductDirectoryCollision) slots[*it].error = refused;
        else {
            apart.push_back(*it);
            circles += (circles.empty() ? "" : "\n") + first_line(refused);
        }
        who.erase(it);
        return true;
    };

    // `who` in the plans that hold it: one, or those of its halves where the
    // refusal names no member. A member no plan holds has its own reason.
    struct Part { std::vector<std::size_t> who; std::unique_ptr<TestBuild> build; };
    auto parts_of = [&](this auto&& self, std::vector<std::size_t> who, std::string& refused) -> std::vector<Part> {
        auto tb = plan_session(who);
        while (!tb && who.size() > 1 && take_out(who, tb.error())) tb = plan_session(who);
        std::vector<Part> out;
        if (tb) { out.push_back({std::move(who), std::move(*tb)}); return out; }
        if (who.size() == 1) { slots[who.front()].error = tb.error(); return out; }
        if (refused.empty()) refused = tb.error();
        const auto middle = who.begin() + static_cast<std::ptrdiff_t>(who.size() / 2);
        out = self(std::vector(who.begin(), middle), refused);
        for (auto& part : self(std::vector(middle, who.end()), refused)) out.push_back(std::move(part));
        return out;
    };

    // Plans `who`; returns the members left to a plan after it.
    auto plan_group = [&](std::vector<std::size_t> who) -> std::vector<std::size_t> {
        // A CIRCLE THAT THE MEMBERS' [dev-dependencies] CLOSE TOGETHER is in no
        // member's own plan: the tests of a dependency are not built. One member
        // of it is left to the next plan, and the others share this one. Each
        // member was planned alone, and nothing said so (mcpp#1129: 45 members
        // took 21 minutes to plan for a circle of four).
        apart.clear();
        circles.clear();
        const auto asked = who.size();
        std::string refused;
        auto parts = parts_of(std::move(who), refused);
        if (!apart.empty()) {
            plans.why.push_back(first_line(circles));
            mcpp::diag::degraded("workspace/plan", std::format(
                "the members' tests do not plan together: {}", circles),
                std::format("{} {} planned after the others, and what they share is compiled for each plan",
                            names_of(apart), apart.size() == 1 ? "is" : "are"),
                "remove a [dev-dependencies] edge of the circle, or move the tests that need it to a member of their own");
        }
        // THE MEMBERS THAT PLAN ARE PLANNED TOGETHER once those that do not are
        // known; where every one plans, no plan holds them all. Each was then
        // planned alone, 51 plans in the place of 2 (mcpp#1176).
        std::vector<std::size_t> held;
        for (auto const& part : parts) held.append_range(part.who);
        if (parts.size() > 1 && held.size() + apart.size() < asked)
            if (auto together = plan_session(held)) {
                parts.clear();
                parts.push_back({std::move(held), std::move(*together)});
            }
        if (parts.size() > 1) {
            plans.why.push_back(first_line(refused));
            mcpp::diag::degraded("workspace/plan", std::format("the members do not plan together: {}", refused),
                std::format("they are planned in {} groups, and what the groups share is compiled for each", parts.size()));
        }
        for (auto& part : parts) attach(std::move(part.build), part.who);
        return apart;
    };
    for (auto const& g : groups) {
        std::vector<std::size_t> who;
        for (auto const& mp : g)
            if (auto it = indexOf.find(mp); it != indexOf.end() && planned[it->second])
                who.push_back(it->second);
        plans.needed += who.empty() ? 0 : 1;
        while (!who.empty()) who = plan_group(std::move(who));
    }
    plans.taken = sessions.size();
    // The groups' compile databases are published once, as the union, below:
    // a group's own build must not publish the root's as if it were the only
    // one (`mcpp build` does the same).
    if (sessions.size() > 1)
        for (auto& s : sessions) s->ctx->plan.publishRootCompileDb = false;

    // Build every group: Phase A once, then one keep-going pass over the test
    // goals of the members whose package built.
    for (std::size_t s = 0; s < sessions.size(); ++s) {
        auto& tb = *sessions[s];
        const auto& who = sessionMembers[s];
        if (auto a = test_phase_a(tb, testOpts, json)) {
            // A failure of the package level is the package's fault, never N
            // red tests. A group's Phase A stops at its first failure, and the
            // failure says nothing of which member it belongs to: each
            // member's own part of it is built alone, so that a member whose
            // package builds still runs, and the one whose package does not is
            // reported as failed, alone.
            if (!json) {
                if (!a->reported) mcpp::ui::error(a->message);
                mcpp::ui::block(a->diagnosticOutput);
            }
            if (who.size() > 1) {
                for (auto i : who) {
                    if (slots[i].session < 0) continue;
                    const auto goals = member_package_goals(*tb.ctx, slots[i].owner);
                    if (goals.empty()) continue;
                    mcpp::build::BuildOptions own;
                    own.report = mcpp::build::BuildOptions::Report::Caller;   // a test's own lines
                    own.ninjaTargets = goals;
                    own.buildTimeoutSecs = static_cast<unsigned>(testOpts.buildTimeoutSecs);
                    const auto t0 = std::chrono::steady_clock::now();
                    auto r = tb.backend->build(tb.ctx->plan, own);
                    tb.buildMs += std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - t0).count();
                    if (!r) {
                        slots[i].packageFailed = true;
                        slots[i].packageOutput = r.error().diagnosticOutput;
                        slots[i].packageOutputShown =
                            r.error().diagnosticOutput == a->diagnosticOutput;
                    }
                }
            }
            // Nothing pointed at a member (a failure outside every member's
            // own objects), or the group is one member: they fail together.
            if (std::ranges::none_of(who, [&](auto i) { return slots[i].packageFailed; }))
                for (auto i : who) {
                    slots[i].packageFailed = true;
                    slots[i].packageOutput = a->diagnosticOutput;
                    slots[i].packageOutputShown = true;
                }
        }
        // EACH MEMBER'S PROGRAMS, BUILT BEFORE ITS TESTS AND NAMED TO THEM (L5),
        // as for one package. A workspace's test plan holds a member's test
        // programs only, so its own programs are built by a plan of programs;
        // without this a member's test found no MCPP_BIN_<NAME> under
        // `--workspace` and found it under `-p` (found by mtest's conformance
        // suite).
        //
        // ONE PLAN OF THE GROUP, AS `mcpp build --workspace` PLANS IT (#936).
        // A plan of one member resolved the features of the packages it shares
        // with the others from that member alone, and built them into the
        // group's directory, at the same paths: a dependency's module was
        // compiled by the group's test plan, again by each member's plan of
        // programs, and again by the test pass that followed (three compiles
        // of one unchanged module in one run, measured), and on Windows a
        // rewrite of a module another process had mapped failed the run. The
        // members of the group are planned together, so a package is built
        // with the configuration the tests' build gives it; a member is
        // planned alone only to say whose programs did not build.
        std::vector<std::size_t> buildable, withPrograms;
        for (auto i : who) {
            if (slots[i].packageFailed || slots[i].session < 0) continue;
            buildable.push_back(i);
            auto m = mcpp::manifest::load(wsRoot / members[i].path / "mcpp.toml", {.insideWorkspace = true});
            if (m && std::ranges::any_of(m->targets, [](auto const& t) {
                    return t.kind == mcpp::manifest::Target::Binary
                        || t.kind == mcpp::manifest::Target::Application; }))
                withPrograms.push_back(i);
        }
        // The programs of `of`, planned with the members `planFor`: false
        // when they did not build, the reason left for the caller.
        auto programs_of = [&](const std::vector<std::size_t>& of, const std::vector<std::size_t>& planFor,
                               std::string& why) {
            BuildOverrides po = base;
            po.package_filter.clear();
            po.project_root = wsRoot;
            po.will_run = false;
            po.workspace_members.clear();
            for (auto i : planFor) po.workspace_members.push_back(members[i].path);
            po.workspace_request.clear();
            for (auto const& m : members) po.workspace_request.push_back(m.path);
            po.member_targets.clear();
            auto binCtx = prepare_build(/*print_fp=*/false, /*includeDevDeps=*/false, {}, std::move(po));
            if (!binCtx) { why = binCtx.error(); return false; }
            // `--no-programs`: planned for their names, and the environment's.
            if (!testOpts.noPrograms
                && run_build_plan(*binCtx, false, base.target_triple) != 0) {
                why.clear();
                return false;
            }
            for (auto i : of) {
                auto& env = tb.memberProgramEnv[slots[i].owner];
                for (auto const& lu : binCtx->plan.linkUnits) {
                    if (lu.kind != LinkUnit::Binary || (!lu.memberOf.empty() && lu.memberOf != slots[i].owner)) continue;
                    env.emplace_back(program_env_key(lu.targetName),
                                     testOpts.noPrograms ? std::string{}
                                                         : (binCtx->outputDir / lu.output).lexically_normal().string());
                }
            }
            return true;
        };
        if (!withPrograms.empty()) {
            std::string why;
            if (!programs_of(withPrograms, buildable, why)) {
                for (auto i : withPrograms) {
                    if (buildable.size() > 1 && programs_of({i}, {i}, why)) continue;
                    slots[i].packageFailed = true;
                    slots[i].packageOutput = why.empty()
                        ? std::format("the programs of member '{}' did not build", members[i].path) : why;
                }
            }
        }
        for (auto i : withPrograms) {
            if (slots[i].packageFailed || !testOpts.noPrograms || testOpts.noRun) continue;
            if (auto why = programs_from_environment(tb.memberProgramEnv[slots[i].owner])) {
                slots[i].packageFailed = true;
                slots[i].packageOutput = *why;
            }
        }
        // The test goals of the members that can run.
        std::set<std::string> runnable;
        for (auto i : who)
            if (!slots[i].packageFailed && slots[i].session >= 0)
                runnable.insert(slots[i].owner);
        test_bulk(tb, testOpts, [&](const mcpp::build::LinkUnit& lu) {
            return lu.kind == mcpp::build::LinkUnit::TestBinary
                && runnable.contains(lu.memberOf)
                && test_matches(lu, testOpts.filters);
        });
        if (!runnable.empty()) test_resolve_runner(tb, testOpts, json);
    }
    // The tests' own lines follow, as they always have.
    mcpp::build::progress::close();

    if (sessions.size() > 1) {
        std::vector<std::filesystem::path> dirs;
        for (auto& s : sessions) dirs.push_back(s->ctx->outputDir);
        publish_workspace_compile_commands(wsRoot, dirs, sessions.front()->ctx->plan.rootCompileDb);
    }

    // One record or line per group, before its first member's tests: the
    // members it built and the wall time of the build (member-selection design
    // D6). The time is the group's and not any member's, so it is stated once;
    // each member's summary names the group it waited for.
    for (std::size_t s = 0; s < sessions.size(); ++s) {
        auto& tb = *sessions[s];
        const auto& who = sessionMembers[s];
        if (json) {
            std::string list;
            for (auto i : who) {
                if (!list.empty()) list += ',';
                list += std::format("\"{}\"", mcpp::libs::json_fields::escaped(members[i].path));
            }
            std::println("{{\"group_build\":{{\"group\":{},\"members\":[{}],\"build_ms\":{}}}}}",
                         s, list, tb.buildMs);
            std::fflush(libc::stdout());
            continue;
        }
        std::string names;
        for (auto i : who) names += (names.empty() ? "" : ", ") + members[i].path;
        // The edges that took the build its time, for the question the per
        // member split used to answer: which member's link, and not its tests,
        // is slow.
        auto edges = ninja_edges_since(tb.ninjaLog, tb.logFrom);
        std::ranges::sort(edges, [](auto const& a, auto const& b) { return a.ms > b.ms; });
        std::string slowest;
        for (std::size_t k = 0; k < edges.size() && k < 3; ++k) {
            if (edges[k].ms < 1000) break;
            slowest += std::format("{}{} {:.1f}s", slowest.empty() ? "" : ", ",
                                   edges[k].output, static_cast<double>(edges[k].ms) / 1000.0);
        }
        mcpp::ui::status("Workspace", std::format(
            "{}built {} {} in {:.2f}s{}",
            sessions.size() > 1 ? std::format("group {}/{} ", s + 1, sessions.size())
                                : std::string{},
            who.size() == 1 ? "member" : "members", names,
            static_cast<double>(tb.buildMs) / 1000.0,
            slowest.empty() ? std::string{} : std::format("; slowest: {}", slowest)));
    }

    for (std::size_t i = 0; i < members.size(); ++i) {
        auto& m = members[i];
        auto& slot = slots[i];
        if (hooks.begin && !hooks.begin(i, m.path)) continue;
        TestRunSummary sum;
        int rc = 0;
        if (!slot.error.empty()) {
            mcpp::ui::error(slot.error);
            rc = 2;
        } else if (slot.noMatch) {
            if (json)
                std::println("{{\"error\":\"no-tests-matched\",\"filter\":\"{}\"}}",
                             mcpp::libs::json_fields::escaped(ts_select::text(testOpts.filters)));
            mcpp::ui::error(std::format("no tests match '{}'", ts_select::text(testOpts.filters)));
            rc = 2;
        } else if (!slot.note.empty()) {
            if (!json) std::println("{}", slot.note);
        } else if (slot.session >= 0) {
            auto& tb = *sessions[static_cast<std::size_t>(slot.session)];
            sum.buildGroup = slot.session;
            sum.buildMs = tb.buildMs;
            if (slot.packageFailed) {
                sum.packageError = true;
                sum.elapsedMs = tb.prepareMs + tb.buildMs;
                if (json)
                    std::println("{{\"error\":\"package\",\"member\":\"{}\",\"compile_output\":\"{}\"}}",
                                 mcpp::libs::json_fields::escaped(m.path), mcpp::libs::json_fields::escaped(slot.packageOutput));
                mcpp::ui::error(std::format(
                    "member '{}': its package did not build, so its tests did not run", m.path));
                if (!json && !slot.packageOutputShown) mcpp::ui::block(slot.packageOutput);
                rc = 1;
            } else {
                rc = test_run_member(tb, testOpts, passthrough, json, m.path, slot.owner,
                                     tb.prepareMs + tb.buildMs, sum);
            }
        }
        if (hooks.end) hooks.end(i, m.path, rc, sum);
    }
    return plans;
}

// `mcpp clean` driver.
// A tree removed, its files' bytes summed by the same walk that removes them
// (design 2026-12-06 §4.4): no second pass to say how much was freed. A link
// is removed, never followed. The first failure stops the walk.
//
// NAMES THAT TOGETHER ARE LONGER THAN ONE PATH (4096 bytes on Linux, 1024 on
// macOS; the tests of xfs leave such a tree). A directory whose path has grown
// long is renamed to a short one beside the root and removed after it, which no
// system and no C library limits.
static std::expected<void, std::string> remove_walk(const std::filesystem::path& dir, const std::filesystem::path& root,
                                                    std::vector<std::filesystem::path>& moved, std::uintmax_t& bytes) {
    constexpr std::size_t kLong = 512;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code sec;
        const auto status = it->symlink_status(sec);
        if (std::filesystem::is_directory(status)) {
            auto aside = root;
            aside += std::format(".gone-{}-{}", mcpp::invocation::process_id(), moved.size());
            if (it->path().native().size() - root.native().size() > kLong
                && (std::filesystem::rename(it->path(), aside, sec), !sec)) {
                moved.push_back(std::move(aside));
                continue;
            }
            if (auto below = remove_walk(it->path(), root, moved, bytes); !below) return below;
            continue;
        }
        const auto size = std::filesystem::is_regular_file(status) ? it->file_size(sec) : 0;
        if (!std::filesystem::remove(it->path(), sec) && sec)
            return std::unexpected(std::format("cannot remove {}: {}", it->path().generic_string(), sec.message()));
        bytes += size;
    }
    if (ec) return std::unexpected(std::format("cannot read {}: {}", dir.generic_string(), ec.message()));
    if (std::filesystem::remove(dir, ec); ec)
        return std::unexpected(std::format("cannot remove {}: {}", dir.generic_string(), ec.message()));
    return {};
}
std::expected<std::uintmax_t, std::string> remove_counted(const std::filesystem::path& dir) {
    std::uintmax_t bytes = 0;
    std::vector<std::filesystem::path> trees{dir};
    for (std::size_t i = 0; i < trees.size(); ++i)
        if (auto walked = remove_walk(std::filesystem::path(trees[i]), dir, trees, bytes); !walked)
            return std::unexpected(walked.error());
    return bytes;
}

export int clean_project(bool wipe_bmi) {
    auto root = mcpp::project::find_manifest_root(std::filesystem::current_path());
    if (!root) {
        mcpp::ui::error("not in an mcpp package\n  help: run it in a directory with mcpp.toml");
        return 2;
    }
    std::error_code ec;
    const auto target = *root / "target";
    if (!std::filesystem::exists(target, ec)) {
        mcpp::ui::done("Nothing to remove: there is no target/");
    } else {
        // Each configuration's compiler runs are retired first (§10.3 D); one a
        // build holds keeps target/ as it is.
        const auto configurations = mcpp::build::target_layout::configurations(target);
        for (const auto& dir : configurations)
            if (auto retired = mcpp::build::schedule::detach::retire_compiler_runs(dir); !retired) {
                mcpp::ui::error(retired.error());
                return 1;
            }
        // What a build program's `place_products` placed outside target/; the
        // record of it lies inside.
        const auto outside = mcpp::build::products::remove_placed(*root);
        for (auto const& file : outside.kept)
            mcpp::diag::note("clean", std::format("{} was changed since it was placed, and is kept", file.generic_string()));
        if (outside.files)
            mcpp::ui::done(std::format("Removed {} product{} placed outside target/", outside.files,
                                       outside.files == 1 ? "" : "s"));
        auto removed = remove_counted(target);
        if (!removed) {
            mcpp::ui::error(removed.error());
            return 1;
        }
        mcpp::ui::done("Removed target/", std::format("{} configuration{}, {}", configurations.size(),
                                                      configurations.size() == 1 ? "" : "s",
                                                      mcpp::bmi_cache::human_bytes(*removed)));
    }
    if (wipe_bmi) {
        const auto cache = mcpp::toolchain::default_cache_root();
        auto removed = std::filesystem::exists(cache, ec) ? remove_counted(cache) : std::uintmax_t{0};
        if (!removed) {
            mcpp::ui::error(removed.error());
            return 1;
        }
        mcpp::ui::done(std::format("Removed the build cache {}", cache.generic_string()), mcpp::bmi_cache::human_bytes(*removed));
    }
    return 0;
}

// `mcpp clean --stale` driver (#565).
//
// Every configuration builds in `target/.build/<key>/`, and a changed key opens
// a fresh directory while the old one is never touched again. "Current" is what
// target/.build_cache records: one entry per (target, profile) built recently,
// which is the set the fast paths and `mcpp run` still resolve to. Every other
// configuration's directory is a leftover from a configuration that no longer
// exists and can go without forcing a rebuild of anything that does. The
// products placed under `target/<target>/<profile>/` stay.
//
// Three deliberate limits, each erring toward deleting a directory that a
// rebuild can recreate rather than one that cannot:
//   * Entries are matched by the configuration's key, not by the absolute path
//     the record stores, so a moved checkout is not read as "everything is
//     stale".
//   * Only configurations' directories are visited
//     (mcpp.build.target_layout), those an earlier mcpp kept at
//     `target/<target>/<key>` included. The record is an 8-entry LRU
//     (`kBuildCacheMaxEntries`), so a project built across more (target,
//     profile) pairs than that loses its oldest entries. Such a directory reads
//     as unrecorded, and the age guard below is what decides it — which is the
//     intended answer, one rebuild of a configuration that has not been built
//     inside the window.
//   * The record keys on (target, profile) while the fingerprint also folds in
//     features; a `--no-cache` build writes no entry at all; and `mcpp test`
//     builds through run_tests, which never writes one. So an unrecorded
//     directory is not proof of staleness, and recomputing fingerprints here
//     is not an option (prepare_build resolves dependencies and may reach the
//     network; a clean command must not). The guard that costs nothing and
//     matches how `cache prune` already thinks: an unrecorded directory
//     written within `--older-than` (default one day) is kept — that is the
//     build somebody just ran. Older and unrecorded goes; the cost of being
//     wrong there is one rebuild of a configuration nobody has touched since.
//
// With no record at all there is nothing to compare against, and the command
// refuses rather than guess.
//
// A WORKSPACE builds at its root (workspace design 2026-09-29 §15), so the
// command acts on the workspace's `target/` from anywhere inside it, and it
// also removes the build directories each member held under its own
// `target/` before that: none of them is read by a workspace build. A
// member's `target/.build-mcpp/`, where its build program's outputs are, is
// kept.

// The lists of what a configuration's directory uses (`uses.list`): its own
// and each plan's, `plans/<key>/uses.list` (design 2026-11-27 §3.7.1).
std::vector<std::filesystem::path> uses_lists(const std::filesystem::path& fpDir) {
    std::vector<std::filesystem::path> out{fpDir / "uses.list"};
    std::error_code ec;
    for (std::filesystem::directory_iterator p(fpDir / "plans", ec), end; p != end; p.increment(ec))
        out.push_back(p->path() / "uses.list");
    return out;
}

// The package instances the plans of `lists` use.
std::set<std::string> instances_named(std::span<const std::filesystem::path> lists) {
    std::set<std::string> out;
    for (auto const& list : lists) out.insert_range(mcpp::build::uses_of(list, "instance"));
    return out;
}

// A PLAN WITH A DIRECTORY OF ITS OWN: `plans/<key>` of a configuration, and
// whether a recorded build names it. The configuration is told by its key, the
// last name of the recorded path, so a checkout that was moved keeps its plans.
struct PlanDir {
    std::filesystem::path dir;
    std::string           name;      // `plans/<key>`
    std::int64_t          age = 0;   // seconds since a build last used it: the time of its `uses.list`
    bool                  recorded = false;
};
std::vector<PlanDir> plan_dirs(const std::filesystem::path& fpDir, const std::vector<BuildCacheEntry>& records) {
    namespace fs = std::filesystem;
    std::vector<PlanDir> out;
    std::error_code ec;
    for (fs::directory_iterator p(fpDir / "plans", ec), end; p != end; p.increment(ec)) {
        std::error_code pec;
        if (!p->is_directory(pec) || pec) continue;
        PlanDir plan{.dir = p->path(), .name = "plans/" + p->path().filename().string()};
        auto used = fs::last_write_time(plan.dir / "uses.list", pec);
        if (pec) used = fs::last_write_time(plan.dir, pec);
        if (!pec) plan.age = std::chrono::duration_cast<std::chrono::seconds>(fs::file_time_type::clock::now() - used).count();
        plan.recorded = std::ranges::any_of(records, [&](const BuildCacheEntry& e) {
            return e.planState == plan.name && fs::path(e.outputDir).filename() == fpDir.filename();
        });
        out.push_back(std::move(plan));
    }
    std::ranges::sort(out, {}, &PlanDir::name);
    return out;
}

// Bytes as a table of sizes states them: in MiB, so that the rows compare.
mcpplibs::cliui::Text in_mib(std::uintmax_t bytes) {
    return {{std::format("{:.1f}", static_cast<double>(bytes) / (1024.0 * 1024.0))}};
}

// What a configuration holds of each package instance: its objects, BMIs and
// the days since a build last used it (design 2026-11-19 §11.1); and its plans.
void report_instances(mcpplibs::cliui::Rows& table, const std::string& configuration, const std::filesystem::path& fpDir,
                      const std::vector<BuildCacheEntry>& records) {
    using mcpp::bmi_cache::dir_size;
    using mcpplibs::cliui::Role;
    const auto now = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    const auto used = [](std::int64_t seconds, bool inUse) -> mcpplibs::cliui::Text {
        const auto days = seconds / 86400;
        return {{std::format("used {}{}", days == 0 ? "today" : std::format("{} day{} ago", days, days == 1 ? "" : "s"),
                             inUse ? ", in use" : ""), Role::Muted}};
    };
    const auto before = table.rows.size();
    const auto named = instances_named(uses_lists(fpDir));
    for (auto const& [dir, when] : mcpp::build::read_instances(fpDir)) {
        const auto obj = dir_size(fpDir / "obj" / std::filesystem::path(dir));
        std::uintmax_t bmi = 0;
        for (auto const* area : {"gcm.cache", "pcm.cache", "ifc.cache"})
            bmi += dir_size(fpDir / area / std::filesystem::path(dir));
        table.rows.push_back({.cells = {{{"obj/" + dir}}, in_mib(obj + bmi), in_mib(obj), in_mib(bmi), used(now - when, named.contains(dir))}});
    }
    for (auto const& plan : plan_dirs(fpDir, records))
        table.rows.push_back({.cells = {{{plan.name}}, in_mib(dir_size(plan.dir)), {}, {}, used(plan.age, plan.recorded)}});
    if (table.rows.size() > before)
        table.rows.insert(table.rows.begin() + static_cast<std::ptrdiff_t>(before), {.heading = configuration});
}

// `mcpp clean --report` (mcpp#874): where target/ holds its bytes. Per
// configuration directory, its objects, their split debug information, its BMIs
// and its products; then the
// configuration-independent `.build-mcpp` (build programs' groups, generated
// sources, dependencies' build-program copies). Removes nothing; `--stale
// --dry-run` says what of it is unused.
export int clean_report() {
    namespace fs = std::filesystem;
    auto root = mcpp::project::find_manifest_root(fs::current_path());
    if (!root) { mcpp::ui::error("not in an mcpp package"); return 2; }
    if (auto ws = mcpp::project::find_workspace_root(*root); !ws.empty()) root = ws;
    const fs::path target = *root / "target";
    std::error_code ec;
    if (!fs::exists(target, ec)) {
        mcpp::ui::concluded("There is no target/", {}, mcpplibs::cliui::Mark::None);
        return 0;
    }
    using mcpp::bmi_cache::dir_size;
    std::uintmax_t total = 0;
    // The split debug information (`.dwo`) is a column of its own and not
    // counted under obj (2026-11-12 §17, W3): it is what a profile's `debug`
    // decides.
    auto split_debug = [](const fs::path& dir) {
        std::uintmax_t n = 0;
        std::error_code wec;
        for (fs::recursive_directory_iterator it(dir, wec), end; !wec && it != end; it.increment(wec)) {
            std::error_code sec;
            if (it->path().extension() == ".dwo" && it->is_regular_file(sec)) n += it->file_size(sec);
        }
        return n;
    };
    using namespace mcpplibs::cliui;
    // The columns a narrow window is without, the greatest rank first: a row is a configuration at any width.
    constexpr auto size = [](int rank = 0) { return Column{.right = true, .rank = rank}; };
    // The configurations, each with the key that names its directory where the row has room for it; then what
    // each holds of the packages.
    Rows table{.columns = {{}, size(), size(1), size(2), size(3), size(4), {.overflow = Overflow::Cut, .rank = 5}},
               .header = {"in MiB", "total", "obj", "debug", "bmi", "bin", ""}};
    Rows parts{.columns = {{}, size(), size(1), size(2), {.rank = 3}}, .header = {"in MiB", "total", "obj", "bmi", ""}};
    const auto records = read_build_cache(*root);
    for (auto const& dir : mcpp::build::target_layout::configurations(target)) {
        const auto debug = split_debug(dir / "obj");
        const auto obj = dir_size(dir / "obj") - debug;
        const auto bmi = dir_size(dir / "gcm.cache") + dir_size(dir / "pcm.cache");
        const auto bin = dir_size(dir / "bin");
        const auto all = dir_size(dir);
        total += all;
        // What it was last built for, else the key that names it.
        const auto of = mcpp::build::products::built_for(dir);
        const auto key = dir.filename().string();
        const auto& name = of.empty() ? key : of;
        table.rows.push_back({.cells = {{{name}}, in_mib(all), in_mib(obj), in_mib(debug), in_mib(bmi), in_mib(bin),
                                        {{of.empty() ? std::string{} : key, Role::Muted}}}});
        report_instances(parts, name, dir, records);
    }
    const auto bm = target / ".build-mcpp";
    const auto whole = [&](std::string name, std::uintmax_t bytes) {
        table.rows.push_back({.cells = {{{std::move(name)}}, in_mib(bytes)}});
    };
    for (auto const* area : {"host", "out", "deps"}) {
        const auto n = dir_size(bm / area);
        total += n;
        whole(std::format(".build-mcpp/{}", area), n);
    }
    whole("target/", total);
    show(table, screen::Kind::Rows);
    if (!parts.rows.empty()) show(parts, screen::Kind::Rows);
    return 0;
}

// After a successful `mcpp build` or `mcpp test`, at most once a day per
// project (design 2026-10-31 §8.3): `clean --stale` with the window
// `[build] keep_days` (config.toml; default 3, 0 keeps all), said in one line.
// A configuration's evolution reuses its directory (§8.2), so what this finds
// is a configuration nobody built for that long.
export int clean_stale(bool dryRun, std::int64_t keepWithinSecs, bool quiet = false);
// `[build] keep_days` of config.toml (default 3): the one window of "recent"
// both the sweep after a build and `clean --stale` keep (mcpp#881). Zero or
// less: the sweep keeps everything; `clean --stale` reads it as the default.
export std::int64_t configured_keep_days() {
    namespace fs = std::filesystem;
    std::int64_t days = 3;
    std::error_code ec;
    const auto config = mcpp::home::root() / "config.toml";
    if (fs::exists(config, ec))
        if (auto doc = mcpp::libs::toml::parse_file(config, {.duplicates = mcpp::libs::toml::Duplicates::last}))
            days = doc->get_int("build.keep_days").value_or(days);
    return days;
}
// `[build] target_budget` (mcpp#874): the bytes a project's `target/` may hold,
// from the project's mcpp.toml (the workspace root's), else config.toml; none
// when neither states one. `"20GiB"`, `"500MiB"`, or a number of bytes.
std::optional<std::uintmax_t> target_budget(const std::filesystem::path& root) {
    for (auto const& file : {root / "mcpp.toml", mcpp::home::root() / "config.toml"}) {
        std::error_code ec;
        if (!std::filesystem::exists(file, ec)) continue;
        // config.toml as its load reads it (mcpp#1043); mcpp.toml as TOML 1.0 does.
        auto doc = mcpp::libs::toml::parse_file(file, {.duplicates = file.filename() == "config.toml"
                                                                          ? mcpp::libs::toml::Duplicates::last
                                                                          : mcpp::libs::toml::Duplicates::refuse});
        if (!doc) continue;
        if (auto v = doc->get_string("build.target_budget"))
            if (auto n = mcpp::bmi_cache::parse_size(*v)) return n;
    }
    return std::nullopt;
}

std::uintmax_t tree_bytes(const std::filesystem::path& dir) {
    std::uintmax_t total = 0;
    std::error_code ec;
    for (std::filesystem::recursive_directory_iterator it(dir, ec), end; it != end; it.increment(ec)) {
        std::error_code fe;
        if (it->is_regular_file(fe) && !it->is_symlink(fe)) total += it->file_size(fe);
    }
    return total;
}

// OVER BUDGET, AFTER EVERY BUILD: the directories no configuration uses go at
// once, whatever their age; if the ones in use still exceed the budget, the
// build says so and names the largest. Only when a budget is stated: the
// measurement walks target/.
void keep_target_budget(const std::filesystem::path& root) {
    namespace fs = std::filesystem;
    const auto budget = target_budget(root);
    std::error_code ec;
    if (!budget || !fs::is_directory(root / "target", ec)) return;
    if (tree_bytes(root / "target") <= *budget) return;
    clean_stale(false, 0, true);
    const auto now = tree_bytes(root / "target");
    if (now <= *budget) return;
    std::vector<std::pair<std::uintmax_t, std::string>> dirs;
    for (auto const& dir : mcpp::build::target_layout::configurations(root / "target"))
        dirs.emplace_back(tree_bytes(dir), dir.lexically_relative(root).generic_string());
    std::ranges::sort(dirs, std::greater{});
    std::string largest;
    for (std::size_t i = 0; i < dirs.size() && i < 3; ++i)
        largest += std::format("{}{} ({})", i ? ", " : "", dirs[i].second, mcpp::bmi_cache::human_bytes(dirs[i].first));
    mcpp::diag::warning("build", std::format(
        "target/ holds {}, over [build] target_budget = {}, in configurations still in use: {}",
        mcpp::bmi_cache::human_bytes(now), mcpp::bmi_cache::human_bytes(*budget), largest));
}

// ONE CONFIGURATION FOR EACH TARGET AND PROFILE (design 2026-12-28 §2.7): the
// configurations the product paths show stay, those the last build of each
// target and profile used, and every other one goes. `mcpp clean
// --keep-latest` applies it once; the relaxed level applies it after each
// build, to the directories a build declared for a target and profile. One a
// build holds is left as it is, and said.
export int keep_latest(const std::filesystem::path& root, bool afterBuild) {
    namespace fs = std::filesystem;
    const auto shown = mcpp::build::products::shown(root);
    if (shown.empty()) {
        if (!afterBuild) mcpp::ui::done("Nothing to remove: no build of this project has placed its products");
        return 0;
    }
    std::size_t removed = 0, held = 0;
    std::uintmax_t bytes = 0;
    for (auto const& dir : mcpp::build::target_layout::configurations(root / "target")) {
        if (shown.contains(dir.filename().string())) continue;
        if (afterBuild && mcpp::build::products::built_for(dir).empty()) continue;
        const auto name = dir.lexically_relative(root).generic_string();
        auto alone = mcpp::home::FileLock::try_acquire(dir, dirlock::kLockName);
        if (!alone) {
            ++held;
            mcpp::diag::note("clean", std::format("{} is kept: a build holds it", name));
            continue;
        }
        if (auto retired = mcpp::build::schedule::detach::retire_compiler_runs(dir); !retired) {
            mcpp::ui::error(retired.error());
            return 1;
        }
        const auto size = mcpp::bmi_cache::dir_size(dir);
        alone.reset();   // Windows removes no file that is open
        std::error_code ec;
        fs::remove_all(dir, ec);
        if (ec) {
            mcpp::ui::error(std::format("cannot remove {}: {}", name, ec.message()));
            return 1;
        }
        bytes += size;
        ++removed;
    }
    const auto directories = std::format("{} build director{}", removed, removed == 1 ? "y" : "ies");
    const auto size = mcpp::bmi_cache::human_bytes(bytes);
    if (removed && afterBuild)
        mcpp::ui::status("Swept", std::format("{} ({}); the last build of each target and profile is kept (reproducibility = \"relaxed\")",
                                              directories, size));
    else if (removed)
        mcpp::ui::done(std::format("Removed {}; the last build of each target and profile is kept", directories), size);
    else if (!afterBuild && !held)
        mcpp::ui::done("Nothing to remove: only the last build of each target and profile is there");
    return 0;
}

export void sweep_after_build() {
    namespace fs = std::filesystem;
    const std::int64_t days = configured_keep_days();
    std::error_code ec;
    auto root = mcpp::project::find_manifest_root(fs::current_path());
    if (!root) return;
    if (auto ws = mcpp::project::find_workspace_root(*root); !ws.empty()) root = ws;
    if (auto effective = mcpp::project::load_effective_manifest(*root);
        effective && mcpp::build::reproducibility::choose(effective->manifest)
                         == mcpp::build::reproducibility::Level::Relaxed)
        (void)keep_latest(*root, /*afterBuild=*/true);
    keep_target_budget(*root);
    if (days <= 0) return;
    const auto stamp = *root / "target" / ".mcpp-swept";
    if (fs::exists(stamp, ec)) {
        const auto age = std::chrono::duration_cast<std::chrono::hours>(
            fs::file_time_type::clock::now() - fs::last_write_time(stamp, ec)).count();
        if (!ec && age < 24) return;
    }
    if (!fs::is_directory(*root / "target", ec)) return;
    std::ofstream(stamp, std::ios::trunc) << "swept\n";
    clean_stale(false, days * 86400, true);
    // The build-cache entries the remaining configurations use are used today,
    // whether this build planned or replayed its graph (design 2026-10-31 §4.6).
    auto mark = [](const fs::path& list) {
        for (auto const& record : mcpp::build::uses_of(list, "cache")) mcpp::home::mark_used(record);
    };
    for (auto const& dir : mcpp::build::target_layout::configurations(*root / "target"))
        for (auto const& list : uses_lists(dir)) mark(list);
}

struct SweepCount {
    std::uintmax_t bytes = 0;
    std::size_t    removed = 0, failed = 0;
};

// THE PLANS OF ONE CONFIGURATION (mcpp#1159): a plan no recorded build names
// and none used within the window is removed. Its `uses.list` goes with it, so
// what only it used -- package instances, generated sources, build-cache
// entries -- is named by nothing. `swept` receives what is removed.
SweepCount sweep_plans(const std::filesystem::path& fpDir, const std::string& shown, bool dryRun,
                       std::int64_t keepWithinSecs, const std::vector<BuildCacheEntry>& records,
                       std::set<std::filesystem::path>& swept, const std::function<void(std::string_view, std::string_view)>& line) {
    SweepCount out;
    for (auto const& plan : plan_dirs(fpDir, records)) {
        if (plan.recorded || plan.age < keepWithinSecs) continue;
        const auto size = mcpp::bmi_cache::dir_size(plan.dir);
        std::error_code ec;
        if (!dryRun) std::filesystem::remove_all(plan.dir, ec);
        if (ec) {
            mcpp::ui::error(std::format("cannot remove {}/{}: {}", shown, plan.name, ec.message()));
            ++out.failed;
            continue;
        }
        line(std::format("{} {}/{}", dryRun ? "would remove" : "removed", shown, plan.name),
             std::format("{}; no build used this plan within the window", mcpp::bmi_cache::human_bytes(size)));
        swept.insert(plan.dir);
        out.bytes += size;
        ++out.removed;
    }
    return out;
}

// THE PACKAGE INSTANCES OF ONE CONFIGURATION (design 2026-11-19 §11.1): an
// instance no build has used within the window -- its objects below
// `obj/<package>/<digest>/` and its BMIs below the BMI directory -- is
// removed, and its line leaves `instances.tsv`. The window is the one the
// configurations are kept by; what a plan that is kept uses (`named`) is kept
// whatever the window.
SweepCount sweep_instances(const std::filesystem::path& fpDir, const std::string& shown, bool dryRun,
                           std::int64_t keepWithinSecs, const std::set<std::string>& named,
                           const std::function<void(std::string_view, std::string_view)>& line) {
    namespace fs = std::filesystem;
    SweepCount out;
    auto instances = mcpp::build::read_instances(fpDir);
    const auto now = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    bool changed = false;
    for (auto it = instances.begin(); it != instances.end();) {
        if (named.contains(it->first) || now - it->second < keepWithinSecs) { ++it; continue; }
        std::uintmax_t size = 0;
        std::error_code rec;
        for (auto const* area : {"obj", "gcm.cache", "pcm.cache", "ifc.cache"}) {
            const auto dir = fpDir / area / fs::path(it->first);
            size += mcpp::bmi_cache::dir_size(dir);
            if (!dryRun) fs::remove_all(dir, rec);
        }
        if (rec) {
            mcpp::ui::error(std::format("cannot remove {}/obj/{}: {}", shown, it->first, rec.message()));
            ++out.failed;
            ++it;
            continue;
        }
        line(std::format("{} {}/obj/{}", dryRun ? "would remove" : "removed", shown, it->first),
             std::format("{}; no build used this instance within the window", mcpp::bmi_cache::human_bytes(size)));
        out.bytes += size;
        ++out.removed;
        if (dryRun) { ++it; continue; }
        it = instances.erase(it);
        changed = true;
    }
    if (changed) mcpp::build::write_instances(fpDir, instances);
    return out;
}

export int clean_stale(bool dryRun, std::int64_t keepWithinSecs, bool quiet) {
    // Quiet: the sweep after a build (design 2026-10-31 §8.3) says one line
    // when it removed something, and nothing about what it kept.
    auto line = [quiet](std::string_view sentence, std::string_view why) {
        using mcpplibs::cliui::Mark;
        if (!quiet) mcpp::ui::concluded(sentence, why, sentence.starts_with("removed ") ? Mark::Done : Mark::None);
    };
    namespace fs = std::filesystem;
    auto root = mcpp::project::find_manifest_root(fs::current_path());
    if (!root) { mcpp::ui::error("not in an mcpp package"); return 2; }
    std::vector<fs::path> memberDirs;
    {
        auto m = mcpp::manifest::load(*root / "mcpp.toml", {.insideWorkspace = true});
        if (m && !m->workspace.present) {
            if (auto ws = mcpp::project::find_workspace_root(*root); !ws.empty()) {
                root = ws;
                m = mcpp::manifest::load(*root / "mcpp.toml");
            }
        }
        if (m && m->workspace.present)
            for (auto const& mp : m->workspace.members) memberDirs.push_back(*root / mp);
    }
    const fs::path target = *root / "target";

    // The keys of the configurations a recorded build names.
    std::set<std::string> current;
    const auto records = read_build_cache(*root);
    for (const auto& e : records) {
        // BOTH NAMES WHEN THEY DISAGREE. try_fast_build refuses an entry whose
        // `fingerprint` is not its outputDir's basename (its P1 check). Here the
        // safe reading of the same disagreement is to protect whichever
        // directory either name points at: only one of them can exist, and the
        // other costs nothing to name.
        for (const std::string& fp : {e.fingerprint, fs::path(e.outputDir).filename().string()})
            if (!fp.empty()) current.insert(fp);
    }
    if (current.empty()) {
        if (quiet) return 0;
        std::error_code ec;
        if (!fs::exists(target, ec)) {
            mcpp::ui::done("Nothing to remove: there is no target/");
            return 0;
        }
        mcpp::ui::error(std::format("no build is recorded in {}, so none is known to be current\n"
                                    "  help: `mcpp build` records one", (*root / kBuildCacheFile).string()));
        return 2;
    }

    std::uintmax_t bytes = 0;
    // `kept': unrecorded directories left because they are newer than the
    // window. Counted apart, so that the summary is true when it kept one
    // (mcpp#881): it had said every directory was recorded as current under a
    // line that had just said one was not.
    std::size_t removed = 0, failed = 0, kept = 0;
    std::set<fs::path> swept;   // removed, or would be under --dry-run
    const auto live_lists = [&](const fs::path& fpDir) {
        auto lists = uses_lists(fpDir);
        std::erase_if(lists, [&](const fs::path& list) { return swept.contains(list.parent_path()); });
        return lists;
    };
    for (auto const& dir : mcpp::build::target_layout::configurations(target)) {
        std::error_code fec;
        const auto shown = dir.lexically_relative(*root).generic_string();
        if (current.contains(dir.filename().string())) {
            // A current configuration keeps its directory; the plans and
            // package instances no build uses go. It is changed holding it
            // alone (SPEC-011 §2 clause 9): one a build holds is left as it
            // is, and the next sweep asks again.
            std::optional<mcpp::home::FileLock> alone;
            if (!dryRun && !(alone = mcpp::home::FileLock::try_acquire(dir, dirlock::kLockName))) {
                line(std::format("kept {}", shown), "a build holds it");
                continue;
            }
            const auto plans = sweep_plans(dir, shown, dryRun, keepWithinSecs, records, swept, line);
            const auto instances = sweep_instances(dir, shown, dryRun, keepWithinSecs,
                                                   instances_named(live_lists(dir)), line);
            for (auto const& count : {plans, instances}) {
                bytes += count.bytes;
                removed += count.removed;
                failed += count.failed;
            }
            continue;
        }
        // build.ninja is rewritten by every build; the directory's own
        // mtime only moves when an entry is added or removed.
        const auto stamp = dir / "build.ninja";
        const auto written = fs::last_write_time(fs::exists(stamp, fec) ? stamp : dir, fec);
        if (!fec) {
            const auto age = std::chrono::duration_cast<std::chrono::seconds>(
                fs::file_time_type::clock::now() - written).count();
            if (age < keepWithinSecs) {
                const std::string ago = age < 3600 ? std::format("{}m", std::max<std::int64_t>(age / 60, 1))
                                      : age < 86400 ? std::format("{}h", age / 3600)
                                                    : std::format("{}d", age / 86400);
                line(std::format("kept {}", shown), std::format("not in the record, but written {} ago; see --older-than", ago));
                ++kept;
                continue;
            }
        }
        const auto size = mcpp::bmi_cache::dir_size(dir);
        if (!dryRun)
            if (auto retired = mcpp::build::schedule::detach::retire_compiler_runs(dir); !retired) {
                mcpp::ui::error(retired.error());
                ++failed;
                continue;
            }
        swept.insert(dir);
        if (dryRun) {
            line(std::format("would remove {}", shown), mcpp::bmi_cache::human_bytes(size));
        } else {
            std::error_code rec;
            fs::remove_all(dir, rec);
            if (rec) {
                mcpp::ui::error(std::format("cannot remove {}: {}", shown, rec.message()));
                ++failed;
                continue;
            }
            line(std::format("removed {}", shown), mcpp::bmi_cache::human_bytes(size));
        }
        bytes += size;
        ++removed;
    }

    // The members' own build directories from before the workspace was the
    // unit of build: `<member>/target/<triple>/<key>/`.
    // Not the sweep after a build, which collects only by age; and never the
    // workspace's own directory, which a rooted workspace lists as `"."`.
    for (auto const& memberDir : memberDirs) {
        if (quiet) break;
        std::error_code mec;
        if (fs::equivalent(memberDir, *root, mec)) continue;
        const auto memberTarget = memberDir / "target";
        if (!fs::is_directory(memberTarget, mec)) continue;
        for (auto const& dir : mcpp::build::target_layout::configurations(memberTarget)) {
            const std::string shown = dir.lexically_relative(*root).generic_string();
            const auto size = mcpp::bmi_cache::dir_size(dir);
            if (dryRun) {
                line(std::format("would remove {}", shown),
                     std::format("{}; the workspace builds in {}", mcpp::bmi_cache::human_bytes(size), target.string()));
            } else {
                std::error_code rec;
                fs::remove_all(dir, rec);
                if (rec) {
                    mcpp::ui::error(std::format("cannot remove {}: {}", shown, rec.message()));
                    ++failed;
                    continue;
                }
                line(std::format("removed {}", shown),
                     std::format("{}; the workspace builds in {}", mcpp::bmi_cache::human_bytes(size), target.string()));
            }
            bytes += size;
            ++removed;
        }
    }

    // WHAT THE CONFIGURATIONS USE BESIDE THEIR DIRECTORIES (mcpp#874): the
    // generated sources of `.build-mcpp/out/<hash>` and the build programs'
    // `.build-mcpp/host/<group>`. Each fingerprint directory names what it
    // used (`uses.list`); one that is kept keeps what it names, recorded or
    // not, since `mcpp test` builds without a record entry. With no list
    // anywhere -- directories an earlier release wrote -- nothing is known to
    // be unused and nothing here is removed.
    std::set<std::string> usedOut, usedHost;
    bool usesKnown = false;
    auto readList = [&](const fs::path& list) {
        std::error_code lec;
        if (!fs::is_regular_file(list, lec)) return;
        usesKnown = true;
        usedOut.insert_range(mcpp::build::uses_of(list, "out"));
        usedHost.insert_range(mcpp::build::uses_of(list, "host"));
    };
    auto readUses = [&](const fs::path& fpDir) {
        if (swept.contains(fpDir)) return;
        for (auto const& list : live_lists(fpDir)) readList(list);
    };
    for (auto const& dir : mcpp::build::target_layout::configurations(target)) readUses(dir);
    auto collect = [&](const fs::path& dir, const std::string& shown) {
        std::error_code aec;
        const auto age = std::chrono::duration_cast<std::chrono::seconds>(
            fs::file_time_type::clock::now() - fs::last_write_time(dir, aec)).count();
        if (!aec && age < keepWithinSecs) {
            line(std::format("kept {}", shown), "used by no configuration, but written recently; see --older-than");
            ++kept;
            return;
        }
        const auto size = mcpp::bmi_cache::dir_size(dir);
        if (!dryRun) {
            std::error_code rec;
            fs::remove_all(dir, rec);
            if (rec) {
                mcpp::ui::error(std::format("cannot remove {}: {}", shown, rec.message()));
                ++failed;
                return;
            }
        }
        line(std::format("{} {}", dryRun ? "would remove" : "removed", shown),
             std::format("{}; used by no configuration", mcpp::bmi_cache::human_bytes(size)));
        bytes += size;
        ++removed;
    };
    if (usesKnown) {
        std::vector<fs::path> bases{*root};
        bases.insert(bases.end(), memberDirs.begin(), memberDirs.end());
        for (auto const& base : bases) {
            std::error_code oec;
            for (fs::directory_iterator o(base / "target" / ".build-mcpp" / "out", oec), end; o != end;
                 o.increment(oec))
                if (!usedOut.contains(o->path().filename().string()))
                    collect(o->path(), o->path().lexically_relative(*root).generic_string());
        }
        // A group the build programs' graph needed is `<group>.<depth>`, kept
        // with its group; `digests` is the shared source-digest cache.
        std::error_code hec;
        for (fs::directory_iterator h(target / ".build-mcpp" / "host", hec), end; h != end;
             h.increment(hec)) {
            const auto name = h->path().filename().string();
            if (name == "digests" || !h->is_directory()) continue;
            if (!usedHost.contains(name.substr(0, name.find('.'))))
                collect(h->path(), h->path().lexically_relative(*root).generic_string());
        }
    } else {
        if (!quiet)
            mcpp::diag::note("build/directories", "no build directory names what it uses (built by an earlier release); "
                           "`.build-mcpp/out` and `.build-mcpp/host` are left as they are");
    }

    const auto window = [&] {
        return keepWithinSecs % 86400 == 0 ? std::format("{}d", keepWithinSecs / 86400)
             : keepWithinSecs % 3600 == 0  ? std::format("{}h", keepWithinSecs / 3600)
                                           : std::format("{}s", keepWithinSecs);
    };
    if (removed == 0 && failed == 0 && kept == 0) {
        line(std::format("Nothing stale under {}: every configuration is recorded as current{}",
                         target.string(), usesKnown
                             ? ", and every generated-source and build-program directory is in use" : ""), {});
    } else if (removed == 0 && failed == 0) {
        line(std::format("Nothing removed under {}: {} director{} not in use kept, written within "
                         "the last {} (--older-than); every other directory is in use",
                         target.string(), kept, kept == 1 ? "y" : "ies", window()), {});
    } else {
        if (quiet)
            mcpp::ui::status("Swept", keepWithinSecs == 0
                ? std::format("{} build director{} no configuration uses ({}; over [build] target_budget)",
                              removed, removed == 1 ? "y" : "ies", mcpp::bmi_cache::human_bytes(bytes))
                : std::format("{} build director{} no configuration used for {} days ({}; [build] keep_days in config.toml)",
                              removed, removed == 1 ? "y" : "ies", keepWithinSecs / 86400, mcpp::bmi_cache::human_bytes(bytes)));
        if (!quiet)
            mcpp::ui::done(std::format("{} {} stale director{}", dryRun ? "Would remove" : "Removed", removed, removed == 1 ? "y" : "ies"),
                           std::format("{}{}", mcpp::bmi_cache::human_bytes(bytes),
                                       kept ? std::format("; {} kept (--older-than)", kept) : std::string{}));
    }
    return failed ? 1 : 0;
}

} // namespace mcpp::build
