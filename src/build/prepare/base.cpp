// base.cpp -- the target base: which statement of `sysroot` applies, and the
// one resolution every reader reads (design 2026-10-23, "target base and
// execution host", §3.3 and §4.2). Declared in `:state`.
//
// FOUR TIERS, IN #755'S ORDER: an override (`--sysroot`, `MCPP_TARGET_<T>_
// SYSROOT`, `MCPP_SYSROOT`) outranks the project (`[target.<t>].sysroot`, then
// `[toolchain] { path, sysroot }` or a toolchain phase), which outranks this
// machine's defaults (`config.toml`, the user's then the system's), which
// outrank the engine's (the target row). The host graph reads none of them:
// a build program runs here, on the host's own base.

module mcpp.build.prepare;
import :state;

import std;
import mcpp.build.refusal;
import mcpp.config;
import mcpp.fetcher;
import mcpp.fetcher.progress;
import mcpp.manifest;
import mcpplibs.os.platform;
import mcpp.toolchain.platform;
import mcpp.run;
import mcpp.provider;
import mcpp.provider.select;
import mcpp.targetside;
import mcpp.platform;
import mcpp.runtime.binding;
import mcpp.toolchain.detect;
import mcpp.toolchain.linkmodel;
import mcpp.toolchain.base;
import mcpp.toolchain.base_probe;
import mcpp.toolchain.triple;
import mcpp.toolchain.target_rows;
import mcpp.toolchain.target_select;
import mcpp.toolchain.target_schema;
import mcpp.ui;
import mcpp.invocation;

namespace mcpp::build {

namespace fs = std::filesystem;
namespace tb = mcpp::toolchain::base;

std::string target_env_name(const mcpp::toolchain::triple::Triple& t, std::string_view key) {
    std::string out = "MCPP_TARGET_";
    for (char c : t.str())
        out += (c >= 'a' && c <= 'z') ? char(c - 'a' + 'A')
             : ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) ? c : '_';
    out += '_';
    out += key;
    return out;
}

namespace {

// An environment or command-line value: empty is unset, `none` is the empty
// form, a filesystem path is a path (relative to where mcpp was started), and
// anything else is the manifest's string grammar.
std::optional<std::expected<tb::Statement, std::string>>
override_value(std::string_view v) {
    if (v.empty()) return std::nullopt;
    if (v == "none") return tb::parse_text("");
    if (!v.starts_with("path:") && names_a_file_path(v)) {
        std::error_code ec;
        auto p = fs::absolute(fs::path(std::string(v)), ec).lexically_normal();
        return tb::parse_text("path:" + p.generic_string());
    }
    return tb::parse_text(v);
}

std::string shown_statement(const tb::Statement& s, const fs::path& relativeTo) {
    if (s.form == tb::Form::Empty) return "\"\" (no prebuilt C library)";
    if (s.form == tb::Form::Source) return "source (the platform's own packages of the layers)";
    if (s.form != tb::Form::Path) return s.text;
    if (!relativeTo.empty()) {
        std::error_code ec;
        auto rel = fs::relative(s.path, relativeTo, ec);
        if (!ec && !rel.empty() && !rel.generic_string().starts_with(".."))
            return rel.generic_string();
    }
    return s.path.generic_string();
}

SourceClass class_of(const tb::Statement& s) {
    if (s.originKind == "build-program") return SourceClass::Program;
    switch (s.form) {
        case tb::Form::Path:    return SourceClass::Custom;
        case tb::Form::Locator: return s.version == "system" ? SourceClass::Host : SourceClass::Pinned;
        case tb::Form::Package: return s.text.find('@') != std::string::npos ? SourceClass::Pinned
                                                                             : SourceClass::Managed;
        case tb::Form::Empty:   return SourceClass::Custom;
        case tb::Form::Source:  return SourceClass::Managed;
        case tb::Form::Default: return SourceClass::Managed;
    }
    return SourceClass::Managed;
}

std::string origin_text(const tb::Statement& s) {
    if (s.originKind == "env") return s.originKey;
    if (s.originFile.empty()) return s.originKey;
    return s.originLine > 0 ? std::format("{}:{}", s.originFile, s.originLine) : s.originFile;
}

// A sysroot the project names and that is not there (design §3.8): where the
// statement is, what it resolved to, the three ways a team makes it exist,
// and how to use another one on this machine only.
std::string missing_path_message(const mcpp::toolchain::triple::Triple& t, const tb::Statement& s) {
    return std::format(
        "{}: [target.{}].sysroot = {{ path = ... }}\n"
        "       resolves to {}, which does not exist.\n"
        "       A sysroot a project names is the project's to provide. Common ways:\n"
        "         · publish it as a package in your index:  sysroot = \"acme:sysroot@1.0\"\n"
        "         · keep it in the repository (submodule/LFS) at that relative path\n"
        "         · agree on a path for the team (e.g. /opt/acme/sysroot)\n"
        "       To use another one on this machine only: {}=path:<dir>, or\n"
        "       [target.{}] sysroot = {{ path = \"<dir>\" }} in ~/.mcpp/config.toml",
        origin_text(s), t.str(), s.path.string(), target_env_name(t, "SYSROOT"), t.str());
}

// THE TABLE THAT STATES A BASE FOR THIS TARGET among those written under a
// selector and not a row's name (`[target.'cfg(os = "openkal")']`): the most
// specific one the target meets (SPEC-004 §3.1.1). The row's own table is
// asked before this one.
template <class Table>
const std::pair<const std::string, Table>*
selected_base_table(const cfgpred::Ctx& ctx, const std::map<std::string, Table>& tables) {
    const std::pair<const std::string, Table>* best = nullptr;
    for (auto const& entry : tables) {
        if (!entry.second.sysrootDeclared || !cfgpred::matches(entry.first, ctx)) continue;
        if (!best || mcpp::manifest::cfg::specificity(entry.first) >= mcpp::manifest::cfg::specificity(best->first))
            best = &entry;
    }
    return best;
}

} // namespace

std::expected<tb::Statement, std::string>
base_statement(PrepareState& state, const mcpp::toolchain::triple::Triple& t) {
    const auto key = t.str();
    if (state.baseStatement && state.baseStatementFor == key
        && !(state.baseStatementProvisional && !state.packages.empty()))
        return *state.baseStatement;
    bool provisional = false;   // the engine's tier, asked before the graph is known
    auto settle = [&](std::expected<tb::Statement, std::string> s)
        -> std::expected<tb::Statement, std::string> {
        if (!s) return s;
        *s = tb::normalise(t, std::move(*s));
        if (auto why = tb::refusal(t, *s)) {
            refusal::record(refusal::Code::TargetBase);
            return std::unexpected(std::format("{} (stated in {})", *why, origin_text(*s)));
        }
        state.baseStatement = *s;
        state.baseStatementFor = key;
        state.baseStatementProvisional = provisional;
        return s;
    };
    auto stamped = [&](std::expected<tb::Statement, std::string> s, std::string kind,
                       std::string file, int line, std::string originKey)
        -> std::expected<tb::Statement, std::string> {
        if (!s) return std::unexpected(std::format("{}{}: {}", file.empty() ? originKey : file,
                                                   line > 0 ? std::format(":{}", line) : "", s.error()));
        s->originKind = std::move(kind);
        s->originFile = std::move(file);
        s->originLine = line;
        s->originKey  = std::move(originKey);
        return s;
    };
    auto of_platform = [&]() -> std::expected<tb::Statement, std::string> {
        auto const& o = state.platformData.sysroot.origin;
        auto s = stamped(tb::parse_text(state.platformData.sysroot.value), "platform", o.file,
                         o.line, "[platform].sysroot");
        if (s) s->provides = state.platformData.sysrootProvides;
        return settle(std::move(s));
    };
    // The graph of a build program, and of a tool on a system that starts
    // images itself, reads one base, the prebuilt form its host platform
    // states: its C library and C++ run-time (SPEC-013 §4.2, B3).
    if ((state.overrides.build_program_graph || state.overrides.programs_under_platform)
        && state.platformEarly && state.platformData.sysroot.set)
        return of_platform();
    // The host graph never reads the target's base (§3.6).
    if (state.overrides.host_target || state.overrides.tool_depth > 0)
        return settle(tb::Statement{});

    // 1. Overrides (`--sysroot` is `MCPP_SYSROOT`).
    for (auto name : {target_env_name(t, "SYSROOT"), std::string("MCPP_SYSROOT")}) {
        const auto e = mcpp::invocation::get(name);
        if (auto v = override_value(e ? std::string_view(*e) : std::string_view{}))
            return settle(stamped(std::move(*v), "env", {}, 0, name));
    }
    // 2. The project: the target row, a selector the target meets, then the
    //    toolchain's own statement.
    auto of_project = [&](const mcpp::manifest::TargetEntry& e, std::string_view selector) {
        auto s = stamped(tb::parse_text(e.sysroot), "manifest", state.m->sourcePath.string(),
                         e.sysrootLine, std::format("[target.{}].sysroot", selector));
        if (s) s->provides = e.sysrootProvides;
        return settle(std::move(s));
    };
    if (auto* e = find_target_entry(*state.m, t); e && e->sysrootDeclared) return of_project(*e, key);
    if (auto* e = selected_base_table(platform_cfg_context(state), state.m->targetOverrides))
        return of_project(e->second, e->first);
    if (state.localToolchain && !state.localToolchain->sysroot.empty()) {
        auto const& o = state.localToolchainOrigin;
        return settle(stamped(tb::parse_text("path:" + state.localToolchain->sysroot),
                              o.originKind == "build-program" ? "build-program" : "toolchain",
                              o.originFile, o.originLine, "[toolchain] sysroot"));
    }
    if (!state.programSysroot.empty()) {
        auto const& o = state.programSysrootOrigin;
        auto text = state.programSysroot;
        auto parsed = names_a_file_path(text) && !text.starts_with("path:")
            ? tb::parse_text("path:" + fs::path(text).lexically_normal().generic_string())
            : tb::parse_text(text);
        return settle(stamped(std::move(parsed), "build-program", o.originFile, o.originLine,
                              "mcpp:toolchain=sysroot"));
    }
    // 3. This machine's defaults.
    auto of_machine = [&](const auto& d, std::string_view selector) {
        auto s = stamped(tb::parse_text(d.sysroot), "config", d.sysrootFile.string(),
                         d.sysrootLine, std::format("[target.{}].sysroot", selector));
        if (s) s->provides = d.sysrootProvides;
        return settle(std::move(s));
    };
    if (auto cfg = state.get_cfg(false); cfg) {
        for (auto const& [k, d] : (*cfg)->targetDefaults) {
            if (!d.sysrootDeclared) continue;
            auto kt = mcpp::toolchain::triple::parse(k);
            if (!(kt ? kt->str() == key : k == key)) continue;
            return of_machine(d, key);
        }
        if (auto* e = selected_base_table(platform_cfg_context(state), (*cfg)->targetDefaults))
            return of_machine(e->second, e->first);
    }
    // 4. The engine's, the more specific first: the `sysroot` of the provider
    //    that serves the identity here (SPEC-016 §3; a platform gives each
    //    identity its own base this way, design 2026-11-10 E5), then the
    //    platform's `sysroot` (SPEC-013 §2). A provider's sysroot is a statement
    //    only where the row's base is rendered from one (gnu-sysroot,
    //    driver-internal); a bare-metal row's C library stays the row's
    //    (`effective_sysroot`).
    //    An engine default yields to a dependency graph that supplies the
    //    system (a C library composed over a kernel interface), as the row's
    //    toolchain convention does: a base would be a second C library. Asked
    //    before the graph is loaded, the answer is provisional: it is asked
    //    again once the graph is known.
    provisional = state.packages.empty();
    if (!graph_supplies_system(state)) {
        const auto address = tb::row_base(t).address;
        const auto identity = state.targetChoice.identity.empty() ? key : state.targetChoice.identity;
        for (auto const* p : mcpp::toolchain::target::providers()) {
            if (p->name != state.targetChoice.provider || !mcpp::toolchain::target::serves(*p, identity))
                continue;
            if ((address == tb::Address::GnuSysroot || address == tb::Address::DriverInternal)
                && (p->sysroot.starts_with("xim:") || p->sysroot.starts_with("path:")))
                return settle(stamped(tb::parse_text(std::string(p->sysroot)),
                                      p->platform.empty() ? "provider" : "platform", {}, 0,
                                      std::format("the provider '{}' of {}", p->name, identity)));
            break;
        }
    }
    if (state.platformEarly && state.platformData.sysroot.set) return of_platform();
    return settle(tb::Statement{});
}

std::optional<tb::Statement> base_package_stated_for(PrepareState& state, const mcpp::toolchain::triple::Triple& t) {
    const auto ctx = cfgpred::context_for(t.str());
    const auto package = [](std::string_view text) -> std::optional<tb::Statement> {
        auto s = tb::parse_text(text);
        if (!s || (s->form != tb::Form::Package && s->form != tb::Form::Path)) return std::nullopt;
        return *s;
    };
    if (auto* e = find_target_entry(*state.m, t); e && e->sysrootDeclared) return package(e->sysroot);
    if (auto* e = selected_base_table(ctx, state.m->targetOverrides)) return package(e->second.sysroot);
    auto cfg = state.get_cfg(false);
    if (!cfg) return std::nullopt;
    for (auto const& [k, d] : (*cfg)->targetDefaults)
        if (auto kt = mcpp::toolchain::triple::parse(k); d.sysrootDeclared && kt && *kt == t) return package(d.sysroot);
    if (auto* e = selected_base_table(ctx, (*cfg)->targetDefaults)) return package(e->second.sysroot);
    return std::nullopt;
}

const std::string* base_statement_text(PrepareState& state, const mcpp::toolchain::triple::Triple& t) {
    auto s = base_statement(state, t);
    if (!s || !s->stated()) return nullptr;
    // A `std::string` that outlives the call: the memoised statement's.
    return &state.baseStatement->text;
}

namespace {

// The driver and the flags that choose its target, without any sysroot: what
// a measurement asks.
std::vector<std::string> driver_base(const mcpp::toolchain::Toolchain& tc) {
    std::vector<std::string> v{tc.binaryPath.string()};
    for (auto& w : mcpp::toolchain::driver_self_words(tc)) v.push_back(std::move(w));
    if (mcpp::toolchain::is_clang(tc)) v.push_back("--no-default-config");
    if (!tc.crossTargetFlag.empty()) v.push_back(tc.crossTargetFlag);
    return v;
}

// A BASE PACKAGE (design 2026-11-10 E5, SPEC-002 §2.5): a sysroot whose root
// carries a package manifest. It is read as any package is: `provides` answers
// its layers, and its `[build]` keys mean what they mean for any supplier --
// `include_dirs` the C++ library's headers, `ldflags` its libraries,
// `std-module*` the std module, `compiler_runtime_dir` where the compiler
// runtime stands -- with paths relative to the package root, which is the
// sysroot. Nothing in the manifest marks the role: being named where a sysroot
// is named is the role. false: no manifest, an ordinary base.
std::expected<bool, std::string>
read_base_package(const fs::path& dir, tb::Resolution::Layers& out) {
    std::error_code ec;
    const auto manifest = dir / "mcpp.toml";
    if (!fs::is_regular_file(manifest, ec)) return false;
    auto m = mcpp::manifest::load(manifest);
    if (!m) return std::unexpected(std::format("{}: {}", manifest.string(), m.error().message));
    out.ref = std::format("{}@{}", m->package.name, m->package.version);
    for (auto const& p : m->provides) {
        auto take = [&](std::string_view layer, std::string& into) {
            const auto k = std::string("mcpp:") + std::string(layer) + "=";
            if (p.starts_with(k)) into = p.substr(k.size());
        };
        take("c-abi", out.cAbi);
        take("c++-abi", out.cxx);
        take("compiler-runtime", out.compilerRuntime);
    }
    auto const& b = m->buildConfig;
    for (auto const& d : b.includeDirs) out.cxxIncludes.push_back(dir / d);
    out.ldflags = b.ldflags;
    if (!m->stdModule.empty()) out.stdModule = dir / m->stdModule;
    if (!m->stdCompatModule.empty()) out.stdCompatModule = dir / m->stdCompatModule;
    out.stdModuleFlags = b.stdModuleFlags;
    if (!b.compilerRuntimeDir.empty()) out.compilerRuntimeDir = dir / b.compilerRuntimeDir;
    return true;
}

bool provides_c_abi(const tb::Statement& s, std::string* impl) {
    for (auto const& p : s.provides) {
        constexpr std::string_view k = "mcpp:c-abi=";
        if (p.starts_with(k)) { if (impl) *impl = p.substr(k.size()); return true; }
    }
    return false;
}

// The directory a package statement names: where its payload stands, and,
// when `install`, installed through the channel a row's toolchain pin uses
// (`MCPP_NO_AUTO_INSTALL` and offline are the fetcher's to decide, as they
// are there). One resolution for every statement that names a package -- a
// base, the system's headers, a runner's packages.
std::expected<fs::path, std::string>
package_dir_in(const mcpp::config::GlobalConfig& cfg, const std::string& ref, bool install) {
    auto xl = mcpp::config::make_xlings_env(cfg);
    if (!install) {
        if (auto d = mcpp::provider::payload(*mcpp::provider::open(xl), mcpp::provider::parse_ref(ref)))
            return *d;
        return std::unexpected(std::format("the package {} is not installed", ref));
    }
    mcpp::fetcher::Fetcher f(cfg);
    mcpp::fetcher::InstallProgressHandler progress;
    if (auto p = f.resolve_xpkg_path(ref, mcpp::fetcher::PayloadIntent::Use, &progress))
        return p->root;
    if (auto d = mcpp::provider::payload(*mcpp::provider::open(xl), mcpp::provider::parse_ref(ref)))
        return *d;
    return std::unexpected(std::format("the package {} could not be installed", ref));
}

} // namespace

std::expected<fs::path, std::string>
package_dir(PrepareState& state, const std::string& ref, bool install) {
    auto cfg = state.get_cfg(true);
    if (!cfg) return std::unexpected(cfg.error());
    return package_dir_in(**cfg, ref, install);
}

std::expected<fs::path, std::string> package_root(const std::string& ref, bool install) {
    auto cfg = mcpp::config::load_or_init(/*quiet=*/true);
    if (!cfg) return std::unexpected(cfg.error().message);
    return package_dir_in(*cfg, ref, install);
}

const mcpp::toolchain::target::Provider* chosen_provider(const PrepareState& state) {
    if (state.targetChoice.provider.empty()) return nullptr;
    const auto host = mcpp::toolchain::target::host_pair(mcpp::toolchain::triple::host_triple().os,
                                                         mcpp::toolchain::platform::host_arch);
    const mcpp::toolchain::target::Provider* named = nullptr;
    for (auto const* p : mcpp::toolchain::target::providers()) {
        if (p->name != state.targetChoice.provider
            || !mcpp::toolchain::target::serves(*p, state.targetChoice.identity))
            continue;
        const auto dash = state.targetChoice.identity.find('-');
        if (mcpp::toolchain::target::available_on(*p, host, state.targetChoice.identity.substr(0, dash)))
            return p;
        if (!named) named = p;
    }
    return named;
}

// THE ONE RESOLUTION (§4.2 steps 5-7) for the rows whose base the engine
// renders itself: a gnu-sysroot (Linux), and the identity and report of every
// other stated base. The Apple, MSVC and multilib rows locate theirs where
// they always did, now from the same statement; this records what they found.
std::expected<void, std::string> step2_resolve_base(PrepareState& state) {
    if (!state.tc) return {};
    auto& tc = *state.tc;
    auto tt = mcpp::toolchain::triple::parse(tc.targetTriple);
    if (!tt) return {};
    const auto row = tb::row_base(*tt);
    tc.base.address = row.address;
    auto stmt = base_statement(state, *tt);
    if (!stmt) return std::unexpected(stmt.error());
    if (!stmt->stated()) return {};
    tc.base.form = stmt->form;
    tc.base.text = stmt->text;
    // A NAMED SubOS AND A STATED BASE ANSWER DIFFERENT QUESTIONS (§3.3): the
    // SubOS supplies what the compiler and the build's tools run on, the base
    // what the artifact is built against. Said once, so neither is mistaken
    // for having been ignored.
    if (state.runtimeBindingSnapshot.selection.mode
            != mcpp::provider::runtime::RuntimeSelection::Mode::McppDefault
        && row.address == tb::Address::GnuSysroot)
        mcpp::ui::info("note", std::format(
            "[xlings] subos '{}' supplies the host's tools; the artifact is built against "
            "the stated sysroot {}", state.runtimeBindingSnapshot.selection.subosName,
            stmt->text));

    const auto root = state.root ? *state.root : fs::path{};
    SourceDecision d;
    d.subject    = "sysroot";
    d.value      = shown_statement(*stmt, root);
    d.cls        = class_of(*stmt);
    d.originKind = stmt->originKind;
    d.originFile = stmt->originFile;
    d.originLine = stmt->originLine;
    d.originKey  = stmt->originKey;

    // A PACKAGE OF THE GRAPH (`step4b_apply_platform`): it supplies its layers
    // there, and nothing of it is the driver's. The statement is recorded, and
    // said where the package is taken: it may give way to the graph's, which it
    // may have done before this toolchain was resolved.
    if (row.address == tb::Address::Graph) {
        d.announce = false;
        if (!state.graphBaseNotTaken.empty()) {
            tc.base.form = tb::Form::Default;
            tc.base.text.clear();
            d.detail = state.graphBaseNotTaken;
            d.cls = SourceClass::Managed;
        }
        record_source(state, std::move(d));
        return {};
    }

    // The identity a non-rendered base contributes: its statement and where it
    // was found. The Linux branch below replaces it with a measured one.
    auto record_identity = [&](std::string measured, std::vector<fs::path> evidence,
                               std::vector<fs::path> hostDirs = {}) {
        tc.base.identity = tb::identity_of(tc.base.text, tc.base.root, evidence, measured);
        auto target = state.targetRuntimeBinding.value_or(state.runtimeBindingSnapshot);
        // The host's base loads through the host's loader, which searches the
        // host's directories itself: the binding names no private loader, so
        // closure validation models those directories.
        const bool hostBase = !hostDirs.empty();
        mcpp::runtime::bind_target_base(target, {
            .runtimeId = tc.base.runtime == tb::Runtime::Binding && tc.base.libc == "glibc"
                             && !tc.base.libcVersion.empty()
                           ? std::format("glibc@{}", tc.base.libcVersion) : std::string{},
            .loader = tc.base.loader,
            .libraryDirs = hostBase ? hostDirs : tc.base.runtimeDirs,
            .identity = tc.base.identity,
            .binding = tc.base.runtime == tb::Runtime::Binding,
            .host = hostBase,
        });
        state.targetRuntimeBinding = std::move(target);
        tc.runtimeContractHash = state.targetRuntimeBinding->contractHash;
    };

    if (row.address == tb::Address::AppleIsysroot) {
        if (stmt->form != tb::Form::Locator && stmt->form != tb::Form::Path) {
            // A package or "" on an Apple row: the meaning it always had,
            // which names no SDK. Stated, so reported; not a located base.
            tc.base.form = tb::Form::Default;
            tc.base.text.clear();
            record_source(state, std::move(d));
            return {};
        }
        tc.base.runtime = tb::Runtime::Floor;
        const bool cross = !tc.base.apple.root.empty();
        tc.base.root = cross ? tc.base.apple.root : state.appleSdkLocated.value_or(fs::path{});
        tc.base.libc = "libSystem";
        d.detail = std::format("{} {}", tc.base.apple.name.empty() ? std::string(row.family) : tc.base.apple.name,
                               tc.base.apple.version);
        record_identity(tc.base.apple.version, {tc.base.root / "SDKSettings.json"});
        record_source(state, std::move(d));
        return {};
    }
    if (row.address == tb::Address::MsvcRoots) {
        tc.base.runtime = tb::Runtime::Floor;
        tc.base.root = tc.base.msvc.toolsDir;
        d.detail = std::format("msvc {}", tc.base.msvc.toolsVersion);
        record_identity(tc.base.msvc.toolsVersion + " " + tc.base.msvc.sdkVersion,
                        {tc.base.msvc.toolsDir, tc.base.msvc.sdkRoot});
        record_source(state, std::move(d));
        return {};
    }
    if (row.address == tb::Address::Multilib) {
        tc.base.runtime = tb::Runtime::None;
        tc.base.root = tc.base.multilibRoot;
        d.detail = tc.base.package;
        record_identity(tc.base.package, {tc.base.multilibInclude, tc.base.multilibLib});
        record_source(state, std::move(d));
        return {};
    }
    // A BASE PACKAGE ON A ROW WHOSE DRIVER RESOLVES ITS OWN SYSTEM (E9): the
    // MinGW-w64 rows. The base is the driver's sysroot as the paired payload
    // is, with the run-times its layers state; nothing is measured, the
    // package's statement is the declaration (§3.4).
    if (row.address == tb::Address::DriverInternal
        && (stmt->form == tb::Form::Package || stmt->form == tb::Form::Path)) {
        fs::path dir = stmt->form == tb::Form::Path ? fs::path(stmt->path) : fs::path{};
        if (stmt->form == tb::Form::Package) {
            auto p = package_dir(state, stmt->text, true);
            if (!p) return std::unexpected(std::format("[target.{}].sysroot = \"{}\": {}",
                                                       tt->str(), stmt->text, p.error()));
            dir = *p;
        }
        tc.base.layers = {};
        auto b = read_base_package(dir, tc.base.layers);
        if (!b) {
            refusal::record(refusal::Code::TargetBase);
            return std::unexpected(std::format("[target.{}].sysroot = \"{}\": {}", tt->str(), stmt->text,
                                               b.error()));
        }
        if (*b && mcpp::toolchain::is_mingw_target(tc)) {
            tc.pairedSysroot = dir;
            tc.base.runtime = tb::Runtime::None;
            tc.base.libc = tc.base.layers.cAbi;
            if (!tc.base.layers.cxx.empty()) {
                tc.stdlibId = tc.base.layers.cxx;
                std::error_code ec;
                if (!tc.base.layers.stdModule.empty() && fs::is_regular_file(tc.base.layers.stdModule, ec))
                    tc.set_std_modules(tc.base.layers.stdModule, tc.base.layers.stdCompatModule);
                else
                    tc.clear_std_modules();
            }
            d.detail = std::format("{} ({})", tc.base.libc, tc.base.layers.ref);
            record_identity(tc.base.layers.ref, {dir / "mcpp.toml"});
            record_source(state, std::move(d));
            return {};
        }
        tc.base.layers = {};
    }
    if (row.address != tb::Address::GnuSysroot || stmt->form == tb::Form::Empty) {
        // The empty form, and a package on a row whose SDK resolves its own
        // system: accepted as they always were, and stated.
        record_source(state, std::move(d));
        return {};
    }

    // ── gnu-sysroot ────────────────────────────────────────────────────────
    fs::path dir;
    std::error_code ec;
    if (stmt->form == tb::Form::Locator) {
        dir = "/";
    } else if (stmt->form == tb::Form::Path) {
        dir = stmt->path;
        if (!fs::is_directory(dir, ec)) {
            refusal::record(refusal::Code::TargetBase);
            return std::unexpected(missing_path_message(*tt, *stmt));
        }
    } else {
        auto p = package_dir(state, stmt->text, true);
        if (!p) return std::unexpected(std::format("[target.{}].sysroot = \"{}\": {}",
                                                   tt->str(), stmt->text, p.error()));
        dir = *p;
    }
    tc.base.layers = {};
    const auto basePackage = read_base_package(dir, tc.base.layers);
    if (!basePackage) {
        refusal::record(refusal::Code::TargetBase);
        return std::unexpected(std::format("[target.{}].sysroot = \"{}\": {}", tt->str(), stmt->text,
                                           basePackage.error()));
    }
    // What this machine's own loader starts: a Linux ABI whose programs run on another system
    // (`execution`, as Android's and OpenHarmony's do) is no such row, whatever the processor.
    const bool native = tt->os == "linux" && tt->loads_on_host();
    const bool staticLink = state.m->buildConfig.linkage == "static";
    const auto probeDir = state.workRoot / "target" / ".mcpp-base";

    tc.base.libc.clear();
    tc.base.libcVersion.clear();
    std::vector<fs::path> evidence;
    std::vector<fs::path> hostLibcDirs;
    std::string impl;
    // A BASE PACKAGE HAS ONE READING (SPEC-002 §2.5): its manifest states that
    // the package root is the sysroot, so it is rendered as one whatever its
    // directories are called. The layout is consulted only for a directory
    // that states nothing about itself.
    if (!*basePackage && tb::is_payload_layout(dir)) {
        // The ecosystem's own layout: a glibc package (`xim:glibc@2.39`). It
        // is linked as the default base is, from its own directories.
        tc.base.payload = tb::payload_layout_paths(dir);
        tc.base.root.clear();
        auto v = driver_base(tc);
        v.push_back("-isystem" + tc.base.payload->glibcInclude.string());
        fs::create_directories(probeDir, ec);
        { std::ofstream os(probeDir / "mcpp-base-probe.c"); os << "#include <stdio.h>\n"; }
        v.insert(v.end(), {"-E", "-dM", "-x", "c", (probeDir / "mcpp-base-probe.c").string()});
        auto r = mcpp::run::capture_stdout(v);
        if (r.exit_code == 0)
            if (auto f = tb::classify_macros(tb::parse_defines(r.output))) {
                tc.base.libc = f->impl;
                tc.base.libcVersion = f->version;
            }
        tc.base.loader = mcpp::toolchain::resolve_loader(tc.base.payload->glibcLib, tt->str());
        tc.base.runtimeDirs = {tc.base.payload->glibcLib};
        evidence = {tc.base.payload->glibcInclude / "features.h", tc.base.loader,
                    tc.base.payload->glibcLib / "libc.so.6"};
    } else {
        auto m = tb::measure_gnu(driver_base(tc), *tt, dir,
                                 mcpp::toolchain::is_clang(tc), probeDir);
        if (!m.cAbiFound && !provides_c_abi(*stmt, &impl) && tc.base.layers.cAbi.empty()) {
            refusal::record(refusal::Code::TargetBase);
            return std::unexpected(std::format(
                "[target.{}].sysroot = {} ({}): {} supplies no C library the compiler can find "
                "(no crt1.o), so it is a library prefix rather than a sysroot.\n"
                "       A library prefix is a dependency; a sysroot supplies the C library. If this "
                "directory does supply one in a layout the driver does not know, say which:\n"
                "         sysroot = {{ path = \"{}\", provides = [\"mcpp:c-abi=<impl>\"] }}",
                tt->str(), d.value, origin_text(*stmt), dir.string(), dir.generic_string()));
        }
        tc.base.payload.reset();
        tc.base.root = dir;
        tc.base.multiarch = m.multiarch;
        tc.base.multiarchTuple = m.tuple;
        if (m.fact) { tc.base.libc = m.fact->impl; tc.base.libcVersion = m.fact->version; }
        tc.base.loader = m.loader;
        tc.base.runtimeDirs = m.runtimeDirs;
        evidence = m.evidence;
        // The host's own root binds through the standard loader path and the
        // loader's own search: nothing to name in RUNPATH, and nothing private
        // about the loader. The libc directory is kept for closure validation.
        if (stmt->form == tb::Form::Locator) {
            hostLibcDirs = tc.base.runtimeDirs;
            tc.base.runtimeDirs.clear();
            if (auto std = mcpp::toolchain::distro_loader_path(tt->str());
                !std.empty() && fs::exists(std, ec))
                tc.base.loader = std;
        }
    }

    // THE LOADER AN ARTIFACT NAMES IS A PATH ON THE MACHINE THAT RUNS IT
    // (SPEC-016 §6). A native dynamic link names the base's own loader, where
    // it stands; an artifact this machine does not load names the row's
    // `loader`, and no directory of this machine enters it.
    tc.base.interpreter.clear();
    if (!native && !staticLink)
        if (auto const* r = mcpp::toolchain::target::find_row(tt->str()))
            tc.base.interpreter = std::string(r->loader);
    // THE PAYLOAD'S RUN-TIME DIRECTORIES ARE ITS HOST'S. A retargetable driver
    // discovers them for the machine it runs on (`lib/<host triple>`), and a
    // base of another machine takes none of them: on the link they precede the
    // base's own (measured: the x86_64 libatomic.a ahead of the sysroot's on an
    // aarch64 link), and in the artifact they are a RUNPATH of this machine.
    // Decided here, where the base is resolved, so no renderer asks again.
    if (!native && mcpp::toolchain::is_clang(tc)) tc.linkRuntimeDirs.clear();
    // A base package's own `provides` is its declaration, as a statement's is.
    if (tc.base.libc.empty() && !tc.base.layers.cAbi.empty()) tc.base.libc = tc.base.layers.cAbi;
    // ITS C++ RUN-TIME STANDS WHERE THE PAYLOAD'S WOULD (E5): the std module is
    // the base's, or there is none -- the payload's module was built from
    // another release of the library than the base's headers.
    if (!tc.base.layers.cxx.empty()) {
        tc.stdlibId = tc.base.layers.cxx;
        if (!tc.base.layers.stdModule.empty() && fs::is_regular_file(tc.base.layers.stdModule, ec))
            tc.set_std_modules(tc.base.layers.stdModule, tc.base.layers.stdCompatModule);
        else
            tc.clear_std_modules();
    }
    // A declaration checks a measurement and stands in for one that cannot be
    // made (§3.4).
    if (std::string declared; provides_c_abi(*stmt, &declared)) {
        if (!tc.base.libc.empty() && declared != tc.base.libc) {
            refusal::record(refusal::Code::TargetBase);
            return std::unexpected(std::format(
                "[target.{}].sysroot ({}) provides mcpp:c-abi={}, and the C library measured there "
                "is {} {}", tt->str(), origin_text(*stmt), declared, tc.base.libc, tc.base.libcVersion));
        }
        if (tc.base.libc.empty()) tc.base.libc = declared;
    }
    const auto rowLibc = std::string(row.family);
    if (!rowLibc.empty() && !tc.base.libc.empty() && tc.base.libc != rowLibc
        && (tc.base.libc == "glibc" || tc.base.libc == "musl")) {
        refusal::record(refusal::Code::TargetBase);
        return std::unexpected(std::format(
            "[target.{}].sysroot ({}) supplies {} {}; a {} row is built on {}. Name the row that "
            "matches the C library (e.g. --target {}-linux-{}).",
            tt->str(), origin_text(*stmt), tc.base.libc, tc.base.libcVersion, tt->str(), rowLibc,
            tt->arch, tc.base.libc == "glibc" ? "gnu" : "musl"));
    }
    tc.base.runtime = !native || staticLink ? (native ? tb::Runtime::None : tb::Runtime::Floor)
                                            : tb::Runtime::Binding;
    if (tc.base.runtime == tb::Runtime::Binding && tc.base.loader.empty()) {
        refusal::record(refusal::Code::TargetBase);
        return std::unexpected(std::format(
            "[target.{}].sysroot = {} ({}): no dynamic loader ({}) was found in {}, and a "
            "native dynamic artifact loads its C library through the sysroot's own loader.\n"
            "       Link statically ([target.{}] linkage = \"static\"), or use a sysroot that "
            "carries its loader.",
            tt->str(), d.value, origin_text(*stmt), mcpp::toolchain::loader_filename(tt->str()),
            dir.string(), tt->str()));
    }

    // THE LAYERS BELOW MUST FIT (§4.8): the compiler's own runtime requires a
    // C library version, and a base older than that cannot serve it. Refused
    // here, naming both, rather than inside `std.cc` (scenario I). A base that
    // brings its own C++ run-time (E5) serves it.
    if (tc.base.libc == "glibc" && !tc.base.libcVersion.empty() && tc.base.layers.cxx.empty()) {
        auto floor = tb::compiler_runtime_glibc_floor(driver_base(tc), tc.stdlibId);
        if (!floor.version.empty() && tb::compare_versions(floor.version, tc.base.libcVersion) > 0) {
            refusal::record(refusal::Code::TargetBase);
            return std::unexpected(std::format(
                "[target.{}].sysroot ({}): {} {}'s runtime requires glibc >= {}\n"
                "       ({}: GLIBC_{}), and this sysroot provides glibc {}.\n"
                "       Use a compiler built against glibc {} or older, or a newer sysroot.",
                tt->str(), origin_text(*stmt), tc.compiler_name(), tc.version, floor.version,
                floor.from.filename().string(), floor.version, tc.base.libcVersion,
                tc.base.libcVersion));
        }
    }

    d.detail = tc.base.libcVersion.empty() ? tc.base.libc
                                           : std::format("{} {}", tc.base.libc, tc.base.libcVersion);
    record_identity(std::format("{} {} {} {}", tc.base.libc, tc.base.libcVersion,
                                tc.base.multiarch ? tc.base.multiarchTuple : "",
                                tb::runtime_name(tc.base.runtime)),
                    std::move(evidence), std::move(hostLibcDirs));
    record_source(state, std::move(d));
    return {};
}

// THE EXECUTION HOST'S WRAPPER (§3.7): the same tiers as the base, minus the
// engine's (an execution host is never a default). In the environment, empty
// is unset and `none` clears what the project or the machine said.
std::expected<void, std::string> step2_resolve_run_under(PrepareState& state) {
    state.runUnder.clear();
    if (!state.tc || state.overrides.host_target || state.overrides.tool_depth > 0) return {};
    auto tt = mcpp::toolchain::triple::parse(state.tc->targetTriple);
    if (!tt) return {};
    const auto key = tt->str();
    SourceDecision d;
    d.subject = "run_under";
    d.cls = SourceClass::Custom;
    d.announce = false;   // announced when something is run through it
    auto decide = [&](std::vector<std::string> argv) {
        state.runUnder = std::move(argv);
        if (state.runUnder.empty()) return;
        std::string shown;
        for (auto const& a : state.runUnder) shown += (shown.empty() ? "" : " ") + a;
        d.value = std::move(shown);
        state.runUnderOrigin = d;
        record_source(state, std::move(d));
    };
    const auto envName = target_env_name(*tt, "RUN_UNDER");
    if (auto e = mcpp::invocation::get(envName)) {
        std::string_view v(*e);
        if (v == "none") return {};
        std::vector<std::string> argv;
        std::string cur;
        for (char c : v) {
            if (c == ' ' || c == '\t') { if (!cur.empty()) argv.push_back(std::exchange(cur, {})); }
            else cur += c;
        }
        if (!cur.empty()) argv.push_back(cur);
        d.originKind = "env";
        d.originKey = envName;
        decide(std::move(argv));
        return {};
    }
    if (auto* e = find_target_entry(*state.m, *tt); e && !e->runUnder.empty()) {
        d.originKind = "manifest";
        d.originFile = state.m->sourcePath.string();
        d.originLine = e->runUnderLine;
        decide(e->runUnder);
        return {};
    }
    if (auto cfg = state.get_cfg(false); cfg) {
        for (auto const& [k, td] : (*cfg)->targetDefaults) {
            if (td.runUnder.empty()) continue;
            auto kt = mcpp::toolchain::triple::parse(k);
            if (!(kt ? kt->str() == key : k == key)) continue;
            d.originKind = "config";
            d.originFile = td.runUnderFile.string();
            d.originLine = td.runUnderLine;
            decide(td.runUnder);
            return {};
        }
    }
    return {};
}

// ── The kernel headers (design 2026-11-22 §3.1-§3.6) ─────────────────────────
//
// ON A SYSTEM THAT PUBLISHES ITS KERNEL HEADERS APART FROM ITS C LIBRARY (the
// system row's `kernel-abi` data; Linux), the headers a build compiles against
// are decided here, once, after the target side: the statement
// (`[target.<selector>.layers] kernel-abi`, a payload or a directory), else
// the first answerer of two -- the base's own headers, then the headers the
// toolchain's payload declares. The shared view of a home is not an answerer:
// its links are the home's history, and two toolchains of one home declare
// different versions. The decision is wired by the link model ahead of the
// base and measured by preprocessing, as the C library is (SPEC-006 §3.9.3).

namespace {

namespace mp = mcpp::manifest::platform;
namespace target = mcpp::toolchain::target;

// A payload's header directories for one architecture: that architecture's
// first, when the payload carries it, then the common ones. A payload without
// per-architecture directories carries its host's (the layout published
// before), so it serves only a build for this machine's architecture.
std::vector<fs::path> payload_header_dirs(const fs::path& root, const target::System::KernelAbi& k,
                                          std::string_view arch, std::string* why) {
    std::error_code ec;
    std::vector<fs::path> dirs;
    const auto common = k.include.empty() ? root : root / std::string(k.include);
    if (!k.archInclude.empty()) {
        std::string rel(k.archInclude);
        rel.replace(rel.find("{arch}"), 6, arch);
        if (fs::is_directory(root / rel, ec)) dirs.push_back(root / rel);
        else if (fs::is_directory(root / "arch", ec)) {
            if (why) *why = std::format("it carries no headers of {} ({} is absent)", arch, (root / rel).string());
            return {};
        }
    }
    if (dirs.empty() && arch != mcpp::toolchain::platform::host_arch) {
        if (why) *why = std::format("its layout carries the headers of {} only, the machine it was "
                                    "installed on", mcpp::toolchain::platform::host_arch);
        return {};
    }
    dirs.push_back(common);
    return dirs;
}

// The headers in effect, measured: the driver preprocesses a unit that
// includes the system's header, with the base's search path as the build
// renders it and `dirs` ahead of it. nullopt: the header is not found there.
std::optional<tb::KernelVersion> measure_kernel_headers(const PrepareState& state,
                                                        const mcpp::toolchain::Toolchain& tc,
                                                        const target::System::KernelAbi& k,
                                                        const std::vector<fs::path>& dirs) {
    auto probeTc = tc;
    probeTc.base.kernel = {};
    probeTc.base.kernel.dirs = dirs;
    auto v = driver_base(tc);
    for (auto const& t : mcpp::toolchain::resolve_link_model(probeTc).compile_tokens(mcpp::toolchain::no_escape))
        v.push_back(t);
    // The unit is named by its content and kept in the temporary directory:
    // it is the same for every build, and a probe writes nothing into a
    // project's tree.
    const auto text = std::format("#if __has_include(<{0}>)\n#include <{0}>\n#endif\n", k.header);
    std::error_code ec;
    const auto unit = fs::temp_directory_path(ec)
        / std::format("mcpp-kernel-probe-{:016x}.c", std::hash<std::string>{}(text));
    if (!fs::is_regular_file(unit, ec)) {
        const auto partial = fs::path(unit).concat(std::format(".{:08x}", std::random_device{}()));
        { std::ofstream os(partial); os << text; }
        fs::rename(partial, unit, ec);
    }
    v.insert(v.end(), {"-E", "-dM", "-x", "c", mcpp::toolchain::no_escape(unit)});
    auto r = mcpp::run::capture_stdout(v);
    if (r.exit_code != 0) return std::nullopt;
    return tb::kernel_version(tb::parse_defines(r.output), k.version, k.packed, k.bits);
}

std::string layer_origin(const mp::LayerEntry& e) { return mcpp::platform::origin_text(e.origin); }

} // namespace

std::expected<void, std::string> step9_kernel_headers(PrepareState& state) {
    if (!state.tc || !state.targetSideResolved) return {};
    auto& tc = *state.tc;
    tc.base.kernel = {};
    auto tt = mcpp::toolchain::triple::parse(tc.targetTriple);
    if (!tt) return {};
    auto const& fields = state.platform.fields;
    const auto* sys = target::find_system(tt->os);
    const bool data = sys && sys->kernelAbi.stated();

    // A PREBUILT FORM IS ACCEPTED WHERE THE SYSTEM SAYS HOW TO MEASURE IT
    // (§3.1): the kernel-abi layer of such a system; no other layer, and no
    // layer of a system whose kernel interface is one SDK or base with its C
    // library. The engine asks the data, never a layer's or a system's name.
    const mp::LayerEntry* stated = nullptr;
    for (auto const& [layer, e] : fields.layers) {
        if (!prebuilt_layer(e)) continue;
        if (layer == "kernel-abi" && data) { stated = &e; continue; }
        refusal::record(refusal::Code::TargetBase);
        return std::unexpected(std::format(
            "{}: [target.<selector>.layers] {} = \"{}\" names a prebuilt supplier, and on {} {}.\n"
            "       What a prebuilt directory supplies there is stated with the base: "
            "[target.{}] sysroot = \"<package>@<version>\" or {{ path = \"<dir>\" }}; a layer of the "
            "graph is a package (\"<name>@<version>\").",
            layer_origin(e), layer, mp::display(e.ref), tt->str(),
            layer == "kernel-abi"
                ? std::format("the kernel interface of {} is part of its base, not a package of its own", tt->os)
                : std::format("only the kernel-abi layer of a system that publishes its kernel headers "
                              "apart from its C library takes one, not {}", layer),
            tt->str()));
    }
    if (!data) return {};
    // `kernel-abi = false`: the statement says the build has no such layer (a
    // freestanding arrangement), so there are no headers to decide or measure.
    if (auto it = fields.layers.find("kernel-abi"); it != fields.layers.end() && it->second.ref.off)
        return {};

    auto& ts = state.resolvedTargetSide;
    // ONE SUPPLIER PER LAYER (rule one): a package of the graph supplies the
    // layer (an openkal implementation), so a prebuilt one is a second.
    if (stated && ts.kernelAbi.fromGraph()) {
        refusal::record(refusal::Code::ExclusiveCapability);
        mcpp::targetside::Conflict c;
        c.layer = mcpp::targetside::CapLayer::KernelAbi;
        c.first = std::format("{} ({})", mp::display(stated->ref), layer_origin(*stated));
        c.firstVia = "stated as the layer";
        c.second = ts.kernelAbi.impl;
        return std::unexpected(mcpp::targetside::format_conflict(c));
    }
    // A C library of the graph is its own world: the base and its headers are
    // not this build's (openkal over a C library it carries). A kernel
    // interface of the graph over a prebuilt C library (an openkal
    // implementation on `*-linux-gnu`) leaves the base's C library in place,
    // and that library includes the kernel's headers: they are decided as the
    // base's component, and the layer stays the package's.
    const bool layerIsGraphs = ts.kernelAbi.fromGraph();
    if (!ts.cAbi.prebuilt()) {
        if (!stated) return {};
        refusal::record(refusal::Code::LayerRequirement);
        return std::unexpected(std::format(
            "{}: layers.kernel-abi = \"{}\" states the kernel headers beneath a prebuilt C library, "
            "and the C library of {} is the graph's ({}).\n"
            "       Its kernel interface is the one that package requires; remove the statement.",
            layer_origin(*stated), mp::display(stated->ref), tt->str(), ts.cAbi.impl));
    }

    auto const& k = sys->kernelAbi;
    tb::KernelHeaders kh;
    std::optional<tb::KernelVersion> measured;
    if (stated) {
        std::string why;
        if (!stated->ref.payload.empty()) {
            auto root = package_dir(state, stated->ref.payload, true);
            if (!root) return std::unexpected(std::format("{}: layers.kernel-abi = \"{}\": {}",
                                                          layer_origin(*stated), stated->ref.payload, root.error()));
            kh.dirs = payload_header_dirs(*root, k, tt->arch, &why);
            kh.supplier = stated->ref.payload;
        } else {
            kh.dirs = {fs::path(stated->ref.spec.path)};
            kh.supplier = std::format("path {}", stated->ref.spec.path);
        }
        kh.source = layer_origin(*stated);
        if (kh.dirs.empty()) {
            refusal::record(refusal::Code::TargetBase);
            return std::unexpected(std::format(
                "{}: layers.kernel-abi = \"{}\" cannot serve {}: {}.\n"
                "       State a version published with the headers of {}, or the directory of "
                "that architecture's headers: kernel-abi = {{ path = \"<dir>\" }}",
                kh.source, kh.supplier, tt->str(), why, tt->arch));
        }
        measured = measure_kernel_headers(state, tc, k, kh.dirs);
        const auto at = stated->ref.payload.rfind('@');
        if (!measured || (at != std::string::npos
                          && !tb::kernel_version_matches(*measured, stated->ref.payload.substr(at + 1)))) {
            refusal::record(refusal::Code::TargetBase);
            return std::unexpected(std::format(
                "{}: layers.kernel-abi = \"{}\": the headers measured there are {}.\n"
                "       The statement names what is compiled against, and the measurement must agree.",
                kh.source, kh.supplier,
                measured ? std::format("{} {}", tt->os, measured->text())
                         : std::format("absent (no <{}>)", k.header)));
        }
    } else {
        // 1. The base's own: a stated base, a toolchain's own sysroot, the
        //    host's root -- not the shared view, and not a payload layout,
        //    which carries the C library alone (the link model's PayloadFirst).
        const bool payloadLayout = mcpp::toolchain::resolve_link_model(tc).mode
                                   == mcpp::toolchain::CLibMode::PayloadFirst;
        if (!mcpp::toolchain::base_is_ecosystem_view(tc) && !payloadLayout) {
            measured = measure_kernel_headers(state, tc, k, {});
            if (measured) kh.supplier = tc.base.stated() ? "the base (sysroot)" : "the toolchain's sysroot";
        }
        // 2. The toolchain's declaration: the headers its payload was built
        //    with, by the reading `companions` uses (SPEC-006 §2.9). A
        //    payload that declares none is not answered by whatever version
        //    the store happens to hold. A compiler outside any store declares
        //    nothing; the home's newest headers answer for it, and the report
        //    says so.
        if (!measured && !k.package.empty()) {
            const auto marker = (fs::path(std::string(k.include)) / std::string(k.header)).generic_string();
            std::optional<fs::path> root;
            if (mcpp::provider::store_of(tc.binaryPath)) {
                if (mcpp::provider::declared_dependency(tc.binaryPath, k.package)) {
                    root = mcpp::provider::beside(tc.binaryPath, k.package, marker);
                    kh.source = "the toolchain's declaration";
                }
            } else {
                root = mcpp::provider::in_home_store(k.package, marker);
                kh.source = "the home's newest; the compiler is in no store";
            }
            std::string why;
            if (root) kh.dirs = payload_header_dirs(*root, k, tt->arch, &why);
            if (!kh.dirs.empty()) {
                measured = measure_kernel_headers(state, tc, k, kh.dirs);
                kh.supplier = std::format("{}@{}", k.package, root->filename().string());
            }
        }
        if (!measured) {
            refusal::record(refusal::Code::TargetBase);
            return std::unexpected(std::format(
                "[target.{}] has no kernel headers to compile against: the base carries none, and the toolchain "
                "{} declares none that serve {}.\n"
                "       State them for the target:\n"
                "\n"
                "           [target.{}.layers]\n"
                "           kernel-abi = \"xim:{}@<version>\"      # or {{ path = \"<dir>\" }}\n"
                "\n"
                "       or name a base that carries them ([target.{}] sysroot).",
                tt->str(), tc.label(), tt->arch, tt->str(), k.package.empty() ? "<package>" : std::string(k.package),
                tt->str()));
        }
    }
    kh.version = measured->text();
    // A statement is a prebuilt supplier the build names; a default is the
    // payload's, as the other layers the toolchain answers are.
    if (!layerIsGraphs) {
        ts.kernelAbi.version = kh.version;
        if (stated) ts.kernelAbi.origin = mcpp::targetside::Origin::Xpkg;
        ts.kernelAbi.impl = kh.source.empty() ? kh.supplier : std::format("{}, {}", kh.supplier, kh.source);
    }
    tc.base.kernel = std::move(kh);
    return {};
}

} // namespace mcpp::build
