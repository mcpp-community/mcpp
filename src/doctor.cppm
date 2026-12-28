// mcpp.doctor — diagnostics + self-maintenance: environment report,
// health checks, resolution explanation (why), error-code explanations,
// sandbox init/reset, and xlings mirror configuration.
// Bodies moved verbatim from the CLI layer. Zero behavior change.

export module mcpp.doctor;

import std;
import nlohmann.json;
import mcpp.pm.index_refresh;   // staleness_note for `mcpp why deps`
import mcpp.ui;

namespace mcpp::doctor {

// Parse the RUNPATH/RPATH search dirs out of a `readelf -d <binary>` dump.
// readelf prints (one per DT_RUNPATH / DT_RPATH dynamic entry):
//   0x...001d (RUNPATH)  Library runpath: [/a/lib:/b/lib:...]
//   0x...000f (RPATH)    Library rpath:   [/a/lib:/b/lib:...]
// We pull the text inside the [...] and split on ':'. Exported so it can be
// unit-tested without spawning a process. Empty entries are dropped.
export std::vector<std::string> parse_readelf_runpath(std::string_view dump);

// A frozen copy of the BUILD MACHINE's own libc header, found in a GCC
// payload's `include-fixed`.
//
// GCC's `fixincludes` step runs once, at BUILD time, against whatever glibc
// happened to be on the machine that produced the payload, and writes the
// edited copy into `lib/gcc/<triple>/<version>/include-fixed` — which
// `-idirafter` (mcpp's own C-library search order) puts AHEAD of the
// realised glibc every project actually builds against. A header the
// payload should never have needed to fix (glibc moved on since) is a
// stale, frozen snapshot sitting in front of the one mcpp resolved, and
// mcpp#687 was `<mutex>`/`<memory>` breaking against it.
export struct FixincludesFinding {
    std::filesystem::path file;     // relative to `payloadRoot`
    std::string           source;   // the banner's own path, or empty if unparsed
};

// Scan one installed toolchain payload for fixincludes-frozen headers.
//
// PURE AND PAYLOAD-ROOT SCOPED, so a unit test can point it at a synthetic
// directory tree instead of the real registry (`tests/unit/
// test_doctor_fixincludes.cpp`), and `doctor_report` below is its one real
// caller. `payloadRoot` is a version directory (e.g. `<registry>/data/xpkgs/
// xim-x-gcc/13.3.0`) — not the whole payload store — so the same function
// scans a native, a musl-gcc, or a cross-gcc payload alike; the directory
// SHAPE (`lib/gcc/<triple>/<version>/include-fixed`) is a GCC-family
// constant this does not need to be told.
//
// THE FIRST ~2 KiB IS ENOUGH. fixincludes writes its banner as the file's
// very first comment, before the copyright notice it also carries — reading
// a bounded prefix instead of the whole file keeps this cheap to run over
// an entire registry, and a header that legitimately mentions the phrase
// past that point (none does; it is fixincludes' own wording) is not this
// function's concern.
export std::vector<FixincludesFinding>
find_fixincludes_banners(const std::filesystem::path& payloadRoot);

// `mcpp self env`.
export int env_report();

// `mcpp self doctor`.
export int doctor_report();

// `mcpp why [topic]` / `mcpp resolve --explain`.

// What a question of `why` states about the build it asks about: each decides the
// answer, so every topic resolves with them. `--toolchain`, `--sysroot` and the
// platforms reach the preparation by the environment, for every command.
export struct WhyRequest {
    std::string target;     // --target; empty: the project's default
    std::string profile;    // --profile; empty: the project's default
    std::string features;   // --features
};

export int why_toolchain_json(const WhyRequest& request, std::string_view tcSpec);

export int why_sources_json(std::string_view topic, std::string_view subject,
                            const WhyRequest& request);

// ── `mcpp why build-programs` and `mcpp why compat` (mcpp#797) ───────────

// `mcpp why target|flags|platform --format json`.
export int why_target_or_flags_json(std::string_view topic, const WhyRequest& request,
                                    std::string_view unit);

// `mcpp why build-programs|compat|features --format json`: a record the
// preparation wrote, read back.
export int why_records_json(std::string_view topic, const WhyRequest& request);

export int why_report(const std::string& topic, const WhyRequest& request,
                      const std::string& subject = {});

// ─── M6.1: `mcpp self ...` — about mcpp itself ──────────────────────────
//
// `self` is declared as a parent subcommand on the top-level App with
// nested `doctor / env / version / explain` subcommands. Each nested
// subcommand has its own action; these helpers wrap the bodies so we
// can share `cmd_doctor` / `cmd_env` between top-level and `mcpp self`.

// `mcpp self init [--force]`.
// `provider` ("builtin" or "xlings") and `xlingsHome` change the home's provider (design
// 2026-12-18 D22): stated for this run and recorded in config.toml. "builtin" asks nothing of the
// machine's xlings; "xlings" without a home reuses the one the decision at initialization finds.
export int self_init(bool force, std::string_view target = {}, std::string_view provider = {},
                     std::string_view xlingsHome = {});

// `mcpp self store dedupe [--apply]` (design 2026-10-16 §8.5): the payloads
// this home installed itself that an upstream has the same of -- namespace,
// name, version and revision, complete there -- listed; with --apply each is
// replaced by a link to the upstream's, atomically, one at a time.
export int store_dedupe(bool apply);

// `mcpp self config [--mirror CN|GLOBAL]` (mirror = raw option value).
// `--cache-unused-days` and `--keep-days` (design 2026-10-31 §4.6, §8.4): the
// retention of the shared build cache and of a project's build directories,
// in config.toml. Negative values are refused; 0 keeps everything.
// `--cache-max-size` (mcpp#1153): what the build cache may occupy; 0, no limit.
// `--update-notice true|false`: `[notices] update` (design 2026-12-18 §5.15).
// `confirmed` (`-y`): a change of the mirror of the machine's xlings asks nothing.
export int self_config(std::string mirror, std::optional<std::int64_t> cacheUnusedDays = {},
                       std::optional<std::int64_t> keepDays = {}, bool json = false,
                       std::optional<bool> updateNotice = {}, bool confirmed = false,
                       std::optional<std::string> cacheMaxSize = {});

} // namespace mcpp::doctor

module :private;

import mcpplibs.mwrap.libc;
import mcpp.build.program_protocol;
import mcpp.source_kind;
import mcpp.manifest;
import mcpp.bmi_cache.maintenance;
import mcpp.build.prepare;
import mcpp.build.refusal;
import mcpp.targetside;
import mcpp.wire;
import mcpp.build.plan;
import mcpp.build.flag_origins;
import mcpp.build.runtime_validation;
import mcpp.config;
import mcpp.fallback.probe_sysroot;
import mcpp.fetcher.progress;
import mcpp.home;
import mcpplibs.os.platform;
import mcpplibs.os.windows;
import mcpp.toolchain.platform;
import mcpp.invocation;
import mcpp.libs.toml;
import mcpp.provider.decision;
import mcpp.run;
import mcpp.home.files;
import mcpp.runtime.elf;
import mcpp.pm.index_contract;  // the floor each index declares
import mcpp.version;            // MCPP_VERSION, compared with each floor
import mcpp.upgrade;            // the update command every diagnostic names
import mcpp.project;
import mcpp.toolchain.detect;
import mcpp.toolchain.msvc;
import mcpp.toolchain.registry;
import mcpp.toolchain.linkmodel;
import mcpp.toolchain.stdmod;
import mcpp.toolchain.abi;
import mcpp.diag;
import mcpp.provider;
import mcpp.provider.select;
import mcpp.provider.network;
import mcpp.ui.terminal;
import mcpplibs.os.fs;

namespace libc = mcpplibs::mwrap::libc::macros;

namespace mcpp::doctor {

std::vector<std::string> parse_readelf_runpath(std::string_view dump) {
    std::vector<std::string> out;
    std::size_t pos = 0;
    while (pos < dump.size()) {
        auto nl = dump.find('\n', pos);
        std::string_view line = dump.substr(pos, nl == std::string_view::npos
            ? std::string_view::npos : nl - pos);
        pos = (nl == std::string_view::npos) ? dump.size() : nl + 1;

        if (line.find("(RUNPATH)") == std::string_view::npos
            && line.find("(RPATH)") == std::string_view::npos)
            continue;
        auto lb = line.find('[');
        auto rb = line.find(']', lb == std::string_view::npos ? 0 : lb);
        if (lb == std::string_view::npos || rb == std::string_view::npos || rb <= lb + 1)
            continue;
        std::string_view body = line.substr(lb + 1, rb - lb - 1);
        std::size_t s = 0;
        while (s <= body.size()) {
            auto c = body.find(':', s);
            std::string_view tok = body.substr(s, c == std::string_view::npos
                ? std::string_view::npos : c - s);
            if (!tok.empty()) out.emplace_back(tok);
            if (c == std::string_view::npos) break;
            s = c + 1;
        }
    }
    return out;
}

std::vector<FixincludesFinding>
find_fixincludes_banners(const std::filesystem::path& payloadRoot) {
    constexpr std::string_view kBanner = "auto-edited by fixincludes";
    constexpr std::size_t      kHeadBytes = 2048;

    std::vector<FixincludesFinding> out;
    std::error_code ec;
    for (auto it = std::filesystem::recursive_directory_iterator(
             payloadRoot, std::filesystem::directory_options::skip_permission_denied, ec);
         !ec && it != std::filesystem::recursive_directory_iterator{};
         it.increment(ec)) {
        std::error_code isDirEc;
        if (!it->is_directory(isDirEc) || isDirEc) continue;
        if (it->path().filename() != "include-fixed") continue;

        std::error_code innerEc;
        for (auto& fe : std::filesystem::directory_iterator(it->path(), innerEc)) {
            std::error_code isFileEc;
            if (innerEc || !fe.is_regular_file(isFileEc) || isFileEc) continue;

            std::ifstream in(fe.path(), std::ios::binary);
            if (!in) continue;
            std::string head(kHeadBytes, '\0');
            in.read(head.data(), static_cast<std::streamsize>(head.size()));
            head.resize(static_cast<std::size_t>(std::max<std::streamoff>(in.gcount(), 0)));

            auto pos = head.find(kBanner);
            if (pos == std::string::npos) continue;

            FixincludesFinding f;
            std::error_code relEc;
            f.file = std::filesystem::relative(fe.path(), payloadRoot, relEc);
            if (relEc || f.file.empty()) f.file = fe.path();

            // The banner's shape (see the fixture in the unit test and the
            // real payloads under xim-x-gcc):
            //     It has been auto-edited by fixincludes from:
            //         "/quoted/source/path"
            // The source is the first double-quoted span after the banner.
            if (auto q1 = head.find('"', pos); q1 != std::string::npos)
                if (auto q2 = head.find('"', q1 + 1); q2 != std::string::npos)
                    f.source = head.substr(q1 + 1, q2 - q1 - 1);

            out.push_back(std::move(f));
        }
    }
    std::ranges::sort(out, {}, [](auto const& f) { return f.file.string(); });
    return out;
}

namespace {
void report_home(const mcpp::config::GlobalConfig& cfg) {
    const auto home = mcpp::home::selection();
    mcpp::ui::status("Home", mcpp::home::spelling(home.effective));
    if (home.redirected) {
        mcpp::ui::status("Original", std::format("{} ({})", mcpp::home::spelling(home.original), home.source));
        mcpp::ui::status("Locator", mcpp::home::spelling(home.original / "home.toml"));
    }
    if (!home.previous.empty() && home.previous != home.effective
        && mcpp::home::initialized(home.previous)) {
        const bool upstream = std::ranges::find(cfg.upstreams, home.previous) != cfg.upstreams.end();
        mcpp::ui::status("Previous", std::format("{} ({})", mcpp::home::spelling(home.previous),
            upstream ? "retained; reused as an upstream" : "data retained; not migrated"));
    }
}
}

int env_report() {
    auto cfg = mcpp::config::load_or_init(true, {}, {}, mcpp::config::Initialization::ReadOnly);

    if (!cfg) { mcpp::ui::error(cfg.error().message); return 4; }

    // The home's narration first, then the report (as `self config` does).
    report_home(*cfg);
    mcpp::config::print_env(*cfg);
    const auto row = [](std::string_view key, std::string_view value) { mcpp::ui::report_row(key, value, 20, 2); };
    mcpp::ui::report_heading("Toolchain:");
    row("default toolchain", mcpp::config::default_toolchain_line(*cfg));
    auto tc = mcpp::toolchain::detect();
    if (tc) {
        row("toolchain", tc->label());
        row("std module src", tc->stdModuleSource.string());
    } else {
        row("toolchain", std::format("none ({})", tc.error().message));
    }
    return 0;
}

int doctor_report() {
    int warns = 0, errors = 0;
    auto ok    = [](std::string_view m) { mcpp::ui::status("ok", m); };
    auto warn = [&](std::string_view m) { mcpp::diag::warning("doctor", m); ++warns; };
    auto err   = [&](std::string_view m) { mcpp::ui::error(m);   ++errors; };

    auto cfg = mcpp::config::load_or_init(true, {}, {}, mcpp::config::Initialization::ReadOnly);
    if (cfg) {
        report_home(*cfg);
        if (mcpp::config::report_network(*cfg)) ++warns;
        const auto provider = mcpp::provider::open(mcpp::config::make_xlings_env(*cfg));
        mcpp::ui::status("Mirror", mcpp::config::describe_mirror(cfg->xlingsHome(), provider->mirror()));
    }

    // ONE PREPARE, READ-ONLY, AND THE SECTIONS BELOW REPORT ON IT (design
    // 2026-10-17 D7).
    //
    // doctor ran a full `prepare_build` for its runtime-capabilities line and
    // reported the PATH compiler as "the toolchain". On a user's home whose
    // llvm replacement failed on every build, doctor started the same
    // replacement (22-45 s), called its failure "run inside a package" while
    // the user was in one, and printed `ok` for `~/.xlings/.../g++`, a
    // compiler no build there used. A diagnosis that changes what it
    // diagnoses, and reports something else, is two defects.
    //
    // Offline for the call: nothing is downloaded, installed or replaced, so
    // a build that would install first is reported as exactly that. Planned
    // to describe, not to build (`PrepareIntent::Describe`, as `mcpp emit build-database`
    // plans): the std module is described rather than compiled, generated
    // files are compared rather than written, and the lock this planning
    // produces goes to a scratch directory, not the project.
    const bool inPackage = mcpp::project::find_manifest_root(std::filesystem::current_path()).has_value();
    bool prepareWouldInstall = false;
    auto pctx = [&]() -> decltype(mcpp::build::prepare_build(false)) {
        if (!inPackage) return std::unexpected(std::string("not inside a package"));
        mcpp::invocation::ScopedEnv offline("MCPP_OFFLINE", "1");
        // No archive directory either: offline with one, a run installs from
        // it, and the doctor installs nothing.
        mcpp::invocation::ScopedEnv archives("MCPP_ARCHIVES", "");
        const bool wasQuiet = mcpp::ui::is_quiet();
        mcpp::ui::set_quiet(true);
        (void)mcpp::build::refusal::take();
        mcpp::build::BuildOverrides ov;
        ov.intent = mcpp::build::PrepareIntent::Describe;
        std::error_code tec;
        ov.work_dir = std::filesystem::temp_directory_path(tec)
            / std::format("mcpp-doctor-{}", std::chrono::steady_clock::now().time_since_epoch().count());
        auto r = mcpp::build::prepare_build(/*print_fingerprint=*/false, /*includeDevDeps=*/false, {}, ov);
        std::filesystem::remove_all(ov.work_dir, tec);
        prepareWouldInstall = !r && mcpp::build::refusal::take()
            == mcpp::build::refusal::Code::OfflineDownloadRequired;
        mcpp::ui::set_quiet(wasQuiet);
        return r;
    }();
    const auto first_line = [](std::string_view text) {
        return std::string(text.substr(0, text.find('\n')));
    };

    // What the provider says of the payload a compiler is in: its packaging
    // against the index (D1/D6). Nothing for a compiler outside mcpp's store.
    const auto report_payload = [&](const std::filesystem::path& compiler) {
        if (!cfg) return;
        const auto entry = mcpp::provider::layout().entry_of(compiler);
        if (entry.dir.empty()) return;
        const std::array<mcpp::provider::PackageRef, 1> refs{{{entry.ns, entry.name, entry.version}}};
        const auto st = mcpp::provider::open(mcpp::config::make_xlings_env(*cfg))->status(refs);
        if (st.size() != 1 || !st[0].error.empty()) return;
        const auto& s0 = st[0];
        if (!s0.complete)
            err(std::format("payload {}@{} is incomplete; the next build reinstalls it", s0.name, s0.version));
        else if (s0.current)
            ok(std::format("payload {}@{}, packaging revision {} (current)", s0.name, s0.version,
                           s0.installedRevision < 0 ? 0 : s0.installedRevision));
        else if (s0.usable)
            ok(std::format("payload {}  (builds keep it; `mcpp toolchain install` takes the new one)",
                           mcpp::provider::describe_currency(s0)));
        else
            warn(std::format("payload {}", mcpp::provider::describe_currency(s0)));
    };

    mcpp::ui::status("Checking", "toolchain");
    std::optional<mcpp::toolchain::Toolchain> tc;
    if (pctx) {
        tc = pctx->tc;
        ok(std::format("{} at {} (what a build here uses)", tc->label(), tc->binaryPath.string()));
        report_payload(tc->binaryPath);
    } else if (inPackage) {
        if (prepareWouldInstall)
            warn(std::format("a build here installs or replaces packages first: {}",
                             first_line(pctx.error())));
        else
            err(std::format("a build here fails before it compiles: {}", first_line(pctx.error())));
    } else if (cfg) {
        // Outside a package: the configured default, as `mcpp new && mcpp
        // build` would resolve it.
        const auto spec = cfg->defaultToolchain;
        auto parsed = mcpp::toolchain::parse_toolchain_spec(spec);
        if (spec.empty()) {
            ok("no default toolchain configured (the first build installs one)");
        } else if (!parsed) {
            err(std::format("the configured default toolchain '{}' does not parse", spec));
        } else {
            auto pkg = mcpp::toolchain::to_xim_package(*parsed);
            auto dir = mcpp::provider::open(mcpp::config::make_xlings_env(*cfg))->pinned(pkg.ximName, pkg.ximVersion);
            auto frontend = mcpp::toolchain::payload_frontend(dir, pkg);
            std::error_code fec;
            if (frontend && !frontend->empty() && std::filesystem::exists(*frontend, fec)) {
                if (auto detected = mcpp::toolchain::detect(*frontend)) {
                    tc = *detected;
                    ok(std::format("{} at {} (the configured default)", tc->label(), tc->binaryPath.string()));
                } else {
                    err(std::format("the configured default {} does not run: {}", spec,
                                    detected.error().message));
                }
                report_payload(*frontend);
            } else {
                warn(std::format("the configured default {} is not installed (the first build installs it)", spec));
            }
        }
    }

    // mcpp's package home, as the provider reads it (X3): records that point
    // at nothing are dropped by the next install; the rest needs the
    // provider's own repair, run in that home.
    if (cfg) {
        mcpp::ui::status("Checking", "package home");
        auto provider = mcpp::provider::open(mcpp::config::make_xlings_env(*cfg));
        std::size_t broken = 0, notices = 0;
        std::string example;
        bool answered = false;
        const auto r = provider->call("system_status", "{}");
        if (r && r->exitCode == 0) {
            for (const auto& d : r->dataEvents) {
                if (d.dataKind != "binding_state") continue;
                auto j = nlohmann::json::parse(d.payloadJson, nullptr, false);
                if (!j.is_object() || !j.contains("findings") || !j["findings"].is_array()) continue;
                answered = true;
                for (const auto& f : j["findings"]) {
                    const bool isBroken = f.value("severity", std::string{}) == "broken";
                    (isBroken ? broken : notices) += 1;
                    if (isBroken && example.empty())
                        example = std::format("{}@{}: {}", f.value("target", std::string{}),
                                              f.value("version", std::string{}), f.value("summary", std::string{}));
                }
            }
        }
        if (!answered) {
            std::error_code binaryError;
            if (!r && std::filesystem::exists(mcpp::config::make_xlings_env(*cfg).binary, binaryError))
                warn(std::format("provider status unavailable: {}", r.error()));
            else
                ok("(the provider reports no binding state)");
        } else if (broken == 0)
            ok(notices == 0 ? std::string("consistent")
                            : std::format("consistent ({} notice(s))", notices));
        else
            warn(std::format("{} record(s) in mcpp's package home point at nothing (first: {})\n"
                             "  help: `{} self doctor --fix` repairs them",
                             broken, example, provider->command_prefix()));
    }

    // Windows: report the system MSVC (msvc@system). Absence is a warning,
    // not an error — mcpp works with LLVM/Clang without it, and mcpp never
    // installs MSVC itself.
    if (mcpplibs::os::host() == mcpplibs::os::platform::windows) {
        mcpp::ui::status("Checking", "msvc (system)");
        if (auto inst = mcpp::toolchain::msvc::detect_installation()) {
            ok(std::format("msvc {}{} (VC tools {})",
                inst->display_version(),
                inst->vsProduct.empty()
                    ? std::string{}
                    : std::format(" (VS {})", inst->vsProduct),
                inst->toolsVersion));
            ok(std::format("cl at {}", inst->clPath.string()));
            if (inst->hasStdModules) {
                ok("import std: std.ixx available");
            } else {
                warn("MSVC STL std.ixx missing (VC tools too old for import std?)");
            }
        } else {
            warn("msvc not detected — run `mcpp toolchain default msvc` for "
                 "setup guidance (mcpp does not install MSVC)");
        }
        // Windows SDK. REPORTED PER ORIGIN, because it is chosen per origin
        // (design §2.2): `msvc@system` searches the machine, a pinned toolset
        // takes the payload installed with it. One unlabelled line here would
        // be the same "one question, two answerers" shape the SDK axis exists
        // to close — a user reading it would believe it applied to their
        // pinned build, and it does not.
        if (auto sdk = mcpp::toolchain::msvc::find_windows_sdk()) {
            ok(std::format("Windows SDK (msvc@system) {} at {}", sdk->version,
                           sdk->root.string()));
        } else {
            warn("no Windows SDK found for msvc@system — native builds with "
                 "the machine's Visual Studio will fail (install the "
                 "'Windows 11 SDK' VS component)");
        }
        {
            std::error_code sdkEc;
            auto msvcRoot = mcpp::provider::layout().tool_in(
                mcpp::provider::home_store().value_or(std::filesystem::path{}), "msvc");
            for (auto& v : std::filesystem::directory_iterator(msvcRoot, sdkEc)) {
                if (!v.is_directory(sdkEc)) continue;
                auto ver = v.path().filename().string();
                auto inst = mcpp::toolchain::msvc::installation_at(
                    v.path(), ver, /*identifyVersion=*/false);
                if (!inst) continue;
                // The SAME resolution a build performs, not a second one
                // shaped like it: what doctor prints is what the user will
                // believe, so the two must not be able to disagree.
                auto choice = mcpp::toolchain::msvc::resolve_sdk_for(inst->clPath);
                if (choice.sdk) {
                    ok(std::format("Windows SDK (msvc@{}) {} at {}",
                                   ver, choice.sdk->version,
                                   choice.sdk->root.string()));
                } else {
                    warn(std::format(
                        "msvc@{} has no usable Windows SDK — reinstall it to "
                        "pull its `xim:windows-sdk` dependency", ver));
                }
                if (!choice.note.empty()) warn(choice.note);
            }
        }

        mcpp::ui::status("Checking", "mingw (xim:mingw-gcc)");
        {
            auto pkgs = mcpp::provider::layout().tool_in(
                mcpp::provider::home_store().value_or(std::filesystem::path{}), "mingw-gcc");
            std::error_code ec;
            bool any = false;
            if (std::filesystem::exists(pkgs, ec)) {
                for (auto& v : std::filesystem::directory_iterator(pkgs, ec)) {
                    if (!v.is_directory(ec)) continue;
                    ok(std::format("mingw {} installed", v.path().filename().string()));
                    any = true;
                }
            }
            if (!any)
                ok("mingw not installed (optional — `mcpp toolchain install --target x86_64-windows-gnu`)");
        }

        // The other direction: a windows-hosted cross toolchain that produces
        // Linux ELF. Same shape as the mingw probe above; the package is named
        // by triple, matching to_xim_package()'s `<triple>-gcc`.
        {
            auto triple = std::string(mcpp::toolchain::platform::host_arch) + "-linux-musl";
            auto label  = std::format("linux cross (xim:{}-gcc)", triple);
            mcpp::ui::status("Checking", label);
            auto pkgs = mcpp::provider::layout().tool_in(
                mcpp::provider::home_store().value_or(std::filesystem::path{}), triple + "-gcc");
            std::error_code ec;
            bool any = false;
            if (std::filesystem::exists(pkgs, ec)) {
                for (auto& v : std::filesystem::directory_iterator(pkgs, ec)) {
                    if (!v.is_directory(ec)) continue;
                    ok(std::format("{} {} installed",
                                   triple, v.path().filename().string()));
                    any = true;
                }
            }
            if (!any)
                ok(std::format("{} not installed (optional — "
                               "`mcpp toolchain install --target {}`)",
                               triple, triple));
        }
    }

    mcpp::ui::status("Checking", "std module");
    if (tc) {
        // Entries live at <cache>/std/<identity>/{gcm,pcm}.cache/std.*; the
        // object sits at the entry root. Look for the object rather than one
        // compiler's BMI extension so this reports on clang and MSVC too.
        auto stdRoot = mcpp::toolchain::default_cache_root() / "std";
        std::error_code ec;
        if (std::filesystem::exists(stdRoot, ec)) {
            bool found = false;
            for (auto& e : std::filesystem::directory_iterator(stdRoot, ec)) {
                for (auto name : {"std.o", "std.obj"}) {
                    auto obj = e.path() / name;
                    if (!std::filesystem::exists(obj, ec)) continue;
                    ok(std::format("{}  (entry {})", e.path().string(),
                                   mcpp::bmi_cache::human_bytes(
                                       mcpp::bmi_cache::dir_size(e.path()))));
                    found = true;
                    break;
                }
                if (found) break;
            }
            if (!found) warn("no std module cached yet (built on first `mcpp build`)");
        } else {
            warn(std::format("no std module cache at '{}' yet "
                             "(built on first `mcpp build`)", stdRoot.string()));
        }
    }

    mcpp::ui::status("Checking", "registry");

    // Whose sysroot is this? gcc bakes `--sysroot=<...>/subos/default`
    // at build time, and that path is a string, not a reference -- it
    // keeps naming wherever the compiler was built no matter which
    // project it now serves. A developer machine has many directories by
    // that name, so the baked one frequently EXISTS while belonging to an
    // unrelated checkout, and headers then come from a tree this build
    // never declared. Existence is not ownership.
    if (tc && cfg) {
        std::error_code cwdEc;
        auto project = std::filesystem::current_path(cwdEc);
        if (mcpp::fallback::sysroot_is_foreign(
                tc->base.root, (*cfg).registryDir,
                cwdEc ? std::filesystem::path{} : project))
            warn(std::format(
                "sysroot {} belongs to neither this mcpp home ({}) nor "
                "this project — headers would come from a tree nothing "
                "here declared. mcpp remaps a baked sysroot when it can "
                "find the equivalent under the registry; seeing it here "
                "means it could not",
                tc->base.root.string(), (*cfg).registryDir.string()));
    }
    if (!cfg) {
        err(cfg.error().message);
    } else {
        if ((*cfg).xlingsBinary.empty()) {
            const auto info = mcpp::provider::describe({});
            ok(std::format("provider: builtin registry at {} (libxlings {}, linked)",
                           (*cfg).xlingsHome().string(), info.version));
        } else if (auto why = mcpp::provider::decision::unavailable((*cfg).xlingsHome()); why.empty()) {
            // The machine's xlings, item by item (design 2026-12-18 §5.13): its program and handshake
            // against the requirement table, its home reached and trusted, mcpp's scope and roots.
            const auto info = mcpp::provider::describe((*cfg).xlingsBinary);
            ok(std::format("provider: the machine's xlings {} at {} (protocol {}; the requirement table is met)",
                           info.version, (*cfg).xlingsBinary.string(), info.protocol));
            if (auto untrusted = mcpp::home::untrusted_because((*cfg).xlingsHome()); untrusted.empty())
                ok(std::format("provider home {} (trusted)", (*cfg).xlingsHome().string()));
            else
                err(std::format("provider home {}: {}", (*cfg).xlingsHome().string(), untrusted));
            const auto scope = mcpp::config::machine_scope(*cfg);
            if (std::filesystem::is_regular_file(scope / "xlings.toml"))
                ok(std::format("mcpp's scope {} (declared)", scope.string()));
            else
                warn(std::format("mcpp's scope {} has no declaration yet (any command that installs writes it)",
                                 scope.string()));
        } else {
            err(std::format("{} [provider-unavailable]: update or reinstall xlings, or use mcpp's own registry: "
                            "mcpp self init --provider builtin", why));
        }
        ok(std::format("default index = '{}'", (*cfg).defaultIndex));

        // Every index tree this mcpp reads, against the floor it declares.
        // A run never reports this as an error (an index is data, and a run
        // that resolves what it needs has nothing to report), so doctor is
        // where the state is visible without a failing run.
        mcpp::ui::status("Checking", "package indexes");
        std::error_code idxEc;
        bool anyIndex = false;
        for (auto const& root : mcpp::provider::open(mcpp::config::make_xlings_env(*cfg))->index_roots()) {
            if (!std::filesystem::exists(root / "pkgs", idxEc)) continue;
            anyIndex = true;
            const auto name = root.filename().string();
            auto contract = mcpp::pm::read_index_contract(root);
            if (!contract || contract->minMcpp.empty()) {
                ok(std::format("index '{}' declares no mcpp floor", name));
            } else if (mcpp::pm::index_usable(root)) {
                ok(std::format("index '{}' requires mcpp >= {}", name, contract->minMcpp));
            } else {
                warn(std::format(
                    "index '{}' requires mcpp >= {}, and this is mcpp {}; the "
                    "packages it serves cannot be resolved until mcpp is "
                    "upgraded ({}). See `mcpp explain E0006`",
                    name, contract->minMcpp, mcpp::MCPP_VERSION, mcpp::upgrade::command()));
            }
        }
        if (!anyIndex) ok("no package index synced yet");

        // Where the home is, and what it reuses (design 2026-10-16 §8, §10, §11).
        mcpp::ui::status("Checking", "home");
        if ((*cfg).systemHome) ok(std::format("{} is the machine's system home", (*cfg).mcppHome.string()));
        if ((*cfg).upstreams.empty())
            ok("self-contained: no upstream ([xlings] upstream)");
        for (auto const& u : (*cfg).upstreams) ok(std::format("upstream {}", u.string()));
        const auto caps = mcpplibs::os::fs::measure((*cfg).mcppHome);
        if (caps.native())
            ok(std::format("{} on {}: every write is the filesystem's own",
                           (*cfg).mcppHome.string(), caps.type.empty() ? "this filesystem" : caps.type));
        else
            ok(std::format("{} on {}: {}{}{}", (*cfg).mcppHome.string(), caps.type.empty() ? "this filesystem" : caps.type,
                           caps.rename_no_replace ? "" : "publishes by hard link or a rename to a free name; ",
                           caps.exchange ? "" : "exchanges by moving aside; ",
                           caps.symbolic_links ? "" : "no symbolic links (no reuse from an upstream)"));
        // Native Windows only: an ok image reaches no Win32 function, and mcpplibs.os leaves the
        // code pages, long paths, the registry and the drives undefined there (okrun's affair).
        if constexpr (mcpplibs::os::is_windows)
            ok(std::format("Windows long paths: {}", mcpplibs::os::windows::long_paths_enabled()
                               ? "on (LongPathsEnabled = 1)"
                               : "off (LongPathsEnabled = 0; mcpp does not change it)"));
        else if (mcpplibs::os::host() == mcpplibs::os::platform::windows)
            warn("Windows long paths: not known to an ok image; a native mcpp reports them, and the path "
                 "budget of MCPP_HOME is not checked");
    }

    mcpp::ui::status("Checking", "cache health");
    auto bmiRoot = mcpp::toolchain::default_cache_root();
    auto sz = mcpp::bmi_cache::dir_size(bmiRoot);
    if (sz > std::uintmax_t(4) * 1024 * 1024 * 1024) {
        warn(std::format("build cache occupies {} "
                         "(`mcpp cache gc --max-size 4GiB` to collect)",
                         mcpp::bmi_cache::human_bytes(sz)));
    } else {
        ok(std::format("build cache size = {}", mcpp::bmi_cache::human_bytes(sz)));
    }

    // Reuse the verdict produced at the link seam.  Doctor deliberately does
    // not parse the artifact or inspect the current host: either would answer
    // a different question after a SubOS/driver update and could contradict
    // the exact RuntimeBinding the build used.
    mcpp::ui::status("Checking", "last runtime closure verdict");
    if (auto projectRoot = mcpp::project::find_manifest_root(
            std::filesystem::current_path())) {
        auto stored = mcpp::build::runtime_validation::latest_stored_verdict(
            *projectRoot / "target");
        if (!stored) {
            ok("no linked ELF verdict stored yet (created on the next Linux link)");
        } else {
            using Status = mcpp::runtime::elf::RuntimeVerdict::Status;
            auto detail = stored->verdict.explain();
            auto subject = std::format("{} (RuntimeBinding {})",
                stored->artifact.string(), stored->contractHash);
            if (stored->verdict.status == Status::Pass) {
                ok(std::format("{}: pass", subject));
            } else if (stored->verdict.status == Status::Inconclusive) {
                warn(std::format("{}: inconclusive{}{}", subject,
                    detail.empty() ? "" : "\n", detail));
            } else if (stored->verdict.status == Status::Unresolvable) {
                err(std::format("{}: unresolvable runtime closure{}{}", subject,
                    detail.empty() ? "" : "\n", detail));
            } else {
                err(std::format("{}: proven mismatch{}{}", subject,
                    detail.empty() ? "" : "\n", detail));
            }
        }
    } else {
        ok("not in an mcpp project; no project runtime verdict to report");
    }
    // The pre-v1 cache was keyed by whole-project fingerprint, which folded in
    // the consumer's own name and version — so it accumulated one copy of every
    // dependency per project configuration and never produced a cross-project
    // hit. Nothing reads it now. Report the size, never delete it.
    {
        auto legacyRoot = mcpp::home::legacy_bmi_root();
        std::error_code lec;
        if (std::filesystem::is_directory(legacyRoot, lec)) {
            auto lsz = mcpp::bmi_cache::dir_size(legacyRoot);
            warn(std::format("pre-v1 cache at '{}' occupies {} and is no longer "
                             "used — `mcpp cache clean --legacy` reclaims it",
                             legacyRoot.string(),
                             mcpp::bmi_cache::human_bytes(lsz)));
        }
    }
    // Pre-#311 builds could park the std BMI cache in the current working
    // directory (`.mcpp-bmi/`) whenever neither MCPP_HOME nor HOME resolved —
    // the common case on Windows PowerShell. Point at leftovers; never delete.
    {
        std::error_code lec;
        auto legacy = std::filesystem::current_path(lec) / ".mcpp-bmi";
        if (!lec && std::filesystem::is_directory(legacy, lec)) {
            warn(std::format("legacy BMI cache at '{}' — no longer used, safe to delete",
                             legacy.string()));
        }
    }

    mcpp::ui::status("Checking", "runtime capabilities");
    {
        // Capability/provider-driven — no platform special-casing in mcpp.
        // Required capabilities and the sonames to probe come entirely from the
        // dependency graph's provider packages (e.g. compat.glx-runtime); the
        // search dirs are the resolved runtime library_dirs. The same code path
        // works on every platform — providers carry the platform knowledge.
        if (!inPackage) {
            ok("(run inside a package to check its runtime capabilities)");
        } else if (!pctx) {
            ok("(not checked: the toolchain above is not ready)");
        } else {
            auto& plan = pctx->plan;
            if (plan.runtimeCapabilities.empty()) ok("no host runtime capabilities required");
            for (auto& cap : plan.runtimeCapabilities) {
                std::string provider;
                for (auto& [c, p] : plan.runtimeProviders)
                    if (c == cap) { provider = p.canonical(); break; }
                ok(std::format("{}: required (provider {})",
                               cap, provider.empty() ? "?" : provider));
            }
            // From the object that loads each library, as the post-link
            // validation judges it (one function): a directory on the union
            // of the plan's search paths is not one the loading object sees.
            // The program the last build linked: this check plans in a
            // scratch directory and links nothing.
            std::optional<std::filesystem::path> program;
            if (auto root = mcpp::project::find_manifest_root(std::filesystem::current_path()))
                if (auto stored = mcpp::build::runtime_validation::latest_stored_verdict(*root / "target"))
                    program = stored->artifact;
            std::error_code pec;
            if (!plan.runtimeDlopenLibs.empty() && program && std::filesystem::is_regular_file(*program, pec)) {
                const auto misses = mcpp::build::runtime_validation::dlopen_unreachable(plan, *program);
                for (auto const& m : misses) warn(std::format("dlopen-unreachable: {}", m));
                if (misses.empty())
                    ok(std::format("dlopen: {} required libraries reachable from {}",
                                   plan.runtimeDlopenLibs.size(), program->filename().string()));
            } else if (!plan.runtimeDlopenLibs.empty()) {
                ok(std::format("(build the package to check its {} dlopen requirements per object)",
                               plan.runtimeDlopenLibs.size()));
            }
        }
    }

    if (mcpplibs::os::host() == mcpplibs::os::platform::linux) {
        // ─── Toolchain runtime dependencies (Linux/ELF only) ────────────────
        //
        // Installed xim toolchains bake absolute RUNPATH entries into their
        // compiler binaries (e.g. clang++ points at xim-x-zlib/.../lib for
        // libz.so.1). If the providing xim package is later removed, the
        // RUNPATH dir vanishes and `<compiler>` dies at runtime with
        // "libz.so.1: cannot open shared object" (exit 127) — the package
        // builds fine but the produced binary can't run. We detect the broken
        // state here before a build mysteriously fails.
        //
        // Two symptoms, both stemming from a deleted provider package:
        //   1. a compiler RUNPATH entry pointing at a now-missing dir, and
        //   2. dangling symlinks under <xlingsHome>/subos/default/lib
        //      (std::filesystem::exists follows symlinks → false for dangling).
        mcpp::ui::status("Checking", "toolchain runtime deps");
        if (cfg) {
            auto pkgsDir = mcpp::provider::open(mcpp::config::make_xlings_env(*cfg))->store();
            std::error_code ec;
            bool sawAny = false;
            bool anyMissing = false;

            if (std::filesystem::exists(pkgsDir, ec)) {
                // Mirror `mcpp toolchain list`: each xim-x-<name>/<version>/bin
                // holds one installed toolchain frontend (clang++/g++/musl-gcc-…).
                for (const auto& entry : mcpp::provider::layout().entries(pkgsDir)) {
                    if (entry.ns != "xim") continue;          // toolchains only
                    auto id = mcpp::toolchain::identify_xim_payload(entry.name);
                    if (!id) continue;                                   // not a compiler pkg

                    {
                        const auto& vDir = entry.dir;
                        mcpp::toolchain::ToolchainSpec s;
                        s.family  = id->family;
                        s.version = vDir.filename().string();
                        s.target  = id->target;
                        // payload_frontend, not toolchain_frontend(root/"bin"):
                        // cl.exe is four levels down at
                        // VC/Tools/MSVC/<ver>/bin/Host<h>/<arch>/, so the `bin/`
                        // lookup finds nothing and `continue` drops every
                        // installed msvc toolset. That is the defect #436 fixed
                        // in `toolchain list`; doctor kept its own copy, so the
                        // two commands disagreed about the same machine.
                        auto binR = mcpp::toolchain::payload_frontend(
                            vDir, mcpp::toolchain::to_xim_package(s));
                        // DOCTOR IS THE COMMAND FOR EXACTLY THIS. A payload whose
                        // own description does not parse is a finding, and
                        // skipping it would make the one command that reports on
                        // an installation silent about the thing that breaks it.
                        if (!binR) { warn(binR.error()); continue; }
                        if (binR->empty()) continue;
                        const auto& bin = *binR;
                        sawAny = true;

                        auto label = s.display();

                        // readelf is part of binutils, always present in our sandbox.
                        auto r = mcpp::run::execute({ "readelf", "-d", bin.string() },
                                                    { .streams = mcpp::run::Streams::output_error_shown });
                        if (r.exit_code != 0) {
                            warn(std::format(
                                "{}: could not read RUNPATH from '{}' (readelf exit {})",
                                label, bin.string(), r.exit_code));
                            continue;
                        }
                        for (auto& dir : parse_readelf_runpath(r.output)) {
                            // Only absolute paths name on-disk dirs we can verify;
                            // $ORIGIN-relative entries are resolved by the loader.
                            if (dir.empty() || dir.front() != '/') continue;
                            if (!std::filesystem::exists(dir, ec)) {
                                anyMissing = true;
                                warn(std::format(
                                    "{}: RUNPATH dir missing: {}  "
                                    "(its providing xim package may have been removed — "
                                    "reinstall the toolchain to repair)",
                                    label, dir));
                            }
                        }
                    }
                }
            }
            if (sawAny && !anyMissing)
                ok("all installed toolchain RUNPATH dirs present");
            else if (!sawAny)
                ok("no installed toolchains to check");

            // The machine's xlings, when it is the provider, against the requirement table (design
            // 2026-12-18 §5.4): what goes missing is silent by nature -- features mcpp reads from
            // xlings simply never appear -- so doctor says it.
            if (!cfg->xlingsBinary.empty()) {
                const auto info = mcpp::provider::describe(cfg->xlingsBinary);
                if (const auto why = mcpp::provider::unmet(info); !why.empty())
                    warn(std::format("the provider's xlings {} {}: update it (xlings self update), or use "
                                     "mcpp's own registry: mcpp self init --provider builtin",
                                     cfg->xlingsBinary.string(), why));
                else
                    ok(std::format("xlings {} meets what mcpp requires of it", info.version));
            }

            // Dangling symlinks under the provider environment's lib — these
            // point into payload lib dirs; a removed package leaves them broken.
            auto subosLib = mcpp::provider::open(mcpp::config::make_xlings_env(*cfg))->sysroot() / "lib";
            if (std::filesystem::exists(subosLib, ec)) {
                bool anyDangling = false;
                for (auto& e : std::filesystem::directory_iterator(subosLib, ec)) {
                    if (!e.is_symlink(ec)) continue;
                    // exists() follows the link → false when the target is gone.
                    if (!std::filesystem::exists(e.path(), ec)) {
                        anyDangling = true;
                        auto target = std::filesystem::read_symlink(e.path(), ec);
                        warn(std::format(
                            "dangling subos symlink: {} -> {}  "
                            "(target's xim package may have been removed)",
                            e.path().filename().string(), target.string()));
                    }
                }
                if (!anyDangling)
                    ok(std::format("subos lib symlinks all resolve ({})", subosLib.string()));
            }
        }
    }

    // ─── Fixincludes-frozen headers in installed GCC payloads (mcpp#687) ────
    //
    // NOT GATED ON HOST OS, unlike the RUNPATH block above: this reads no
    // ELF and spawns no `readelf`, so it runs the same way on every host
    // that has a GCC-family payload installed, including a cross gcc/
    // musl-gcc payload on a Linux, macOS or Windows mcpp.
    mcpp::ui::status("Checking", "gcc include-fixed headers");
    if (cfg) {
        auto pkgsDir = mcpp::provider::open(mcpp::config::make_xlings_env(*cfg))->store();
        std::error_code ec;
        bool sawAnyGcc = false;
        bool anyFrozen = false;

        if (std::filesystem::exists(pkgsDir, ec)) {
            // Same enumeration as the RUNPATH block: every `xim-x-<name>`
            // directory `identify_xim_payload` recognises, filtered to the
            // GCC family (native, musl-gcc, mingw-(cross-)gcc, and any
            // `<triple>-gcc` cross payload all answer Family::Gcc).
            for (const auto& entry : mcpp::provider::layout().entries(pkgsDir)) {
                if (entry.ns != "xim") continue;
                auto id = mcpp::toolchain::identify_xim_payload(entry.name);
                if (!id || id->family != mcpp::toolchain::Family::Gcc) continue;

                {
                    const auto& vDir = entry.dir;
                    sawAnyGcc = true;
                    auto findings = find_fixincludes_banners(vDir);
                    if (findings.empty()) continue;
                    anyFrozen = true;

                    mcpp::toolchain::ToolchainSpec s;
                    s.family  = id->family;
                    s.version = vDir.filename().string();
                    s.target  = id->target;
                    auto specStr = s.spec_str();
                    auto targetFlag = id->target.empty()
                        ? std::string{}
                        : std::format(" --target {}", id->target.str());

                    std::string files;
                    std::string sources;
                    for (auto& f : findings) {
                        if (!files.empty()) files += ", ";
                        files += f.file.string();
                        if (!f.source.empty()
                            && sources.find(f.source) == std::string::npos) {
                            if (!sources.empty()) sources += ", ";
                            sources += f.source;
                        }
                    }
                    warn(std::format(
                        "{}: {} carries a fixincludes copy of the BUILD "
                        "MACHINE's own header ({}), frozen from {}. mcpp's "
                        "`-idirafter` puts this ahead of the C library the "
                        "project actually resolves, so a header this frozen "
                        "can disagree with it (observed: a frozen "
                        "`pthread.h` breaking `<mutex>`/`<memory>`, "
                        "mcpp#687). Remedy: `mcpp index update`, then "
                        "`mcpp toolchain remove {}{}` and "
                        "`mcpp toolchain install {}{}`.",
                        s.display(), findings.size() == 1 ? "a file" :
                            std::format("{} files", findings.size()),
                        files, sources.empty() ? "an unrecorded source" : sources,
                        specStr, targetFlag, specStr, targetFlag));
                }
            }
        }
        if (sawAnyGcc && !anyFrozen)
            ok("no fixincludes-frozen headers in installed gcc payloads");
        else if (!sawAnyGcc)
            ok("no installed gcc-family payloads to check");
    }

    // ── Build-policy knobs that are otherwise invisible ────────────────────
    //
    // Both of these change behaviour without changing anything a user can see
    // in the output of a successful build, which is how "I set the key and
    // nothing happened" becomes unanswerable. Report the EFFECTIVE value and,
    // for the ones that have one, where it came from.
    {
        mcpp::ui::status("Checking", "build policy");

        std::error_code pec;
        auto manifestPath = std::filesystem::current_path(pec) / "mcpp.toml";
        std::optional<mcpp::manifest::Manifest> m;
        if (!pec && std::filesystem::exists(manifestPath, pec))
            if (auto loaded = mcpp::manifest::load(manifestPath)) m = std::move(*loaded);

        // Module-interface extensions: built-ins plus this project's additions.
        {
            auto table = mcpp::extension_table_for(
                m ? m->buildConfig.moduleExtensions : std::vector<std::string>{});
            std::string list;
            for (auto const& e : table.moduleInterface) {
                if (!list.empty()) list += ' ';
                list += e;
            }
            const auto extra = table.moduleInterface.size() - 1;   // built-in is .cppm
            ok(std::format("module interfaces: {}{}", list,
                           extra ? std::format("  ({} from [build] module_extensions)", extra)
                                 : "  (built-in only)"));
        }

        // Run bound for build.mcpp, with its source named.
        {
            namespace pp = mcpp::build::program_protocol;
            auto envSecs = pp::env_timeout_override();
            auto manSecs = m ? m->buildConfig.buildProgramTimeoutSecs
                             : std::optional<int>{};
            auto effective = pp::run_timeout(envSecs, manSecs).count() / 1000;
            std::string_view from = envSecs ? "MCPP_BUILD_PROGRAM_TIMEOUT"
                                  : manSecs ? "[build] build_program_timeout"
                                            : "built-in default";
            ok(std::format("build.mcpp run bound: {}  (from {})",
                           effective ? std::format("{}s", effective)
                                     : std::string("none — 0 disables it"),
                           from));
        }

        // Whether a deadline is actually enforced here. This used to be "no"
        // on Windows while every knob claimed otherwise.
        ok("process deadlines: enforced (POSIX SIGKILL / Windows job object)");
    }

    // No device-toolkit report here, on purpose. The bound a toolkit states
    // for its host compiler, whether a device compiler can reach its own
    // back-end, and whether the driver is new enough for the runtime are all
    // facts about one vendor's tools, and the rule package that drives those
    // tools is where they are read: it reports through `mcpp::warning` and
    // states the driver relation through `mcpp::fact` / `mcpp::floor`, and the
    // engine compares before the first compile. A machine with no rule
    // package in its project has nothing vendor-specific to say here, and says
    // nothing (`tests/unit/test_core_vendor_probes.cpp` holds that line).
    std::println("");
    if (errors)        std::println("Doctor result: {} errors, {} warnings", errors, warns);
    else if (warns)    std::println("Doctor result: {} warnings", warns);
    else               std::println("Doctor result: all checks passed");
    return errors ? 2 : (warns ? 1 : 0);
}

std::optional<std::pair<std::filesystem::path, nlohmann::json>>
latest_runtime_resolution(const std::filesystem::path& projectRoot) {
    const auto target = projectRoot / "target";
    std::error_code ec;
    if (!std::filesystem::is_directory(target, ec)) return std::nullopt;
    std::filesystem::path newest;
    std::filesystem::file_time_type newestTime{};
    bool found = false;
    for (auto it = std::filesystem::recursive_directory_iterator(
             target, std::filesystem::directory_options::skip_permission_denied, ec);
         !ec && it != std::filesystem::recursive_directory_iterator{};
         it.increment(ec)) {
        if (!it->is_regular_file(ec)
            || it->path().filename() != "resolution.json") continue;
        auto time = it->last_write_time(ec);
        if (ec) { ec.clear(); continue; }
        if (!found || time > newestTime
            || (time == newestTime && it->path() < newest)) {
            found = true;
            newest = it->path();
            newestTime = time;
        }
    }
    if (!found) return std::nullopt;
    std::ifstream input(newest);
    auto doc = nlohmann::json::parse(input, nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) return std::nullopt;
    return std::pair{std::move(newest), std::move(doc)};
}

int print_stored_runtime_resolution() {
    auto root = mcpp::project::find_manifest_root(std::filesystem::current_path());
    if (!root) {
        std::println(libc::stderr(),
            "error: no mcpp.toml found; `mcpp why runtime` only reads a project's stored resolution");
        return 2;
    }
    auto stored = latest_runtime_resolution(*root);
    if (!stored) {
        std::println(libc::stderr(),
            "error: no stored runtime resolution; run `mcpp build` once");
        return 2;
    }
    auto const& [path, doc] = *stored;
    auto runtime = doc.find("runtime");
    if (runtime == doc.end() || !runtime->is_object()) {
        std::println(libc::stderr(), "error: {} has no runtime object", path.string());
        return 2;
    }
    std::println("runtime resolution: {}", path.string());
    if (auto binding = runtime->find("binding");
        binding != runtime->end() && binding->is_object()) {
        const bool declared = binding->value("declared", true);
        std::println("binding: {} via {} (contract {}){}",
            declared ? binding->value("runtime_id", "?") : "(undeclared)",
            binding->value("provider_id", "?"),
            binding->value("contract_hash", "?"),
            declared ? "" : "  — this SubOS did not describe itself");
        // The note, when there is one. A degradation that only ever appeared
        // once during the build it happened in is a degradation nobody can look
        // up afterwards, and "why is my verdict inconclusive" is exactly the
        // question this command exists to answer.
        if (auto note = binding->value("note", std::string{}); !note.empty())
            for (auto line : std::views::split(note, '\n'))
                std::println("  {}", std::string_view(line));
    }

    std::println("requirements:");
    auto requirements = runtime->find("requirements");
    if (requirements == runtime->end() || !requirements->is_array()
        || requirements->empty()) {
        std::println("  (none)");
    } else {
        for (auto const& requirement : *requirements) {
            if (!requirement.is_object()) continue;
            std::string requester = "?";
            if (auto id = requirement.find("requester");
                id != requirement.end() && id->is_object())
                requester = id->value("canonical", "?");
            std::println("  - {}:{} [{}] <- {} ({})",
                requirement.value("kind", "?"),
                requirement.value("value", "?"),
                requirement.value("phase", "?"), requester,
                requirement.value("required", true) ? "required" : "optional");
        }
    }

    std::println("providers:");
    auto providers = runtime->find("providers");
    if (providers == runtime->end() || !providers->is_array()
        || providers->empty()) {
        std::println("  (none resolved)");
    } else {
        for (auto const& entry : *providers) {
            if (!entry.is_object()) continue;
            std::string provider = "?";
            std::string source;
            if (auto id = entry.find("provider");
                id != entry.end() && id->is_object()) {
                provider = id->value("canonical", "?");
                source = id->value("source", "");
            }
            std::println("  - {} -> {}{}{}{}", entry.value("capability", "?"),
                provider, source.empty() ? "" : " [", source,
                source.empty() ? "" : "]");
        }
    }

    std::println("artifacts:");
    auto artifacts = runtime->find("artifacts");
    if (artifacts == runtime->end() || !artifacts->is_array()
        || artifacts->empty()) {
        // NOT "none". A provider can be resolved by name and still have no
        // artifact behind it, and `(none declared)` read as a clean bill of
        // health for exactly that state — the graphics stack sat there for
        // weeks with `providers:` populated and nothing to check.
        std::println("  (not declared by the environment — nothing to verify)");
        std::println("  note: a resolved provider with no artifact is UNVERIFIED,");
        std::println("        not verified-good");
    } else {
        for (auto const& artifact : *artifacts) {
            if (!artifact.is_object()) continue;
            std::string provider = "?";
            if (auto id = artifact.find("provider");
                id != artifact.end() && id->is_object())
                provider = id->value("canonical", "?");
            auto identity = artifact.value("identity", "unverified");
            std::println("  - {} {} <- {} [{}; abi={}; identity={}]",
                artifact.value("role", "?"), artifact.value("path", "?"),
                provider, artifact.value("provenance", "?"),
                artifact.value("abi", "?"), identity);
            if (identity == "mismatch") {
                std::println("      ^ STALE BINDING: this resolves into a "
                             "different version than the one declared.");
                std::println("        The declaration is a promise about which "
                             "payload the loader reaches;");
                std::println("        a later install repointed it.");
            } else if (identity == "missing") {
                std::println("      ^ declared, but nothing is at that path");
            }
        }
    }

    if (auto search = runtime->find("search");
        search != runtime->end() && search->is_object()) {
        std::println("search: format={} link={} transitive={} runtime={}",
            search->value("format", "?"), search->value("link_library", "?"),
            search->value("transitive_needed", "?"),
            search->value("runtime", "?"));
        // The closure IN ORDER, with where each directory came from. Order is
        // the answer to "why does my GL program find its driver" and to "why
        // is my libc still the pinned one" — both invisible when the report
        // says only which mechanism is used.
        if (auto closure = search->find("closure");
            closure != search->end() && closure->is_array() && !closure->empty()) {
            std::println("  runtime search closure (loader order):");
            for (auto const& dir : *closure) {
                if (!dir.is_object()) continue;
                std::println("    {:<12} {}{}",
                    dir.value("origin", "?"), dir.value("path", "?"),
                    dir.value("machine_local", false) ? "  [machine-local]" : "");
            }
            std::println("    note: the mutable SubOS farm is LAST on purpose — "
                         "libc stays pinned to its payload");
        }
    }
    if (auto validation = runtime->find("validation");
        validation != runtime->end() && validation->is_object()) {
        std::println("validation: {} (source {})",
            validation->value("status", "?"),
            validation->value("source", "?"));
        if (auto checked = validation->find("artifacts");
            checked != validation->end() && checked->is_array()) {
            for (auto const& artifact : *checked) {
                if (!artifact.is_object()) continue;
                std::println("  - {}: {}", artifact.value("path", "?"),
                             artifact.value("status", "?"));
                if (auto diagnostics = artifact.find("diagnostics");
                    diagnostics != artifact.end() && diagnostics->is_array())
                    for (auto const& diagnostic : *diagnostics)
                        if (diagnostic.is_string())
                            std::println("      {}", diagnostic.get<std::string>());
            }
        }
    }
    std::println("provider and host-service re-diagnostics are owned by xlings; run `xlings doctor`");
    return 0;
}

// THE SAME RESOLUTION `why toolchain` PRINTS, AS DATA.
//
// A build for one (target, toolchain) pair resolves five layers, a driver, a
// triple and a sysroot, and then either proceeds or refuses. Every one of those
// is a finite value, and until this function the only way to read them from
// outside was to match the sentences mcpp prints for a person. The cost of that
// was measured on 2026-08-26: rewording one refusal turned an e2e assertion
// into a no-op, silently, in the same session that wrote it.
//
// EXIT 0 WHENEVER THE QUESTION WAS ANSWERED, INCLUDING WHEN THE ANSWER IS
// "REFUSED". This is a query: "would this build, and if not why" is answered
// successfully by "no, because the row's pin is a capability". Overloading the
// exit code would give a client exactly the ambiguity the envelope exists to
// remove — and `data.status` is unambiguous. A non-zero exit here means the
// query itself could not run.
//
// It builds nothing. `prepare_build` stops before any compile, which is also
// why the target matrix can afford to ask it for every cell.
nlohmann::json target_selection_json(const mcpp::build::BuildContext& ctx);

// The build a question asks about.
mcpp::build::BuildOverrides overrides_of(const WhyRequest& request) {
    mcpp::build::BuildOverrides ov;
    ov.target_triple = request.target;
    ov.profile       = request.profile;
    ov.features      = request.features;
    return ov;
}

int why_toolchain_json(const WhyRequest& request, std::string_view tcSpec) {
    const auto ov = overrides_of(request);
    // `MCPP_TOOLCHAIN`, not a field on the overrides — that is the channel
    // `--toolchain` already uses, and `prepare_build` reads it as a
    // user-explicit declaration. Adding a second way in would give the two
    // spellings different provenance, and provenance is exactly what the
    // convention/capability distinction turns on.
    //
    // RESTORED AFTERWARDS. This is a library function; leaving a declared
    // toolchain in the environment would make the NEXT thing this process does
    // inherit a compiler nobody asked it for.
    // `ScopedEnv` already exists for exactly this and restores the prior
    // value, including "there was none".
    std::optional<mcpp::invocation::ScopedEnv> tcGuard;
    if (!tcSpec.empty())
        tcGuard.emplace("MCPP_TOOLCHAIN", std::string(tcSpec));

    // CLEARED BEFORE THE CALL, NOT ONLY READ AFTER IT.
    //
    // The sink is per-thread and `prepare_build` recurses for tool
    // provisioning. Reading it afterwards without clearing first means a code
    // recorded by an EARLIER query — or by a nested sub-build of a previous
    // one — can be reported as this query's reason. A stale reason is worse
    // than none: it is a specific, plausible, wrong answer.
    (void)mcpp::build::refusal::take();

    // STDOUT BELONGS TO THE ENVELOPE, AND `prepare_build` NARRATES.
    //
    // `Resolving toolchain` / `Resolved …` / `Target … → …` are status lines
    // for a person, and they go to stdout. A client is told to detect the
    // protocol BY PARSING stdout — see the module comment in mcpp.wire — so
    // three lines of prose ahead of the JSON is not a cosmetic problem, it is
    // the envelope failing to arrive. Measured on the first run of this
    // function: `json.tool` refused at `line 1 column 4`.
    //
    // Restored afterwards rather than left set: this is a library function and
    // the process may go on to do something that should narrate.
    const bool wasQuiet = mcpp::ui::is_quiet();
    mcpp::ui::set_quiet(true);
    struct QuietGuard {
        bool prev;
        ~QuietGuard() { mcpp::ui::set_quiet(prev); }
    } quietGuard{wasQuiet};

    nlohmann::json data;
    data["requested"] = {
        {"target",    request.target},
        {"toolchain", std::string(tcSpec)},
    };

    auto ctx = mcpp::build::prepare_build(/*print_fingerprint=*/false,
                                          /*includeDevDeps=*/false, {}, ov);
    std::vector<mcpp::wire::Diagnostic> diags;
    if (!ctx) {
        // Taken AFTER the call and only here: a site that recorded a code
        // and then did not refuse would otherwise leak it into the next query.
        // `None` MEANS "NOTHING RECORDED", AND HERE THAT IS NOT "no reason"
        // — the build demonstrably refused. Reporting `none` beside
        // `refused` gives one word two meanings, which is the defect this
        // whole release is about, reintroduced in the machinery built to
        // detect it. Measured: `gcc` + `openkal-llvm-runtime` refused through
        // a site that had no code, and the matrix recorded
        // `unsupported / none`.
        //
        // `other` is a visible admission: a refusal exists and its branch
        // has not been named yet.
        const auto code = mcpp::build::refusal::take_refused();
        data["status"] = "refused";
        data["reason"] = std::string(mcpp::build::refusal::name(code));
        diags.push_back({
            .code     = std::format("target.{}",
                                    mcpp::build::refusal::name(code)),
            .severity = mcpp::wire::Severity::Error,
            .message  = ctx.error(),
        });
        mcpp::wire::emit({
            .kind        = "mcpp.why.toolchain",
            .effects     = { mcpp::wire::Effect::ReadProject },
            .data        = data,
            .diagnostics = diags,
        });
        return 0;
    }
    (void)mcpp::build::refusal::take();

    const auto& tc = ctx->tc;
    const auto& ts = ctx->plan.targetSide;

    data["status"] = "ok";
    data["reason"] = "none";
    // AND WHY THIS ONE. The build's status line says it; a consumer of the
    // machine interface asking "what would this resolve to, and why" would
    // otherwise have to parse that prose — the substring matching this document
    // exists to remove. `requiredBy` and `replaced` are empty unless something
    // was required and something was displaced.
    data["compiler"] = {
        {"family",  std::string(tc.compiler_name())},
        {"version", tc.version},
        {"driver",  tc.binaryPath.string()},
        {"chosenBy", {
            {"origin",     ctx->compilerChoice.origin},
            {"requiredBy", ctx->compilerChoice.requiredBy},
            {"replaced",   ctx->compilerChoice.replaced},
        }},
    };
    data["target"] = target_selection_json(*ctx);
    data["triple"] = {
        {"requested", request.target},
        {"toolchain", tc.targetTriple},
        {"llvm",      ts.llvmTriple},
    };

    // THE C LIBRARY MODEL, NOT `tc.base.root`.
    //
    // `tc.base.root` is what the driver reports for `-print-sysroot`, and it is
    // frequently empty for a toolchain that nonetheless receives an explicit
    // `--sysroot` on every command line. The first version of this reported it
    // and disagreed with the build: the query said `none` while build.ninja
    // carried `--sysroot=…/registry/subos/default`.
    //
    // `resolve_link_model` is the function the flag emitter itself calls, and
    // it is a pure function of the toolchain — so asking it here is asking the
    // same question of the same authority rather than re-deriving an answer
    // that can drift from the one the build uses.
    const auto lm = mcpp::toolchain::resolve_link_model(tc);
    auto path_origin = [](const std::filesystem::path& p) -> std::string {
        if (p.empty()) return "none";
        const auto kind = mcpp::provider::layout().kind_of(p);
        if (kind == "payload") return "payload";
        if (kind == "environment") return "subos";  // provider-boundary-ok: doctor --json's published origin value
        return "host";
    };
    const auto& srPath =
        lm.mode == mcpp::toolchain::CLibMode::Sysroot ? lm.sysroot
                                                      : lm.crtDir;
    // AND WHETHER THIS MODEL IS THE ONE IN THE ARTIFACT, BECAUSE THE
    // DOCUMENT USED TO ANSWER THE SAME QUESTION TWICE AND DIFFERENTLY.
    //
    // Measured on 2026.8.26.1, one `mcpp why toolchain --format json` over an
    // openkal project:
    //
    //     "cLibrary": { "origin": "payload", "path": "…/xim-x-glibc/2.44/lib64" }
    //     "layers":   [ { "layer": "c-abi", "interface": "musl",
    //                     "impl": "openkal-musl@0.3.5", "origin": "graph" } ]
    //
    // The artifact settles it — statically linked, no interpreter, no
    // `DT_NEEDED`, eleven openkal symbols — so glibc is not in it. Both fields
    // were accurate about different questions: `cLibrary` describes the
    // PAYLOAD's link model (the search paths a payload-supplied C library would
    // use), `layers[].c-abi` describes the BUILD. A consumer had no way to tell
    // which one governed, which is the same defect as a name that contradicts a
    // fact printed under it.
    //
    // ONE FIELD ADDED, NONE CHANGED. `mcpp.why.toolchain` promises that
    // fields are added and never removed and that a field's meaning never
    // changes (docs/11 §6). Renaming `cLibrary`, or widening `mode` with a
    // `graph` value, would break that promise for a document whose whole point
    // is to be depended on. `suppliesTarget` says which of the two governs and
    // sends the reader to the entry that does.
    const bool payloadSuppliesCLib =
        lm.mode != mcpp::toolchain::CLibMode::None
        && ts.cAbi.origin != mcpp::targetside::Origin::Graph;
    data["cLibrary"] = {
        {"mode",   lm.mode == mcpp::toolchain::CLibMode::Sysroot      ? "sysroot"
                 : lm.mode == mcpp::toolchain::CLibMode::PayloadFirst ? "payload-first"
                                                                      : "none"},
        {"path",   srPath.string()},
        {"origin", std::string(path_origin(srPath))},
        // false = the graph supplies this build's C library; read the `c-abi`
        // entry of `layers` for the one that is actually in the artifact.
        {"suppliesTarget", payloadSuppliesCLib},
    };

    auto layer = [](std::string_view label,
                    const mcpp::targetside::Layer& l) {
        return nlohmann::json{
            {"layer",     std::string(label)},
            {"interface", l.interfaceName},
            {"impl",      l.impl},
            // `platform` for a layer the target's platform added (SPEC-013
            // §8), as the report says it.
            {"origin",    l.absent()
                            ? std::string("none")
                            : l.byPlatform
                            ? std::string("platform")
                            : std::string(mcpp::targetside::origin_name(l.origin))},
            {"subset",    l.subset},
            // The kernel-abi layer's measured version and its interfaces
            // (design 2026-11-22 §3.8, §3.17); added fields.
            {"version",   l.version},
            {"interfaces", l.interfacesStated ? nlohmann::json(l.interfaces) : nlohmann::json(nullptr)},
        };
    };
    data["layers"] = nlohmann::json::array({
        layer("compiler",         ts.compiler),
        layer("compiler-runtime", ts.compilerRuntime),
        layer("kernel-abi",       ts.kernelAbi),
        layer("c-abi",            ts.cAbi),
        layer("c++-abi",          ts.cxx),
    });

    mcpp::wire::emit({
        .kind        = "mcpp.why.toolchain",
        .effects     = { mcpp::wire::Effect::ReadProject },
        .data        = data,
        .diagnostics = diags,
    });
    return 0;
}

// WHERE EACH SOURCE CAME FROM (mcpp#755): the decision record of a prepare,
// filtered to a topic. `sources` lists every subject; `tool <name>` the plugin
// tools whose name or module contains `<name>`; `payload <addr>` the payloads
// whose identity contains `<addr>`. Read from the record itself, so it is what
// the build reported and `resolution.json` holds.
namespace {
bool source_matches(const mcpp::build::SourceDecision& d, std::string_view topic,
                    std::string_view subject) {
    if (topic == "tool"    && !d.subject.starts_with("tool:"))    return false;
    if (topic == "payload" && !d.subject.starts_with("payload:")) return false;
    return subject.empty() || d.subject.contains(subject);
}

nlohmann::json source_json(const mcpp::build::SourceDecision& d) {
    return {
        {"subject", d.subject}, {"value", d.value},
        {"class", std::string(mcpp::build::source_class_name(d.cls))},
        {"origin", {{"kind", d.originKind}, {"file", d.originFile},
                    {"line", d.originLine}, {"key", d.originKey}}},
        {"decidedFor", d.decidedFor}, {"considered", d.considered},
    };
}

void print_sources(const std::vector<mcpp::build::SourceDecision>& sources,
                   std::string_view topic, std::string_view subject,
                   const std::filesystem::path& root) {
    std::println("sources:");
    bool any = false;
    for (auto const& d : sources) {
        if (!source_matches(d, topic, subject)) continue;
        any = true;
        std::println("  {}  {}", d.subject, d.value);
        std::println("      {}{}", mcpp::build::source_tag(d, root),
                     d.decidedFor.empty() ? std::string{} : "  for " + d.decidedFor);
        for (auto const& c : d.considered) std::println("      considered: {}", c);
    }
    if (!any) std::println("  (none{})", subject.empty() ? "" : std::format(" matching '{}'", subject));
}
} // namespace

int why_sources_json(std::string_view topic, std::string_view subject,
                            const WhyRequest& request) {
    const bool wasQuiet = mcpp::ui::is_quiet();
    mcpp::ui::set_quiet(true);
    struct QuietGuard {
        bool prev;
        ~QuietGuard() { mcpp::ui::set_quiet(prev); }
    } quietGuard{wasQuiet};
    (void)mcpp::build::refusal::take();
    const auto ov = overrides_of(request);
    auto ctx = mcpp::build::prepare_build(/*print_fingerprint=*/false,
                                          /*includeDevDeps=*/false, {}, ov);
    nlohmann::json data;
    std::vector<mcpp::wire::Diagnostic> diags;
    data["topic"] = std::string(topic);
    data["subject"] = std::string(subject);
    if (!ctx) {
        const auto code = mcpp::build::refusal::take_refused();
        data["status"] = "refused";
        data["reason"] = std::string(mcpp::build::refusal::name(code));
        data["sources"] = nlohmann::json::array();
        diags.push_back({.code = std::format("prepare.{}", mcpp::build::refusal::name(code)),
                         .severity = mcpp::wire::Severity::Error,
                         .message = ctx.error()});
    } else {
        data["status"] = "ok";
        data["reason"] = "none";
        nlohmann::json list = nlohmann::json::array();
        for (auto const& d : ctx->sources)
            if (source_matches(d, topic, subject)) list.push_back(source_json(d));
        data["sources"] = std::move(list);
    }
    mcpp::wire::emit({
        .kind        = "mcpp.why.sources",
        .effects     = { mcpp::wire::Effect::ReadProject },
        .data        = data,
        .diagnostics = diags,
    });
    return 0;
}

// The build programs' graphs of the project at `root`, read from the records
// each graph writes beside its workspace (`programs.json`): which program is in
// which graph, what it uses, the identity it was compiled from, and its binary.
nlohmann::json build_programs_json(const std::filesystem::path& root) {
    nlohmann::json graphs = nlohmann::json::array();
    std::error_code ec;
    const auto host = root / "target" / ".build-mcpp" / "host";
    if (!std::filesystem::is_directory(host, ec)) return graphs;
    for (auto const& d : std::filesystem::directory_iterator(host, ec)) {
        const auto rec = d.path() / "programs.json";
        if (!std::filesystem::is_regular_file(rec, ec)) continue;
        std::ifstream in(rec);
        auto j = nlohmann::json::parse(in, nullptr, false);
        if (!j.is_object()) continue;
        nlohmann::json programs = nlohmann::json::array();
        for (auto it = j.begin(); it != j.end(); ++it) {
            auto r = it.value();
            r["member"] = it.key();
            programs.push_back(std::move(r));
        }
        graphs.push_back({{"workspace", d.path().generic_string()}, {"programs", programs}});
    }
    return graphs;
}

// Every use of a deprecated reading this process recorded, with the row of
// the deprecation registry it belongs to.
nlohmann::json compat_uses_json() {
    nlohmann::json uses = nlohmann::json::array();
    for (auto const& u : mcpp::pm::compat::recorded_uses()) {
        nlohmann::json row{{"id", u.id}, {"where", u.where}, {"detail", u.detail},
                           {"warned", u.warned}};
        if (auto const* d = mcpp::pm::compat::find_deprecation(u.id)) {
            row["since"] = std::string(d->since);
            row["floor"] = std::string(d->floor);
            // What this use is to be written as, where its reader stated it;
            // the row's example otherwise.
            row["canonical"] = u.instead.empty() ? std::string(d->canonical) : u.instead;
            row["docs"] = std::string(d->docs);
        }
        uses.push_back(std::move(row));
    }
    return uses;
}

// Each package of the resolved graph, the features its manifest declares and
// those the build activates (mcpp#992), read from the record the preparation
// wrote: what is stated is what a tool reading `resolution.json` sees.
nlohmann::json graph_features_json(const std::filesystem::path& recordPath) {
    nlohmann::json packages = nlohmann::json::array();
    std::ifstream in(recordPath);
    const auto doc = in ? nlohmann::json::parse(in, nullptr, false) : nlohmann::json{};
    if (!doc.is_object() || !doc.contains("graph") || !doc["graph"].is_object()) return packages;
    for (auto const& e : doc["graph"].value("packages", nlohmann::json::array())) {
        packages.push_back({
            {"package", e.value("package", nlohmann::json::object())},
            {"root", e.value("root", false)},
            {"manifest_dir", e.value("manifest_dir", std::string{})},
            {"features", {{"list", e.value("feature_list", nlohmann::json::array())},
                          {"active", e.value("features", nlohmann::json::array())}}},
        });
        if (e.contains("prebuilt")) packages.back()["prebuilt"] = e["prebuilt"];
    }
    return packages;
}

// The selection of a request (SPEC-016 §4) as the machine output states it.
nlohmann::json target_selection_json(const mcpp::build::BuildContext& ctx) {
    auto const& s = ctx.targetSelection;
    auto candidates = nlohmann::json::array();
    for (auto const& c : s.candidates)
        candidates.push_back({ {"identity", c.identity}, {"provider", c.provider},
                               {"priority", c.priority}, {"available", c.available}, {"why", c.why},
                               {"tier", c.tier} });
    return { {"request", s.request}, {"identity", s.identity}, {"provider", s.provider},
             {"priority", s.priority}, {"fallback", s.fallback}, {"why", s.why},
             {"candidates", candidates} };
}

// THE PLATFORM AT HAND (SPEC-016 §5): the root package's own statement when it
// is a platform package, else the platform the build uses for its target.
struct PlatformAtHand {
    std::string name, version;
    const mcpp::manifest::platform::Statement* statement = nullptr;
};

PlatformAtHand platform_at_hand(const mcpp::build::BuildContext& ctx) {
    if (ctx.manifest.platformDeclared)
        return { ctx.manifest.package.name, ctx.manifest.package.version, &ctx.manifest.platform };
    if (ctx.plan.platform.active) {
        auto const& p = ctx.plan.platform;
        auto dot = p.package.rfind('.');
        return { dot == std::string::npos ? p.package : p.package.substr(dot + 1), p.version, &p.fields };
    }
    return {};
}

nlohmann::json platform_json(const mcpp::build::BuildContext& ctx) {
    namespace mp = mcpp::manifest::platform;
    const auto at = platform_at_hand(ctx);
    if (!at.statement) return nullptr;
    const auto name = mp::platform_name(at.name);
    auto rows = nlohmann::json::array();
    for (auto const& d : at.statement->defines) rows.push_back(d.triple);
    auto served = nlohmann::json::array();
    for (auto const& s : mp::served_identities(*at.statement, name))
        served.push_back({ {"identity", s.identity}, {"provider", s.provider}, {"priority", s.priority} });
    const auto f = mp::check_statement(*at.statement, name);
    return { {"package", at.name}, {"version", at.version}, {"defines", rows}, {"serves", served},
             {"warnings", f.warnings} };
}

int why_target_or_flags_json(std::string_view topic, const WhyRequest& request,
                                    std::string_view unit) {
    const bool wasQuiet = mcpp::ui::is_quiet();
    mcpp::ui::set_quiet(true);
    struct QuietGuard {
        bool prev;
        ~QuietGuard() { mcpp::ui::set_quiet(prev); }
    } quietGuard{wasQuiet};
    const auto ov = overrides_of(request);
    auto ctx = mcpp::build::prepare_build(/*print_fingerprint=*/false,
                                          /*includeDevDeps=*/false, {}, ov);
    nlohmann::json data;
    std::vector<mcpp::wire::Diagnostic> diags;
    data["status"] = ctx ? "ok" : "refused";
    if (!ctx)
        diags.push_back({.code = "prepare.failed", .severity = mcpp::wire::Severity::Error,
                         .message = ctx.error()});
    else if (topic == "target") data["target"] = target_selection_json(*ctx);
    else if (topic == "platform") data["platform"] = platform_json(*ctx);
    else data["flags"] = mcpp::build::flag_origins_json(mcpp::build::flag_origins(ctx->plan, unit));
    mcpp::wire::emit({
        .kind        = std::format("mcpp.why.{}", topic),
        .effects     = { mcpp::wire::Effect::ReadProject },
        .data        = data,
        .diagnostics = diags,
    });
    return ctx ? 0 : 2;
}

nlohmann::json mutex_groups_json(const std::vector<mcpp::build::MutexGroupResolution>& groups) {
    nlohmann::json arr = nlohmann::json::array();
    for (auto const& g : groups) {
        nlohmann::json reqs = nlohmann::json::array();
        for (auto const& r : g.requests)
            reqs.push_back({
                {"member", r.member},
                {"requester", r.requester},
                {"table", r.table},
                {"role", std::string(mcpp::build::mutex_group_role_name(r.role))},
            });
        nlohmann::json entry = {
            {"package", g.package},
            {"group", g.group},
            {"name", g.name},
            {"gate", g.gate.empty() ? nlohmann::json(nullptr) : nlohmann::json(g.gate)},
            {"gate_active", g.gateActive},
            {"instance", std::string(mcpp::build::mutex_group_instance_name(g.instance))},
            {"members", g.members},
            {"default", g.hasDefault ? nlohmann::json(g.defaultMember) : nlohmann::json(nullptr)},
            {"required", g.required},
            {"decision", g.decision.empty() ? nlohmann::json(nullptr) : nlohmann::json(g.decision)},
            {"active", g.active.empty() ? nlohmann::json(nullptr) : nlohmann::json(g.active)},
            {"source", std::string(mcpp::build::mutex_group_source_name(g.source))},
            {"status", std::string(mcpp::build::mutex_group_status_name(g.status))},
            {"requests", std::move(reqs)},
            {"fix", g.fix.empty() ? nlohmann::json(nullptr) : nlohmann::json(g.fix)},
            {"alternatives", g.alternatives},
        };
        arr.push_back(std::move(entry));
    }
    return arr;
}

int why_records_json(std::string_view topic, const WhyRequest& request) {
    const bool wasQuiet = mcpp::ui::is_quiet();
    mcpp::ui::set_quiet(true);
    struct QuietGuard {
        bool prev;
        ~QuietGuard() { mcpp::ui::set_quiet(prev); }
    } quietGuard{wasQuiet};
    const auto ov = overrides_of(request);
    auto ctx = mcpp::build::prepare_build(/*print_fingerprint=*/false,
                                          /*includeDevDeps=*/false, {}, ov);
    nlohmann::json data;
    std::vector<mcpp::wire::Diagnostic> diags;
    data["status"] = ctx ? "ok" : "refused";
    if (!ctx) {
        const auto code = mcpp::build::refusal::take();
        std::string diagCode = "prepare.failed";
        if (code != mcpp::build::refusal::Code::None) {
            const auto reasonName = std::string(mcpp::build::refusal::name(code));
            data["reason"] = reasonName;
            diagCode = std::format("prepare.{}", reasonName);
        }
        diags.push_back({.code = std::move(diagCode), .severity = mcpp::wire::Severity::Error,
                         .message = ctx.error()});
    }
    if (topic == "compat") data["uses"] = compat_uses_json();
    else if (topic == "features") {
        data["packages"] = ctx ? graph_features_json(ctx->plan.resolution_record())
                               : nlohmann::json::array();
        const auto groups = ctx ? ctx->mutexGroupResolutions
                                : mcpp::build::take_mutex_group_report();
        data["groups"] = mutex_groups_json(groups);
    }
    else data["graphs"] = ctx ? build_programs_json(ctx->projectRoot) : nlohmann::json::array();
    mcpp::wire::emit({
        .kind        = std::format("mcpp.why.{}", topic),
        .effects     = { mcpp::wire::Effect::ReadProject },
        .data        = data,
        .diagnostics = diags,
    });
    return ctx ? 0 : 2;
}

int why_report(const std::string& topic, const WhyRequest& request,
                      const std::string& subject) {
    const bool all = topic.empty() || topic == "all";
    static constexpr std::string_view kTopics[] = {
        "all", "target", "toolchain", "sysroot", "runtime", "deps", "runners", "sources", "tool",
        "payload", "build-programs", "compat", "flags", "platform", "features", "defines",
    };
    if (!topic.empty() && std::ranges::find(kTopics, std::string_view(topic)) == std::end(kTopics)) {
        std::println(libc::stderr(), "error: '{}' is not a topic of `mcpp why`; the topics are "
                     "target, toolchain, sysroot, runtime, deps, runners, sources, tool <name>, "
                     "payload <ns:name>, build-programs, compat, flags [<unit>], platform, "
                     "features and defines", topic);
        return 2;
    }

    // The dedicated runtime view is a pure interpreter of the build's stored
    // facts: no dependency resolution, xlings invocation, hardware query, or
    // artifact re-parse is allowed on this path.
    if (topic == "runtime") return print_stored_runtime_resolution();

    // `--features` reaches the resolution this report reads (#649 E8): the
    // graph of a feature build is a different graph, and before this it was
    // visible only in the `resolution.json` of that build.
    const auto ov = overrides_of(request);
    auto ctx = mcpp::build::prepare_build(/*print_fingerprint=*/false,
                                          /*includeDevDeps=*/false, {}, ov);
    if (!ctx) { std::println(libc::stderr(), "error: {}", ctx.error()); return 2; }
    auto& tc   = ctx->tc;

    // THE SELECTION (SPEC-016 §4): the request, the identity and provider it
    // was given, and every candidate in the order the rule took them.
    if (all || topic == "target") {
        auto const& s = ctx->targetSelection;
        if (s.request.empty()) {
            std::println("target: {}  (the host's own build; no request to select for)", s.identity);
        } else {
            std::println("target: {} → {}", s.request, s.identity);
            std::println("  provider: {}{}", s.provider.empty() ? std::string("(the platform's)") : s.provider,
                         s.provider.empty() ? std::string{} : std::format("  (priority {})", s.priority));
            if (s.fallback) std::println("  fallback: {}", s.why);
            if (!s.candidates.empty()) std::println("  candidates, in order:");
            for (auto const& c : s.candidates) {
                const bool taken = c.identity == s.identity && c.provider == s.provider;
                std::println("    {:<26} {:<14} {:>4}  {:<9} {}", c.identity,
                             c.provider.empty() ? std::string("(platform)") : c.provider, c.priority, c.tier,
                             taken ? std::string("taken")
                                   : c.available ? std::string("available") : "not available: " + c.why);
            }
        }
    }
    // THE PLATFORM'S ROWS AND THE IDENTITIES IT SERVES (SPEC-016 §5), each with
    // the provider and its priority.
    if (topic == "platform") {
        namespace mp = mcpp::manifest::platform;
        const auto at = platform_at_hand(*ctx);
        if (!at.statement) {
            std::println("platform: none  (the build of {} uses no platform package)", ctx->targetSelection.identity);
            return 0;
        }
        const auto name = mp::platform_name(at.name);
        std::println("platform: {} {}", at.name, at.version);
        for (auto const& d : at.statement->defines) std::println("  defines {}", d.triple);
        for (auto const& s : mp::served_identities(*at.statement, name))
            std::println("  serves  {:<28} {:<20} priority {}", s.identity, s.provider, s.priority);
        for (auto const& w : mp::check_statement(*at.statement, name).warnings)
            std::println("  warning: {}", w);
        return 0;
    }
    // THE FEATURES OF EACH PACKAGE OF THE GRAPH (mcpp#992): those it declares,
    // which are its defaults, and which this build activates.
    if (topic == "features") {
        std::println("features:");
        for (auto const& p : graph_features_json(ctx->plan.resolution_record())) {
            std::println("  {}{}", p["package"].value("canonical", std::string("?")),
                         p.value("root", false) ? "  (root)" : "");
            auto const& f = p["features"];
            if (f["list"].empty()) std::println("    (declares none)");
            for (auto const& e : f["list"]) {
                const auto name = e.value("name", std::string{});
                std::string marks;
                if (e.value("default", false)) marks += "default";
                if (std::ranges::find(f["active"], nlohmann::json(name)) != f["active"].end())
                    marks += marks.empty() ? "active" : ", active";
                auto joined = [&](std::string_view key) {
                    std::string out;
                    for (auto const& x : e.value(std::string(key), nlohmann::json::array()))
                        out += (out.empty() ? std::string(key) + " " : ", ") + x.get<std::string>();
                    return out;
                };
                auto edges = joined("implies");
                if (auto en = joined("enables"); !en.empty()) edges += (edges.empty() ? "" : "; ") + en;
                auto line = std::format("    {:<20} {:<16} {}", name, marks, edges);
                while (line.ends_with(' ')) line.pop_back();
                std::println("{}", line);
                if (auto d = e.value("description", std::string{}); !d.empty())
                    std::println("      {}", d);
            }
            const auto pkgName = p["package"].value("name", std::string{});
            const auto pkgNs   = p["package"].value("namespace", std::string{});
            const auto qualified = pkgNs.empty() ? pkgName : std::format("{}.{}", pkgNs, pkgName);
            for (auto const& g : ctx->mutexGroupResolutions) {
                if (g.package != qualified && g.package != pkgName) continue;
                const std::string instSuffix =
                    g.instance == mcpp::build::MutexGroupInstance::Build ? " [build]" : "";
                if (g.status == mcpp::build::MutexGroupStatus::Dormant) {
                    std::println("    group {}: dormant (gate '{}' inactive){}",
                                 g.group, g.gate, instSuffix);
                } else if (g.source == mcpp::build::MutexGroupSource::None) {
                    std::println("    group {}: none active (optional; no request, no default){}",
                                 g.group, instSuffix);
                } else {
                    std::println("    group {}: {} ({}){}",
                                 g.group, g.active,
                                 mcpp::build::mutex_group_source_name(g.source), instSuffix);
                }
            }
        }
        return 0;
    }
    // Assignable macros of this build: the resolved word and where it came from.
    if (topic == "defines") {
        std::println("defines:");
        if (ctx->defineResolutions.empty()) std::println("  (no assignable macro)");
        for (auto const& r : ctx->defineResolutions)
            std::println("  {} {} = {}  ({})", r.package, r.macro, r.value, r.source);
        return 0;
    }
    // EVERY WORD OF A UNIT'S COMMAND LINE AND WHO GAVE IT (mcpp#911 G2).
    if (topic == "flags") {
        const auto o = mcpp::build::flag_origins(ctx->plan, subject);
        if (o.units.empty())
            std::println("flags: no unit {}", subject.empty() ? std::string("of the root package")
                                                          : std::format("ends with '{}'", subject));
        for (auto const& u : o.units) {
            std::println("flags of {} (package {}, for {}):", u.file, u.package, o.identity);
            for (auto const& w : u.words)
                std::println("  {:<9} {}{}", w.layer, w.word,
                             w.detail.empty() ? std::string{} : std::format("   [{}]", w.detail));
        }
        std::println("link flags (for {}):", o.identity);
        for (auto const& w : o.link)
            std::println("  {:<9} {}{}", w.layer, w.word,
                         w.detail.empty() ? std::string{} : std::format("   [{}]", w.detail));
        for (auto const& u : o.images) {
            std::println("shared images on the link of {}:", u.file);
            for (auto const& w : u.words) std::println("  {}   [{}]", w.word, w.detail);
        }
        return 0;
    }

    if (all || topic == "toolchain") {
        const auto prof = mcpp::toolchain::abi_profile(tc);
        std::println("toolchain: {}", tc.label());
        std::println("  abi(libc)={}  cxxstdlib={}  arch={}  os={}  triple={}",
                     prof.libc, prof.cxxStdlib, prof.arch, prof.os, tc.targetTriple);
        // The reason the decision record states (mcpp#755), not a sentence
        // describing every way a toolchain can be chosen.
        if (auto it = std::ranges::find_if(ctx->sources,
                [](const mcpp::build::SourceDecision& d) {
                    return d.subject == "toolchain.build"; });
            it != ctx->sources.end())
            std::println("  source: {}", mcpp::build::source_tag(*it, ctx->projectRoot));
        if (!ctx->compilerChoice.origin.empty())
            std::println("  reason: {}{}", ctx->compilerChoice.origin,
                         ctx->compilerChoice.requiredBy.empty() ? std::string{}
                             : " (" + ctx->compilerChoice.requiredBy + ")");
        // The std module source with where it came from, and the answers a
        // driver gave that lay outside the build's roots (design 2026-11-27
        // §3.1.3); a tree's facts with their sources (§3.1.2).
        std::println("  std module: {}", !tc.hasImportStd ? std::string("none")
            : std::format("{} ({})", tc.stdModuleSource.generic_string(),
                          !tc.base.layers.stdModule.empty() ? "the target base's"
                          : !tc.pairedSysroot.empty()       ? "the paired system's"
                                                            : "the driver's answer"));
        if (!tc.stdModuleRejected.empty()) {
            std::println("  answers not taken (outside the toolchain's tree and the target base):");
            for (auto line : std::views::split(std::string_view(tc.stdModuleRejected), '\n')) {
                std::string_view l(line.begin(), line.end());
                while (l.starts_with(' ')) l.remove_prefix(1);
                std::println("    {}", l);
            }
        }
        for (auto const& f : tc.treeFacts) std::println("  {}: {}", f.name, f.value);
        // Which locks a build of this request holds, and why (design
        // 2026-11-27 §3.7.1, SPEC-019 `plan-locks`).
        std::println("  plan locks: {} ({})", ctx->planLocks, ctx->planLocksWhy);
        if (!ctx->manifest.package.platforms.empty()) {
            std::string ps;
            for (auto& p : ctx->manifest.package.platforms) {
                if (!ps.empty()) ps += ", ";
                ps += p;
            }
            std::println("  declared platforms: {}  (CI matrix hint)", ps);
        }
        // The declaration, beside the platform one it mirrors. What a build
        // actually targets is a different question and a different field
        // (`[build] accel` / --accel), reported by the build itself.
        if (!ctx->manifest.package.accelerators.empty()) {
            std::string as;
            for (auto& a : ctx->manifest.package.accelerators) {
                if (!as.empty()) as += ", ";
                as += a;
            }
            std::println("  declared accelerators: {}  (CI matrix hint)", as);
        }
    }
    // THE TARGET BASE (design 2026-10-23 §4.10): what was stated, where, and
    // what was measured there -- the one resolution every reader used.
    if (all || topic == "sysroot") {
        namespace tb = mcpp::toolchain::base;
        const auto& b = tc.base;
        std::println("sysroot: {}", b.stated() ? b.text : std::string("(the ecosystem's default)"));
        std::println("  address={}  runtime={}{}", tb::address_name(b.address),
                     tb::runtime_name(b.runtime),
                     b.root.empty() ? std::string{} : "  root=" + b.root.generic_string());
        if (!b.libc.empty())
            std::println("  c-abi={}{}{}", b.libc, b.libcVersion.empty() ? "" : " " + b.libcVersion,
                         b.multiarch ? "  multiarch=" + b.multiarchTuple : std::string{});
        if (!b.loader.empty()) std::println("  loader={}", b.loader.generic_string());
        for (auto const& d : b.runtimeDirs) std::println("  runtime dir {}", d.generic_string());
        if (!b.identity.empty()) std::println("  identity={}", b.identity);
        if (auto it = std::ranges::find_if(ctx->sources,
                [](const mcpp::build::SourceDecision& d) { return d.subject == "sysroot"; });
            it != ctx->sources.end())
            std::println("  source: {}{}", mcpp::build::source_tag(*it, ctx->projectRoot),
                         b.stated() || it->detail.empty() ? std::string{} : " " + it->detail);
        if (!ctx->runUnder.empty()) {
            std::string shown;
            for (auto const& a : ctx->runUnder) shown += (shown.empty() ? "" : " ") + a;
            std::println("run_under: {}  [{}]", shown, ctx->runUnderOrigin);
        }
    }
    if (all || topic == "sources" || topic == "tool" || topic == "payload")
        print_sources(ctx->sources, all ? std::string_view("sources") : std::string_view(topic),
                      subject, ctx->projectRoot);
    // mcpp#797: which build programs' graph compiled each program, from what.
    if (all || topic == "build-programs") {
        std::println("build programs:");
        const auto graphs = build_programs_json(ctx->projectRoot);
        if (graphs.empty()) std::println("  (none)");
        for (auto const& g : graphs) {
            std::println("  graph {}", g.value("workspace", std::string{}));
            for (auto const& p : g["programs"]) {
                std::println("    {}  ({})", p.value("package", std::string("?")),
                             p.value("source", std::string("?")));
                std::string libs;
                for (auto const& l : p.value("libraries", nlohmann::json::array()))
                    libs += (libs.empty() ? "" : ", ") + l.get<std::string>();
                std::println("      uses: {}", libs.empty() ? std::string("(no library)") : libs);
                std::println("      identity {}  binary {}", p.value("identity", std::string("?")),
                             p.value("binary", std::string("?")));
            }
        }
    }
    // The deprecated readings this project and its dependencies use, with
    // when each is removed (the deprecation registry, docs/51).
    if (all || topic == "compat") {
        std::println("deprecated readings:");
        const auto uses = compat_uses_json();
        if (uses.empty()) std::println("  (none)");
        for (auto const& u : uses)
            std::println("  {}: {}  ({})\n      deprecated since {}, removed from {}; write {}{}",
                         u.value("id", std::string{}), u.value("detail", std::string{}),
                         u.value("where", std::string{}), u.value("since", std::string{}),
                         u.value("floor", std::string{}), u.value("canonical", std::string{}),
                         u.value("warned", false) ? std::string{}
                             : "\n      (in a package this build does not edit: not warned)");
    }
    if (all) (void)print_stored_runtime_resolution();
    // WHERE A NAMED RUNNER BECOMES DISCOVERABLE.
    //
    // The engine knows no runner names, which is what keeps `mcpp flash` from
    // being a top-level command that is dead in every project that is not
    // firmware. The cost of that is that nothing in `--help` can list what a
    // particular project supplies — so the place that already answers "what
    // did this project resolve to" answers this too. `mcpp run --list-runners`
    // is the same read, reported alone.
    if (all || topic == "runners") {
        const auto& bc = ctx->manifest.buildConfig;
        std::println("runners:");
        if (bc.runner.empty() && bc.namedRunners.empty()) {
            std::println("  (none; `mcpp run` executes the artifact directly)");
        } else {
            auto join = [](const std::vector<std::string>& v) {
                std::string o;
                for (auto const& t : v) { if (!o.empty()) o += ' '; o += t; }
                return o;
            };
            if (!bc.runner.empty())
                std::println("  (default)  {}", join(bc.runner));
            for (auto const& [name, r] : bc.namedRunners)
                std::println("  --runner {}  {}{}", name, join(r.argv),
                             r.longLived ? "   (long-lived)" : "");
        }
    }
    if (all || topic == "deps") {
        // Which index answered, and how stale it is. Since #315 a build only
        // refreshes on a resolution miss, so "why did I get this version"
        // frequently has "because that is the newest one your local index
        // knows" as its answer — which is unguessable without this line.
        if (auto cfgW = mcpp::config::load_or_init(true, {}, {}, mcpp::config::Initialization::ReadOnly)) {
            std::println("package index: {}",
                mcpp::pm::staleness_note(mcpp::config::make_xlings_env(*cfgW)));
        }
        // The resolved graph first (#634, X). It is read back from the
        // resolution record the preparation above just wrote, so what is
        // printed is what a tool reading `resolution.json` sees, and a `path`
        // dependency, which `mcpp.lock` does not record, is listed too.
        std::println("dependency graph:");
        {
            const auto recordPath = ctx->plan.resolution_record();
            std::ifstream record(recordPath);
            auto doc = record ? nlohmann::json::parse(record, nullptr, false)
                              : nlohmann::json{};
            const auto graph = doc.is_object() ? doc.find("graph") : doc.end();
            if (!doc.is_object() || graph == doc.end() || !graph->is_object()
                || !graph->contains("packages")) {
                std::println("  (no graph in {})", recordPath.generic_string());
            } else {
                for (auto const& entry : (*graph)["packages"]) {
                    auto const& pkg = entry["package"];
                    const auto source = pkg.value("source", std::string{});
                    std::println("  {}{}{}",
                        pkg.value("canonical", std::string("?")),
                        entry.value("root", false) ? "  (root)" : "",
                        source.empty() ? std::string{} : "  " + source);
                    for (auto const& r : entry.value("requested_by", nlohmann::json::array()))
                        std::println("      requested by {} as '{}' in {}",
                            r.value("requester", std::string("?")),
                            r.value("key", std::string("?")),
                            r.value("table", std::string("?")));
                    // mcpp#797: the target instance is compiled in this plan, the
                    // build-program instance in the build programs' graph.
                    if (auto inst = entry.find("instances");
                        inst != entry.end() && inst->is_array() && !inst->empty()) {
                        std::string list;
                        for (auto const& x : *inst)
                            list += (list.empty() ? "" : ", ") + x.get<std::string>();
                        std::println("      instances: {}", list);
                    }
                    if (!entry.value("root", false) && entry.contains("manifest_dir"))
                        std::println("      root: {}", entry.value("manifest_dir", std::string{}));
                    // A package with no target instance is linked into nothing here.
                    const auto inst = entry.value("instances", nlohmann::json::array());
                    const bool linked = !inst.is_array() || inst.empty()
                        || std::ranges::any_of(inst, [](auto const& x) { return x == "target"; });
                    if (auto taken = entry.find("prebuilt"); linked && taken != entry.end()) {
                        const auto reason = taken->value("reason", std::string{});
                        std::println("      {}{}{}", taken->value("form", std::string("?")),
                            taken->value("package", std::string{}).empty() || !reason.empty()
                                ? std::string{} : " from " + taken->value("package", std::string{}),
                            reason.empty() ? std::string{} : ": " + reason);
                    }
                    if (auto link = entry.find("link"); linked && link != entry.end())
                        std::println("      linked {} ({})",
                            link->value("form", std::string("?")),
                            link->value("reason", std::string("?")));
                }
            }
        }
        std::println("dependencies (mcpp.lock):");
        std::ifstream in(ctx->projectRoot / "mcpp.lock");
        if (!in) {
            std::println("  (no mcpp.lock — run `mcpp build` or `mcpp update`)");
        } else {
            std::string line, cur;
            auto quoted = [](const std::string& l) -> std::string {
                auto a = l.find('"'); if (a == std::string::npos) return {};
                auto b = l.find('"', a + 1); if (b == std::string::npos) return {};
                return l.substr(a + 1, b - a - 1);
            };
            while (std::getline(in, line)) {
                if (line.find("[package.\"") != std::string::npos) cur = quoted(line);
                else if (!cur.empty() && line.find("version") != std::string::npos) {
                    std::println("  - {} {}", cur, quoted(line));
                    cur.clear();
                }
            }
        }
    }
    return 0;
}

int self_init(bool force, std::string_view target, std::string_view provider, std::string_view xlingsHome) {
    namespace decision = mcpp::provider::decision;
    std::filesystem::path chosenHome;
    if (!provider.empty()) {
        if (provider != decision::kBuiltin && provider != decision::kXlings) {
            mcpp::ui::error(std::format("--provider {}: expected builtin or xlings", provider));
            return 2;
        }
        if (provider == decision::kXlings) {
            if (!xlingsHome.empty()) {
                chosenHome = mcpp::home::from_utf8(xlingsHome);
            } else {
                const auto found = decision::decide();
                if (found.provider != decision::kXlings) {
                    mcpp::ui::error(found.why.empty()
                        ? std::string("no xlings was found (its home, PATH, ~/.xlings); name its home: --xlings-home <path>")
                        : std::format("{}; name another home: --xlings-home <path>", found.why));
                    return 1;
                }
                chosenHome = found.home;
            }
            if (auto why = mcpp::home::untrusted_because(chosenHome); !why.empty()) {
                mcpp::ui::error(std::format("--xlings-home {}: {}", mcpp::home::spelling(chosenHome), why));
                return 1;
            }
            if (auto why = decision::unavailable(chosenHome); !why.empty()) {
                mcpp::build::refusal::record(mcpp::build::refusal::Code::ProviderUnavailable);
                mcpp::ui::error(std::format("{} [provider-unavailable]", why));
                return 1;
            }
        } else if (!xlingsHome.empty()) {
            mcpp::ui::error("--xlings-home names the home of the machine's xlings: use it with --provider xlings");
            return 2;
        }
        // Stated for this run, so that a home initialized now records it, and the load below uses it.
        mcpp::invocation::set("MCPP_XLINGS_PROVIDER", std::string(provider));
        if (provider == decision::kXlings) mcpp::invocation::set("MCPP_XLINGS_HOME", chosenHome.string());
        else mcpp::invocation::unset("MCPP_XLINGS_HOME");
    } else if (!xlingsHome.empty()) {
        mcpp::ui::error("--xlings-home is given with --provider xlings");
        return 2;
    }
    if (!target.empty()) {
        // Hold the original home's lock from conflict inspection through
        // local initialization and atomic publication, never through a download.
        auto lock = mcpp::home::FileLock::try_acquire(mcpp::home::original_root());
        if (!lock) {
            mcpp::ui::error("cannot lock the original home for writing; no default was changed");
            return 1;
        }
        auto selected = mcpp::home::choose(mcpp::home::from_utf8(target), force);
        if (!selected) { mcpp::ui::error(selected.error()); return 1; }
        const auto previousContext = mcpp::home::inspect(selected->original);
        mcpp::home::use(*selected);
        auto local = mcpp::config::load_or_init(false, {}, {}, mcpp::config::Initialization::Local);
        if (!local) {
            if (previousContext) mcpp::home::use(*previousContext);
            mcpp::ui::error(local.error().message);
            return 1;
        }
        auto saved = mcpp::home::save(*selected);
        if (!saved) {
            if (previousContext) mcpp::home::use(*previousContext);
            mcpp::ui::error(saved.error());
            return 1;
        }
        mcpp::ui::status("Home", mcpp::home::spelling(selected->effective));
        mcpp::ui::status("Default", std::format("Saved from {}", mcpp::home::spelling(selected->original)));
    } else if (force) {
        const auto selected = mcpp::home::selection();
        if (selected.redirected) {
            mcpp::ui::status("Home", mcpp::home::spelling(selected.effective));
            mcpp::diag::warning("doctor", "--force rebuilds this home's registry and caches; its locator and previous home data are retained");
        }
        // --force: delete registry (sandbox) + caches and re-bootstrap.
        // Preserves: bin/mcpp (self-contained mode), config.toml, log/.
        mcpp::ui::info("Resetting", "mcpp sandbox (registry, caches)");

        // Resolve MCPP_HOME without running bootstrap (which may fail). The
        // shared resolver also covers self-contained installs — the local copy
        // this replaced would have wiped ~/.mcpp for a `<root>/bin/mcpp` tree.
        std::filesystem::path home = mcpp::home::root();
        if (!home.empty()) {
            std::error_code ec;
            std::filesystem::remove_all(home / "registry", ec);
            std::filesystem::remove_all(home / "cache", ec);        // index metadata
            std::filesystem::remove_all(home / "build-cache", ec);  // compiled artifacts
            std::filesystem::remove_all(home / "bmi", ec);          // pre-v1 build cache
        }
    }

    // (Re-)run the full load_or_init, which does bootstrap.
    mcpp::ui::info("Initializing", "mcpp sandbox");
    auto cfg = mcpp::config::load_or_init();
    if (!cfg) {
        mcpp::ui::error(cfg.error().message);
        return 1;
    }
    if (!provider.empty()) {
        for (auto const& [key, value] : {std::pair{"provider", std::string(provider)},
                                         std::pair{"home", chosenHome.generic_string()}}) {
            if (auto w = mcpp::config::write_config_value(*cfg, "xlings", key, mcpp::libs::toml::escape_string(value)); !w) {
                mcpp::ui::error(w.error().message);
                return 1;
            }
        }
        mcpp::ui::status("Provider", provider == decision::kXlings
            ? std::format("the machine's xlings, home {}", mcpp::home::spelling(chosenHome))
            : std::string("mcpp's own registry"));
    }

    // Verify result.
    auto problem = mcpp::config::check_base_init(*cfg);
    if (!problem.empty()) {
        mcpp::ui::error(std::format("init incomplete: {}", problem));
        return 1;
    }

    mcpp::ui::status("Ready", "sandbox initialized");
    return 0;
}

std::string upper_ascii(std::string s) {
    for (char& ch : s) {
        if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - 'a' + 'A');
    }
    return s;
}

int store_dedupe(bool apply) {
    auto cfg = mcpp::config::load_or_init(/*quiet=*/true);
    if (!cfg) {
        mcpp::ui::error(cfg.error().message);
        return 4;
    }
    if (cfg->upstreams.empty()) {
        std::println("no upstream is configured ([xlings] upstream in config.toml); nothing to compare with");
        return 0;
    }
    auto provider = mcpp::provider::open(mcpp::config::make_xlings_env(*cfg));
    const auto found = provider->duplicates();
    int failed = 0;
    for (const auto& d : found) {
        if (!apply) {
            std::println("{}  =  {}", d.local.string(), d.upstream.string());
            continue;
        }
        if (auto why = provider->link_to_upstream(d); why.empty())
            std::println("linked {} -> {}", d.local.string(), d.upstream.string());
        else {
            mcpp::ui::error(why);
            ++failed;
        }
    }
    if (found.empty()) std::println("no payload here is also in an upstream");
    else if (!apply)
        std::println("{} payload(s) could be links to an upstream's; `mcpp self store dedupe --apply` makes them so",
                     found.size());
    return failed == 0 ? 0 : 1;
}

// The mirror of a reused home is that xlings' (design 2026-12-22 §5.1): every program that uses it
// sees the change, so it is made only when the user agrees, at the prompt or with `-y`.
int set_reused_mirror(const mcpp::config::GlobalConfig& cfg, mcpp::provider::Provider& provider,
                      const std::string& mirror, bool confirmed) {
    const auto home = mcpp::home::spelling(cfg.xlingsHome());
    const auto now  = provider.mirror();
    if (now == mirror) {
        mcpp::ui::status("Configured", std::format("the mirror of the machine's xlings ({}) is {} already", home, now));
        return 0;
    }
    if (!confirmed && !(mcpp::ui::terminal::input_is_terminal()
                        && mcpp::ui::terminal::is_terminal(mcpp::ui::terminal::Stream::Err))) {
        mcpp::build::refusal::record(mcpp::build::refusal::Code::ProviderNotOwned);
        mcpp::ui::error(std::format(
            "the mirror is the machine's xlings', whose home {} is this home's provider [provider-not-owned]\n"
            "       Every program that uses that xlings sees the change. Confirm it: mcpp self config --mirror {} -y\n"
            "       or set it there: xlings config --mirror {}", home, mirror, mirror));
        return 2;
    }
    if (!confirmed) {
        mcpp::ui::terminal::write(mcpp::ui::terminal::Stream::Err, std::format(
            "      Mirror This home uses the machine's xlings, home {}\n"
            "             {} -> {}, for every program that uses that xlings\n"
            "      Change it? [y/N]: ", home, now.empty() ? "not stated" : now, mirror));
        std::string answer;
        std::getline(std::cin, answer);
        while (!answer.empty() && (answer.back() == '\r' || answer.back() == ' ')) answer.pop_back();
        answer = upper_ascii(std::move(answer));
        if (answer != "Y" && answer != "YES") {
            mcpp::ui::status("Unchanged", std::format("the mirror of the machine's xlings is {}",
                                                      now.empty() ? "not stated" : now));
            return 1;
        }
    }
    if (auto set = provider.set_mirror(mirror); !set) {
        mcpp::ui::error(std::format("the machine's xlings ({}) did not take the mirror {}: {}", home, mirror, set.error()));
        return 1;
    }
    mcpp::ui::status("Configured", std::format("the mirror of the machine's xlings ({}) = {}", home, mirror));
    return 0;
}

int self_config(std::string mirror, std::optional<std::int64_t> cacheUnusedDays,
                       std::optional<std::int64_t> keepDays, bool json, std::optional<bool> updateNotice,
                       bool confirmed, std::optional<std::string> cacheMaxSize) {
    if (cacheUnusedDays || keepDays || updateNotice || cacheMaxSize) {
        auto cfg = mcpp::config::load_or_init(/*quiet=*/false, {}, {},
                                              mcpp::config::Initialization::Local);
        if (!cfg) {
            mcpp::ui::error(cfg.error().message);
            return 4;
        }
        for (auto const& [value, section, key] : {std::tuple{cacheUnusedDays, "cache", "unused_days"},
                                                  std::tuple{keepDays, "build", "keep_days"}}) {
            if (!value) continue;
            if (*value < 0) {
                mcpp::ui::error(std::format("{}.{} = {}: expected a number of days, 0 or more",
                                            section, key, *value));
                return 2;
            }
            if (auto w = mcpp::config::write_config_value(*cfg, section, key, std::to_string(*value)); !w) {
                mcpp::ui::error(w.error().message);
                return 1;
            }
            mcpp::ui::status("Configured", std::format("{}.{} = {}{}", section, key, *value,
                                                       *value == 0 ? " (keep all)" : " days"));
        }
        if (cacheMaxSize) {
            const auto bytes = mcpp::bmi_cache::parse_size(*cacheMaxSize);
            if (!bytes) {
                mcpp::ui::error(std::format("cache.max_size = {}: expected a size (\"50GiB\"), or 0 for no limit", *cacheMaxSize));
                return 2;
            }
            if (auto w = mcpp::config::write_config_value(*cfg, "cache", "max_size", std::format("\"{}\"", *cacheMaxSize)); !w) {
                mcpp::ui::error(w.error().message);
                return 1;
            }
            mcpp::ui::status("Configured", std::format("cache.max_size = {}",
                                                       *bytes ? mcpp::bmi_cache::human_bytes(*bytes) : "0 (no limit)"));
        }
        if (updateNotice) {
            if (auto w = mcpp::config::write_config_value(*cfg, "notices", "update", *updateNotice ? "true" : "false");
                !w) {
                mcpp::ui::error(w.error().message);
                return 1;
            }
            mcpp::ui::status("Configured", std::format("notices.update = {}", *updateNotice));
        }
        if (mirror.empty()) return 0;
    }
    if (!mirror.empty()) {
        mirror = upper_ascii(std::move(mirror));
        if (mirror != "CN" && mirror != "GLOBAL" && mirror != "AUTO") {
            mcpp::ui::error(std::format(
                "invalid mirror '{}'; expected CN, GLOBAL or auto", mirror));
            return 2;
        }
    }
    // `auto` is no region (design 2026-11-27 §3.13.2, item 7): it asks for the
    // value a new home is given -- by where the user is, then checked against
    // the network -- and that value is written.
    const bool infer = mirror == "AUTO";
    if (infer) mirror = std::string(mcpp::provider::network::prior(mcpp::provider::network::this_machine()));

    // Reading configuration is side-effect free; changing it creates only
    // local configuration. Neither operation bootstraps or invokes a download.
    auto cfg = mcpp::config::load_or_init(
        /*quiet=*/json, {}, mirror, mirror.empty() ? mcpp::config::Initialization::ReadOnly
                                                : mcpp::config::Initialization::Local);
    if (!cfg) {
        mcpp::ui::error(cfg.error().message);
        return 4;
    }

    auto env = mcpp::config::make_xlings_env(*cfg);
    // Showing it is the command's result, on standard output: mcpp's keys and
    // the provider they choose, never the provider's own record.
    if (mirror.empty()) {
        const auto data = mcpp::config::configuration(*cfg);
        if (json) {
            mcpp::wire::emit({.kind = "mcpp.config", .effects = {}, .data = data});
            return 0;
        }
        report_home(*cfg);
        mcpp::config::print_configuration(data);
        return 0;
    }

    if (cfg->reused) return set_reused_mirror(*cfg, *mcpp::provider::open(env), mirror, confirmed);
    if (auto set = mcpp::provider::open(env)->set_mirror(mirror); !set) {
        mcpp::ui::error(std::format("failed to set xlings mirror to {}: {}", mirror, set.error()));
        return 1;
    }
    if (infer) {
        // The check is quiet: the value it settles is the one line below, and
        // only a source not reached is a warning. A home whose provider is not
        // installed yet is checked at its first initialization.
        const auto at = mcpp::provider::network::this_machine();
        mcpp::config::write_mirror_basis(cfg->xlingsHome(), mirror, mcpp::provider::network::basis(at));
        (void)mcpp::config::report_network(*cfg, /*quiet=*/true, /*choose=*/true);
    } else {
        mcpp::config::forget_mirror_basis(cfg->xlingsHome());
    }
    mcpp::ui::status("Configured", std::format("xlings mirror = {}", mcpp::config::describe_mirror(
                                                   cfg->xlingsHome(), mcpp::provider::open(env)->mirror())));
    return 0;
}

} // namespace mcpp::doctor

