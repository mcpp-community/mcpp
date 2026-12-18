// mcpp.toolchain.lifecycle — toolchain lifecycle operations
// (list / install / set-default / remove) + version-spec matching.
// Bodies moved verbatim from the CLI layer. Zero behavior change.

export module mcpp.toolchain.lifecycle;

import std;
import mcpp.config;
import mcpp.toolchain.registry;
import nlohmann.json;
import mcpp.runtime.binding;

namespace mcpp::toolchain {

// ─── Toolchain version-spec helpers ──────────────────────────────────
//
// Partial versions: `mcpp toolchain install gcc 15` must match
// the latest installed/available 15.x.y, `gcc 15.1` matches the latest
// 15.1.y, etc. Accept either `<comp> <ver>` (two positionals) or `<comp>@<ver>`
// (one positional with `@`) — both forms are normalised here.

// Pick the version from `available` that best matches `partial`:
//   ""       → highest version overall
//   "15"     → highest 15.X.Y
//   "15.1"   → highest 15.1.Y
//   "15.1.0" → exact match (or empty if not present)
// Empty result = no match.
// EXPORTED SO THAT "WHICH VERSION OF THIS FAMILY" HAS ONE ANSWER.
// `mcpp toolchain default llvm` resolves a bare family through these two, and
// `prepare_build` now has to answer the same question when the dependency graph
// asks for a compiler family by name. A second implementation there would be
// the same decision derived twice — the shape this codebase keeps paying for.
export
std::optional<std::string>
resolve_version_match(std::string_view partial,
                      std::vector<std::string> available);

// Enumerate installed `<pkgsDir>/xim-x-<name>/<version>/` subdirs.
export
std::vector<std::string>
list_installed_versions(const std::filesystem::path& pkgsDir,
                        std::string_view ximName);

// THE ONE RESOLUTION OF A TOOLCHAIN REQUEST (mcpp#988; design 2026-11-21,
// offline and toolchain defaults §3.4). `mcpp toolchain install`, `mcpp
// toolchain default` and a build all ask it, and it gives one answer: a
// partial version (`gcc@16`, `gcc@16.2`) is the newest RELEASE of the local
// index that it is a prefix of, installed when it is not; a prerelease
// (`17.0.0-20261108`) is selected only by its full key. They answered three
// ways before -- the index's newest, the newest installed, and whatever the
// payload manager kept active -- so `gcc@16` built with one version and was
// installed as another. With no readable index (offline, or never synced) the
// newest installed version answers, and the build says it did less.
//
// `installed` is the versions this home holds. Returns the version, or none
// when neither the index nor the home has a match.
export
std::optional<std::string>
resolve_toolchain_version(std::string_view requested,
                          const std::vector<std::string>& indexed,
                          const std::vector<std::string>& installed,
                          std::string_view what = {});

// The same, for a spec: its version resolved against this home's index and store.
export
mcpp::toolchain::ToolchainSpec
resolve_toolchain_spec(const mcpp::config::GlobalConfig& cfg, const mcpp::toolchain::ToolchainSpec& spec);

// ─── M4 #3: mcpp remove / mcpp update ───────────────────────────────────
// `cmd_remove` and `cmd_update` have moved to `mcpp.pm.commands` (PR-R5).

// ─── M4 #2: mcpp publish ────────────────────────────────────────────────
// ─── M5.5 #toolchain: mcpp toolchain install/list/default/remove ────────
//
// `mcpp toolchain` is dispatched as a single nested-subcommand handler
// (the App-level `toolchain` action calls this with the toolchain
// ParsedArgs that includes a populated `subcommand_name_`). This
// preserves the shared setup (cfg load + xlings bootstrap progress)

// ─── msvc@system: system-toolchain helpers ──────────────────────────────
//
// MSVC is located and identified, never installed/removed by mcpp. All four
// subcommands branch here before the xim-package path.

export bool remove_payload_tree(const std::filesystem::path& root,
                         std::error_code& ec);

// Delete `.trash-*` left behind by a removal that had to park a held payload.
// Takes the directory the payload lived IN (`<pkgs>/xim-x-<name>`), which is
// where park() puts them -- one place, one level, nothing to walk.
//
// Best-effort and run before a lifecycle operation rather than after one: by
// the next command the process that held the bytes is normally gone, so this
// is where they actually get freed.
export void sweep_parked_payloads(const std::filesystem::path& pkgRoot,
                           const std::filesystem::path& skeleton);

// The first entry that is still there after a failed removal. The error code
// alone says "Access is denied" and not by whom or to what, which is the
// difference between a report someone can act on and one they cannot.
//
// It does not probe by deleting. `remove_all` has already removed everything
// it could, so whatever SURVIVED is exactly what blocked it -- reporting the
// first survivor needs no further destruction. (An earlier version did probe
// by deleting, which turns a diagnostic into a second act of damage on a
// payload the caller may well want to keep and retry.)
export std::optional<std::filesystem::path>
first_undeletable(const std::filesystem::path& root);

// `json` SUPPRESSES EVERY HUMAN LINE AND EMITS THE SAME TWO TABLES AS DATA.
//
// The two tables here — installed toolchains, and target rows with their status
// — are what `tests/matrix/scan.sh` and four e2e tests need to know before they
// can ask anything. All of them read them by parsing this function's aligned
// columns with awk, which makes a column width a load-bearing part of the test
// suite. Two versions of one test disagreed on which column held the version,
// and the one that read `$NF` picked up `(default)` — a value that appears on
// exactly the row most likely to be chosen.
//
// ONE SOURCE, TWO RENDERINGS. The rows are built once above and rendered
// either way at the bottom; a second enumeration for the machine path is how
// the two come to disagree about what is installed.
export int toolchain_list(const mcpp::config::GlobalConfig& cfg,
                          bool json = false);

// THE RUNTIME A SUBOS DECLARES IS INSTALLED BY THE READER OF THE DECLARATION
// (mcpp#660).
//
// A SubOS declares its C runtime by exact version (`glibc@2.44.3`), and the
// toolchain fixup patches against the payload directory of that version. The
// declaration was read; the payload was never installed on purpose. The two
// install loops meant to do it passed `xim:glibc` without a version, which
// `Fetcher::resolve_xpkg_path` rejects, and the rejection was logged at debug
// level and discarded. The payload therefore arrived only as a side effect of
// xlings installing a toolchain whose recipe depends on glibc. A toolchain
// restored from a cache is not installed again, so the side effect did not
// happen and the fixup found no payload for the declared version. A directory
// scan that accepted any `2.44.x` for `2.44` concealed this until two
// revisions were present at once.
//
// This function installs the declared payload by its exact coordinate and
// re-resolves `binding` in place. It chooses nothing: the version is the
// SubOS's, and xlings performs the install. It does nothing when the binding
// already locates a payload, off Linux, and for a provider other than glibc,
// so a home in its normal state starts no process.
//
// A toolchain that runs on this runtime cannot start without it (design
// 2026-10-16 §7.2: its loader is the runtime's), so a failed install is the
// caller's error, naming the exact coordinate that provides the payload. The
// callers ask only for a toolchain that runs on it. Returns whether `binding`
// changed.
export std::expected<bool, std::string>
ensure_declared_runtime(const mcpp::config::GlobalConfig& cfg,
                        mcpp::runtime::RuntimeBinding& binding);

// `mcpp toolchain install <spec> [--target <triple>]` — install + fixups.
export int toolchain_install(const mcpp::config::GlobalConfig& cfg,
                             const std::string& pos0, const std::string& pos1,
                             const std::string& targetArg = {});

// `mcpp toolchain default <spec> [--target <triple>]` — persist the default
// (toolchain axis + target axis) pair.
export int toolchain_set_default(const mcpp::config::GlobalConfig& cfg,
                                 const std::string& pos0, const std::string& pos1,
                                 const std::string& targetArg = {});

// `mcpp toolchain remove <spec> [--target <triple>]` — uninstall a payload.
export int toolchain_remove(const mcpp::config::GlobalConfig& cfg,
                            const std::string& pos0,
                            const std::string& pos1,
                            const std::string& targetArg = {});

} // namespace mcpp::toolchain

module :private;

import mcpp.provider.roots;
import mcpp.fetcher;
import mcpp.fetcher.progress;
import mcpp.manifest;
import mcpplibs.os.platform;
import mcpp.toolchain.platform;
import mcpp.project;
import mcpp.toolchain.detect;
import mcpp.toolchain.msvc;
import mcpp.toolchain.triple;
import mcpp.toolchain.target_rows;
import mcpp.toolchain.target_schema;
import mcpp.toolchain.post_install;
import mcpp.ui;
import mcpp.diag;
import mcpp.wire;
import mcpp.log;
import mcpp.provider;
import mcpp.provider.select;
import mcpp.provider.runtime_selection;

namespace mcpp::toolchain {

// Split "X.Y.Z…" into integer components. A trailing "-musl" (or any other
// non-numeric tail) is dropped — the caller has already handled the libc
// flavour and we only care about the numeric prefix for matching.
std::vector<int> parse_version_components(std::string_view s) {
    std::vector<int> out;
    int cur = 0;
    bool any = false;
    for (char c : s) {
        if (c >= '0' && c <= '9') { cur = cur * 10 + (c - '0'); any = true; }
        else if (c == '.') {
            if (any) { out.push_back(cur); cur = 0; any = false; }
            else     { out.clear(); break; }
        } else {
            break; // non-numeric tail (e.g. "-musl")
        }
    }
    if (any) out.push_back(cur);
    return out;
}

std::optional<std::string>
resolve_version_match(std::string_view partial,
                      std::vector<std::string> available)
{
    if (available.empty()) return std::nullopt;
    auto want = parse_version_components(partial);
    auto matches = [&](const std::vector<int>& cand) {
        if (want.size() > cand.size()) return false;
        for (std::size_t i = 0; i < want.size(); ++i)
            if (cand[i] != want[i]) return false;
        return true;
    };
    std::optional<std::string>      best;
    std::vector<int>                bestVec;
    for (auto& v : available) {
        auto comps = parse_version_components(v);
        if (comps.empty()) continue;
        if (!matches(comps)) continue;
        if (!best || std::lexicographical_compare(
                bestVec.begin(), bestVec.end(), comps.begin(), comps.end()))
        {
            best    = v;
            bestVec = std::move(comps);
        }
    }
    return best;
}

std::vector<std::string>
list_installed_versions(const std::filesystem::path& pkgsDir,
                        std::string_view ximName)
{
    std::vector<std::string> out;
    auto root = mcpp::provider::layout().tool_in(pkgsDir, ximName);
    std::error_code ec;
    if (!std::filesystem::exists(root, ec)) return out;
    for (auto& v : std::filesystem::directory_iterator(root, ec)) {
        if (v.is_directory(ec)) out.push_back(v.path().filename().string());
    }
    return out;
}

// Look up available versions for `xim:<name>` from the locally synced index.
// Falls back to an empty list silently — the caller will then either error
// out with a clear message or just keep the partial as-is.
//
// Where a descriptor may be is the provider's answer (its primary index, then
// its sub-indexes), so a package living in either resolves.
std::vector<std::string>
list_available_xpkg_versions(const mcpp::config::GlobalConfig& cfg,
                             std::string_view ximName)
{
    if (ximName.empty()) return {};

    auto try_load = [&](const std::filesystem::path& p)
        -> std::optional<std::vector<std::string>>
    {
        std::error_code ec;
        if (!std::filesystem::exists(p, ec)) return std::nullopt;
        std::ifstream is(p);
        std::string body((std::istreambuf_iterator<char>(is)), {});
        // The HOST axis, deliberately (#254): a toolchain payload runs on
        // this machine, so its version/asset table is the host's block —
        // unlike a library dependency, which is resolved for the target.
        // (Previously hardcoded "linux", which made the Available section
        // and partial-version resolution empty on Windows/macOS for any
        // package, e.g. mingw-gcc has no linux block.)
        return mcpp::manifest::list_xpkg_versions(
            body, mcpp::toolchain::platform::HostPlatform::current());
    };

    auto data = mcpp::provider::open(mcpp::config::make_xlings_env(cfg))->data_root();
    for (const auto& cand : mcpp::provider::layout().descriptor_candidates(data, ximName))
        if (auto v = try_load(cand); v) return std::move(*v);
    return {};
}

std::optional<std::string>
resolve_toolchain_version(std::string_view requested,
                          const std::vector<std::string>& indexed,
                          const std::vector<std::string>& installed,
                          std::string_view what)
{
    auto is_prerelease = [](std::string_view v) { return v.find('-') != std::string_view::npos; };
    auto candidates = [&](const std::vector<std::string>& from) {
        std::vector<std::string> out;
        for (auto const& v : from)
            if (v == requested || !is_prerelease(v)) out.push_back(v);
        return out;
    };
    if (std::ranges::find(indexed, requested) != indexed.end()
        || std::ranges::find(installed, requested) != installed.end())
        return std::string(requested);
    if (!indexed.empty()) return resolve_version_match(requested, candidates(indexed));
    auto picked = resolve_version_match(requested, candidates(installed));
    if (picked && !what.empty() && *picked != requested)
        mcpp::diag::degraded("toolchain/resolution", std::format(
            "{} was resolved among the installed versions to {}: the local index has no entry for it",
            what, *picked),
            "a newer release in the index, if there is one, is not considered",
            "run `mcpp index update` with network, or state the full version");
    return picked;
}

mcpp::toolchain::ToolchainSpec
resolve_toolchain_spec(const mcpp::config::GlobalConfig& cfg, const mcpp::toolchain::ToolchainSpec& spec)
{
    auto pkg = mcpp::toolchain::to_xim_package(spec);
    if (pkg.ximName.empty()) return spec;
    const auto store = mcpp::provider::open(mcpp::config::make_xlings_env(cfg))->store();
    if (auto picked = resolve_toolchain_version(pkg.ximVersion,
                                                list_available_xpkg_versions(cfg, pkg.ximName),
                                                list_installed_versions(store, pkg.ximName),
                                                spec.spec_str()))
        return mcpp::toolchain::with_resolved_xim_version(spec, *picked);
    return spec;
}

// `mcpp toolchain list` — installed + available toolchains.
// The toolchain that `mcpp build`/`run` actually resolves from the current
// directory. A project mcpp.toml `[toolchain]` shadows the global config
// default (see prepare.cppm resolution order), so `mcpp toolchain default`
// and `mcpp toolchain list`'s `*` — which read only the global config — can
// otherwise disagree with what a build in this directory really uses.
// (`--target` overrides are intentionally not folded in: they only take
// effect when an explicit `--target` is passed.)
struct EffectiveDefault {
    std::string spec;
    bool        fromProject = false;
};

int msvc_wrong_host() {
    mcpp::ui::error("the msvc toolchain is only available on Windows hosts");
    return 1;
}

// `label` names the ORIGIN, because the two are not the same event.
// "Detected" is a claim about probing the machine, and saying it after
// unpacking a payload the caller named would describe the wrong thing —
// quietly, and in exactly the direction this whole change is about.
void msvc_print_detected(const mcpp::toolchain::msvc::MsvcInstallation& inst,
                         std::string_view label = "Detected") {
    mcpp::ui::status(label, std::format(
        "msvc {}{} (VC tools {})",
        inst.display_version(),
        inst.vsProduct.empty() ? "" : std::format(" (VS {})", inst.vsProduct),
        inst.toolsVersion));
    mcpp::ui::line(std::format("           cl: {}", inst.clPath.string()));
    mcpp::ui::line(std::format("           import std: {}",
        inst.hasStdModules ? "available (std.ixx)" : "not available"));
}

// The Windows SDK is the OTHER half of a usable MSVC, and a payload that
// unpacked a compiler without it is a half-installed state: cl.exe is right
// there, so everything reports success, and the build dies inside the ucrt
// headers much later. `has_usable_msvc()` exists for exactly this reason;
// this is the same judgement applied to the managed origin, where the SDK
// arrives as a package dependency and can therefore fail on its own.
// Delete a payload tree, coping with the two things that make a plain
// `remove_all` fail on Windows and on nothing else:
//
//   read-only files — payloads are unpacked from .vsix/.msi, and archive
//     entries carry the attribute through. POSIX only needs the DIRECTORY
//     writable to unlink a child, so this never shows up on Linux or macOS.
//   a lingering handle — a build that writes a PDB leaves mspdbsrv.exe
//     running for a few seconds after it ends, and it lives inside the payload.
//
// Both surface as the same "Access is denied", which is why this handles both
// rather than picking one: clear the attribute, then give a live process a
// bounded moment to go away. Retries are capped and short — `toolchain
// remove` should not hang because something holds the directory forever.
// Whether any FILE is left under `root`. Directories alone are not a
// toolchain: nothing resolves a compiler out of an empty tree.
bool any_regular_file(const std::filesystem::path& root) {
    std::error_code ec;
    for (auto it = std::filesystem::recursive_directory_iterator(
             root, std::filesystem::directory_options::skip_permission_denied, ec);
         it != std::filesystem::recursive_directory_iterator{}; it.increment(ec)) {
        if (it->is_regular_file(ec)) return true;
    }
    return false;
}

bool remove_payload_tree(const std::filesystem::path& root,
                         std::error_code& ec) {
    std::filesystem::remove_all(root, ec);
    if (!ec) return true;

    // Second pass: make everything writable, then try again.
    std::error_code ignore;
    for (auto it = std::filesystem::recursive_directory_iterator(
             root, std::filesystem::directory_options::skip_permission_denied,
             ignore);
         it != std::filesystem::recursive_directory_iterator{}; it.increment(ignore)) {
        std::filesystem::permissions(it->path(), std::filesystem::perms::owner_write,
                                     std::filesystem::perm_options::add, ignore);
    }
    for (int attempt = 0; attempt < 10; ++attempt) {
        ec.clear();
        std::filesystem::remove_all(root, ec);
        if (!ec) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds{300});
    }
    if (!std::filesystem::exists(root, ignore)) return true;

    // Still held. Move the held FILES out instead of waiting on a process we
    // do not own.
    //
    // NOT by renaming the payload directory. Windows lets you rename an
    // open FILE — that is how an updater replaces a running .exe — but it
    // does NOT let you rename a DIRECTORY that contains one. An earlier
    // version of this function renamed `root` and was wrong about exactly
    // that: the rename failed with the same "Access is denied", and remove
    // still reported failure. What follows is the shape that actually works:
    //
    //   move every surviving file to a sibling `.trash-*` directory  (allowed
    //   even while open, same volume, the handle follows the file)
    //   then delete the payload tree, which now holds only directories
    //
    // This is what makes `remove` mean something after a build that wrote a
    // PDB with the toolset being removed: mspdbsrv.exe lives INSIDE the payload and
    // outlives cl.exe by tens of seconds, so "wait for it" is a guess and a
    // CLI that hangs on a guess is worse than the failure. The bytes are
    // swept by the next lifecycle command, when nothing holds them.
    auto trash = root.parent_path() /
                 std::format(".trash-{}-{}", root.filename().string(),
                             std::chrono::steady_clock::now()
                                 .time_since_epoch().count());
    std::vector<std::filesystem::path> survivors;
    for (auto it = std::filesystem::recursive_directory_iterator(
             root, std::filesystem::directory_options::skip_permission_denied,
             ignore);
         it != std::filesystem::recursive_directory_iterator{}; it.increment(ignore)) {
        if (it->is_regular_file(ignore)) survivors.push_back(it->path());
    }
    if (survivors.empty()) return false;         // nothing to move; genuinely stuck

    std::filesystem::create_directories(trash, ignore);
    // Flat, index-prefixed: two payload subdirectories can hold the same file
    // name, and this directory exists to be deleted, not to be read.
    std::size_t moved = 0;
    for (std::size_t i = 0; i < survivors.size(); ++i) {
        std::error_code ren;
        std::filesystem::rename(
            survivors[i],
            trash / std::format("{}-{}", i, survivors[i].filename().string()), ren);
        if (!ren) ++moved;
    }
    if (moved != survivors.size()) {
        // Some file could not even be moved. Leave the rest where they are —
        // a half-moved payload is worse than one that is still all there.
        std::filesystem::remove_all(trash, ignore);
        return false;
    }

    ec.clear();
    std::filesystem::remove_all(root, ec);       // directories only now
    std::filesystem::remove_all(trash, ignore);  // usually works; fine if not
    if (!ec) return true;

    // The files are gone and an empty directory skeleton would not die. That
    // is a sharing violation on a DIRECTORY, which on Windows means some
    // process has one of them as its current directory -- mspdbsrv.exe is
    // launched inside the payload, so this is the normal tail of a build that
    // wrote a PDB.
    //
    // A toolchain with no files in it is not installed, which is what
    // `remove` promises. Reporting failure here would be reporting the
    // opposite of what happened, and the skeleton is swept by the next
    // lifecycle command once that process exits.
    ec.clear();
    return !any_regular_file(root);
}

void sweep_parked_payloads(const std::filesystem::path& pkgRoot,
                           const std::filesystem::path& skeleton) {
    std::error_code ec;
    if (!std::filesystem::is_directory(pkgRoot, ec)) return;

    // `.trash-*` is a name only this code writes, so deleting any of them is
    // safe regardless of who else is running.
    for (auto& e : std::filesystem::directory_iterator(pkgRoot, ec)) {
        if (e.is_directory(ec)
            && e.path().filename().string().starts_with(".trash-"))
            std::filesystem::remove_all(e.path(), ec);
    }

    // The file-less skeleton, on the other hand, is swept for ONE named
    // version — the one this command is about — and never for whatever else
    // happens to be sitting in the family directory.
    //
    // "No files in it" is not a safe thing to conclude about someone else's
    // directory: an install populates a version directory over time (it is
    // why package_fetcher tracks completeness with a marker file rather than
    // by existence), so a concurrent `toolchain install` of a DIFFERENT
    // version is briefly indistinguishable from a skeleton, and sweeping the
    // whole family would delete it mid-extraction. Two mcpp processes against
    // one MCPP_HOME is ordinary on a shared or self-hosted runner.
    if (!skeleton.empty() && std::filesystem::is_directory(skeleton, ec)
        && !any_regular_file(skeleton))
        std::filesystem::remove_all(skeleton, ec);
}

std::optional<std::filesystem::path>
first_undeletable(const std::filesystem::path& root) {
    std::error_code ec;
    if (!std::filesystem::exists(root, ec)) return std::nullopt;
    for (auto it = std::filesystem::recursive_directory_iterator(
             root, std::filesystem::directory_options::skip_permission_denied, ec);
         it != std::filesystem::recursive_directory_iterator{}; it.increment(ec)) {
        if (ec) break;
        if (it->is_regular_file(ec)) return it->path();
    }
    return root;
}

void msvc_warn_if_sdk_missing(const mcpp::toolchain::msvc::MsvcInstallation& inst) {
    // The SAME resolution the build will perform, not a second one shaped
    // like it. Install-time and build-time disagreeing about which SDK this
    // toolset uses is worse than not reporting at all: the line printed here
    // is what the user will believe.
    auto choice = mcpp::toolchain::msvc::resolve_sdk_for(inst.clPath);
    if (choice.sdk) {
        mcpp::ui::line(std::format("           windows sdk: {} ({})",
                                   choice.sdk->version, choice.sdk->root.string()));
        if (!choice.note.empty()) mcpp::ui::info("note", choice.note);
        return;
    }
    mcpp::diag::warning("toolchain", 
        "the toolset installed, but no Windows SDK was found next to it.\n"
        "         cl.exe cannot compile anything without the ucrt/um headers.\n"
        "         The toolset declares `xim:windows-sdk` as a dependency, so this\n"
        "         means that dependency did not install — check `xlings list`.");
}

EffectiveDefault effective_default_toolchain(const mcpp::config::GlobalConfig& cfg) {
    std::error_code ec;
    auto mpath = std::filesystem::current_path(ec) / "mcpp.toml";
    if (!ec && std::filesystem::exists(mpath, ec)) {
        // The effective manifest (#690): a workspace member without its own
        // `[toolchain]` builds with the workspace's, and the listing must name
        // the toolchain the build resolves rather than the global default.
        if (auto e = mcpp::project::load_effective_manifest(mpath.parent_path())) {
            auto const* m = &e->manifest;
            if (auto t = m->toolchain.for_platform(mcpp::toolchain::platform::name());
                t && !t->empty())
                return { *t, true };
        }
    }
    return { cfg.defaultToolchain, false };
}

// Numeric semver comparison for display ordering (newest first). The old
// lexicographic sort put "9.4.0" above "15.1.0" — two-digit majors are the
// norm for GCC, so compare component-wise.
bool version_greater(const std::string& a, const std::string& b) {
    auto ca = parse_version_components(a);
    auto cb = parse_version_components(b);
    if (ca != cb) return cb < ca;
    return b < a;   // stable tie-break for non-numeric tails
}

int toolchain_list(const mcpp::config::GlobalConfig& cfg,
                          bool json) {
    auto pkgsDir = mcpp::provider::open(mcpp::config::make_xlings_env(cfg))->store();
    auto effective = effective_default_toolchain(cfg);

    // The default is a PAIR: toolchain axis (family@version) + target axis.
    // Legacy default strings ("gcc@15.1.0-musl", "mingw-cross@16.1.0") carry
    // their target inside the spelling — compat normalization surfaces it.
    std::optional<mcpp::toolchain::ToolchainSpec> defSpec;
    if (auto s = mcpp::toolchain::parse_toolchain_spec(effective.spec); s)
        defSpec = *s;
    mcpp::toolchain::triple::Triple defTarget;
    if (defSpec) defTarget = defSpec->target;
    if (!cfg.defaultTarget.empty()) {
        if (auto t = mcpp::toolchain::triple::parse(cfg.defaultTarget))
            defTarget = *t;
    }
    auto hostT = mcpp::toolchain::triple::host_triple();
    nlohmann::json jsonToolchains = nlohmann::json::array();

    // ── enumerate installed payloads → (identity, version, frontend) ────
    struct Payload {
        mcpp::toolchain::PayloadIdentity id;
        std::string version;
        std::filesystem::path bin;
        mcpp::provider::PackageRef ref;
    };
    std::vector<Payload> payloads;
    std::error_code ec;
    {
        for (const auto& entry : mcpp::provider::layout().entries(pkgsDir)) {
            auto id = mcpp::toolchain::identify_xim_payload(entry.name);
            if (!id) continue;                       // ninja/glibc/… — not a toolchain
            {
                mcpp::toolchain::ToolchainSpec s;
                s.family  = id->family;
                s.version = entry.version;
                s.target  = id->target;
                auto pkg = mcpp::toolchain::to_xim_package(s);
                // From the payload ROOT, not `root/bin`: msvc keeps cl.exe
                // four levels deeper, and asking for `root/bin` skipped every
                // installed toolset silently.
                auto bin = mcpp::toolchain::payload_frontend(entry.dir, pkg);
                // A MALFORMED DESCRIPTOR IS REPORTED, NOT SKIPPED. This
                // enumeration's `continue` means "nothing usable here", and a
                // payload whose own description does not parse would then be
                // simply absent from `toolchain list` -- the reading the
                // descriptor was added to prevent, in the one command a user
                // runs to find out what is installed.
                if (!bin) { mcpp::diag::warning("toolchain", bin.error()); continue; }
                if (bin->empty()) continue;
                payloads.push_back({ *id, s.version, *bin, {entry.ns, entry.name, entry.version} });
            }
        }
    }

    // ── Toolchains block: the family@version axis ────────────────────────
    struct FamVer { mcpp::toolchain::Family family; std::string version; };
    std::vector<FamVer> famvers;
    for (auto& p : payloads) {
        bool seen = std::any_of(famvers.begin(), famvers.end(), [&](const FamVer& f){
            return f.family == p.id.family && f.version == p.version; });
        if (!seen) famvers.push_back({ p.id.family, p.version });
    }
    std::sort(famvers.begin(), famvers.end(), [](const FamVer& a, const FamVer& b){
        if (a.family != b.family)
            return mcpp::toolchain::family_name(a.family) < mcpp::toolchain::family_name(b.family);
        return version_greater(a.version, b.version);
    });

    // Each payload's packaging against the index (design 2026-10-17 D6),
    // asked once for all of them: a build keeps a usable payload of an older
    // packaging, so this list is where a newer one is said.
    std::vector<mcpp::provider::PayloadStatus> currency;
    {
        std::vector<mcpp::provider::PackageRef> refs;
        for (auto& p : payloads) refs.push_back(p.ref);
        currency = mcpp::provider::open(mcpp::config::make_xlings_env(cfg))->status(refs);
        if (currency.size() != payloads.size()) currency.clear();
    }
    const auto newer_of = [&](const FamVer& f) -> const mcpp::provider::PayloadStatus* {
        for (std::size_t i = 0; i < currency.size(); ++i)
            if (payloads[i].id.family == f.family && payloads[i].version == f.version
                && currency[i].complete && !currency[i].current)
                return &currency[i];
        return nullptr;
    };

    if (payloads.empty()) {
        std::println("(no toolchains installed - run `mcpp toolchain install {}` "
                     "or just `mcpp build` to auto-install the default)",
                     mcpp::toolchain::triple::pins::install_words(mcpp::toolchain::triple::pins::kFirstRunNoMsvc));
    } else {
        if (!json) mcpp::ui::report_heading("Toolchains:", /*first=*/true);
        // The labels' column is as wide as the widest label; a row with no aside ends at its label.
        std::size_t labelWidth = 0;
        for (auto& f : famvers)
            labelWidth = std::max(labelWidth, mcpp::toolchain::family_name(f.family).size() + 1 + f.version.size());
        for (auto& f : famvers) {
            bool isDefault = defSpec
                && mcpp::toolchain::spec_matches_payload(*defSpec, { f.family, {} }, f.version);
            const auto* newer = newer_of(f);
            nlohmann::json row{
                {"family",  std::string(mcpp::toolchain::family_name(f.family))},
                {"version", f.version},
                {"default", isDefault},
            };
            if (newer) {
                row["installedRevision"] = newer->installedRevision;
                row["availableRevision"] = newer->revision;
                row["usable"] = newer->usable;
            }
            jsonToolchains.push_back(std::move(row));
            if (json) continue;
            std::string asides;
            if (isDefault) asides = "(default)";
            if (newer) {
                const auto note = newer->usable
                    ? std::format("(packaging revision {} available: `mcpp toolchain install {} {}`)",
                                  newer->revision, mcpp::toolchain::family_name(f.family), f.version)
                    : std::format("(revision {} is below the index's floor {}; the next build replaces it)",
                                  newer->installedRevision, newer->floor);
                asides += (asides.empty() ? "" : "  ") + mcpp::ui::styled(mcpp::ui::Role::Aside, note);
            }
            // The default is marked in text (`*`, `(default)`) and bold; a
            // revision note is an aside (design 2026-12-06 §4.3).
            const auto label = std::format("{} {}", mcpp::toolchain::family_name(f.family), f.version);
            std::println("  {:<3}{}{}", isDefault ? "*" : "",
                isDefault ? mcpp::ui::styled(mcpp::ui::Role::Heading, label) : label,
                asides.empty() ? std::string{} : std::string(labelWidth - label.size() + 3, ' ') + asides);
        }
        if (!json && effective.fromProject) {
            std::println("  (* = effective toolchain from project mcpp.toml "
                         "[toolchain]; global default is '{}')",
                         cfg.defaultToolchain.empty() ? "<none>"
                                                      : cfg.defaultToolchain);
        }
    }

    // ─── System section (Windows: detected MSVC) ────────────────────────
    // MSVC is never in xpkgs — it's located on the machine. Show it so
    // `toolchain list` reflects everything `toolchain default` accepts.
    //
    // It joins `toolchains` on the machine path rather than getting a
    // section of its own: to a client, "a compiler I can select" is one list,
    // and where mcpp found it is a property of the entry, not a reason for a
    // second array.
    if ((mcpplibs::os::host() == mcpplibs::os::platform::windows) && json) {
        if (auto inst = mcpp::toolchain::msvc::detect_installation())
            // `version` MUST BE WHAT `--toolchain` ACCEPTS, AND THIS EMITTED
            // WHAT cl.exe REPORTS.
            //
            // A system Visual Studio is selected as `msvc@system`; its COMPILER
            // version is `19.44.35228`, which `parse_toolchain_spec` rejects by
            // design — it "names a COMPILER version, not a toolset".
            //
            // THE MACHINE INTERFACE HAS TO ROUND-TRIP. A consumer reads
            // `family` and `version`, joins them, and hands the result back;
            // `tests/matrix/scan.sh` did exactly that and every msvc cell came
            // back `build-failed` with mcpp refusing its own output. Measured on
            // windows-2022, both modes.
            //
            // The human-facing number keeps a field of its own, so nothing is
            // lost — it simply stops pretending to be a spec.
            jsonToolchains.push_back({
                {"family",         "msvc"},
                {"version",        "system"},
                {"displayVersion", inst->display_version()},
                {"default", defSpec
                            && defSpec->family == mcpp::toolchain::Family::Msvc},
                {"source",  "system"},
            });
    } else if ((mcpplibs::os::host() == mcpplibs::os::platform::windows)) {
        if (auto inst = mcpp::toolchain::msvc::detect_installation()) {
            bool isDefault = defSpec
                && defSpec->family == mcpp::toolchain::Family::Msvc;
            std::println("");
            std::println("{}", mcpp::ui::styled(mcpp::ui::Role::Heading, "System:"));
            std::println("  {:<3}{:<22}  {}",
                isDefault ? "*" : "",
                std::format("msvc {}", inst->display_version()),
                inst->clPath.string());
            // EVERY INSTALLED TOOLSET, by the version a manifest pins it with.
            // `msvc@<toolset>` (the cl.exe row) and `sysroot = "msvc@<toolset>"`
            // (the clang row) take one of these before they download anything.
            auto toolsets = mcpp::toolchain::msvc::describe_system_toolsets(
                mcpp::toolchain::msvc::enumerate_vs_instances(),
                mcpp::toolchain::msvc::ToolsetNeeds{});
            if (!toolsets.empty()) {
                std::println("     installed toolsets (pin one as msvc@<toolset>):");
                for (auto const& line : toolsets) std::println("       {}", line);
            }
        } else {
            std::println("");
            std::println("  (msvc: not detected - run `mcpp toolchain default msvc` "
                         "for setup guidance)");
        }
    }

    // ── Targets block: the target axis (installed payload rows + the known-
    //    target vocabulary so available/planned targets are discoverable
    //    without reading CI configs) ───────────────────────────────────────
    struct TargetRow {
        std::string target;      // canonical triple
        std::string note;        // "host" / "static" / "PE" / "cross" tags
        std::string toolchain;   // "gcc 16.1.0" or "—"
        // `toolchain` MEANS TWO DIFFERENT THINGS DEPENDING ON THE ROW, and
        // that is fine for a column a person reads and wrong for a field a
        // program reads. On an INSTALLED row it is the payload that is here; on
        // a vocabulary row it is the target table's convention pin. A row can
        // have the first and no second — `x86_64-linux-gnu` has an installed
        // gcc and no convention at all.
        //
        // Measured 2026-08-26: e2e 298 selected "a row whose pin is a gcc" from
        // this field and got `x86_64-linux-gnu` on the CI runner, where the pin
        // is empty. It then asserted a refusal that correctly did not happen.
        //
        // So the convention travels in its own field, empty when there is
        // none. Same defect family as the release this was written for.
        std::string pin;         // the target table's convention pin, or empty
        std::string platform;    // the target table's platform column (SPEC-013 §7), or empty
        std::string status;      // installed | available | planned
        bool        isDefault = false;
        int         rank = 0;    // display order: installed < available < planned
    };
    std::vector<TargetRow> targetRows;

    auto note_for = [&](const mcpp::toolchain::triple::Triple& t) {
        std::vector<std::string> tags;
        if (t == hostT) tags.push_back("host");
        if (auto* info = mcpp::toolchain::triple::find_known_target(t)) {
            if (!info->note.empty()) tags.emplace_back(info->note);
            if (info->defaultStatic) tags.push_back("static");
        }
        // A TARGET THIS HOST CANNOT EXECUTE. Arch and OS are the usual answer,
        // and deliberately not env: an `x86_64-linux-musl` artifact is static
        // and runs here, so calling it cross would be false.
        //
        // The env axis matters for exactly one row today. An Android artifact
        // needs bionic's loader at `/system/bin/linker64`, which no ordinary
        // Linux host has -- so `x86_64-linux-android` agrees with this host on
        // both segments the test looked at and cannot run on it. Spelled as a
        // property rather than by adding `env != env`, which would have taken
        // musl with it.
        if (t != hostT && (t.os != hostT.os || t.arch != hostT.arch
                           || t.is_android()))
            tags.push_back("cross");
        std::string out;
        for (auto& tag : tags) { if (!out.empty()) out += ", "; out += tag; }
        return out;
    };

    for (auto& p : payloads) {
        auto t = p.id.target.empty() ? hostT : p.id.target;
        std::string tcLabel = std::format("{} {}",
            mcpp::toolchain::family_name(p.id.family), p.version);
        bool dup = std::any_of(targetRows.begin(), targetRows.end(),
            [&](const TargetRow& r){ return r.target == t.str() && r.toolchain == tcLabel; });
        if (dup) continue;
        TargetRow r;
        r.target    = t.str();
        r.note      = note_for(t);
        r.toolchain = tcLabel;
        for (auto const& info : mcpp::toolchain::triple::known_targets())
            if (info.canonical == r.target) {
                r.pin = std::string(info.pin);
                r.platform = std::string(info.platform);
                break;
            }
        r.status    = "installed";
        r.rank      = 0;
        r.isDefault = defSpec
            && mcpp::toolchain::spec_matches_payload(*defSpec, p.id, p.version)
            && t == (defTarget.empty() ? hostT : defTarget);
        targetRows.push_back(std::move(r));
    }

    // Vocabulary rows not covered by an installed payload. Only list a
    // verified target as "available" when this host can actually install it.
    //
    // The predicate lives in registry.cppm next to the payload resolution it
    // must agree with — this used to be a second, independent derivation of
    // the same question and the two had already drifted apart.
    auto installable_here = [&](const mcpp::toolchain::triple::Triple& t) {
        return mcpp::toolchain::host_can_serve(t);
    };
    for (auto& info : mcpp::toolchain::triple::known_targets()) {
        bool covered = std::any_of(targetRows.begin(), targetRows.end(),
            [&](const TargetRow& r){ return r.target == info.canonical; });
        if (covered) continue;
        auto t = mcpp::toolchain::triple::parse(info.canonical);
        if (!t) continue;
        bool planned = info.tier == "planned";
        // A ROW NO PAYLOAD SERVES IS NOT THEREFORE UNBUILDABLE.
        //
        // `host_can_serve` answers "can this host serve the target FROM A
        // PAYLOAD". Dropping the row presents that as "can this host build for
        // the target", and one row separates the two. Measured 2026-08-25 on
        // Linux: `x86_64-windows-musl` was absent from this list while the same
        // machine produced a real artefact for it —
        //
        //     $ mcpp build --target x86_64-windows-musl
        //       c-abi  musl  (openkal-musl@0.3.5, graph)
        //     $ file …/winmusl.exe
        //       PE32+ executable (console) x86-64, for MS Windows
        //
        // — because its system came from the dependency graph, which is what
        // the row's own note in the target table says happens.
        //
        // AND NOT EVERY ABSENT ROW IS THAT. `x86_64-windows-msvc` and
        // `aarch64-macos` are absent on a Linux host CORRECTLY: MSVC and the
        // macOS SDK are host-only and no dependency substitutes for them.
        // The discriminator is already in the table and needs no new field —
        // a row that names a compiler THIS host can install is one whose only
        // missing piece is the system, and a graph can supply a system.
        // AND A LOCATED SDK IS NOT A SYSTEM A GRAPH CAN SUPPLY.
        //
        // The paragraph above names `aarch64-macos` as correctly absent on a
        // Linux host, and it was absent by ACCIDENT rather than by rule: its
        // pin is empty, so `!info.pin.empty()` excluded it. The iOS rows have
        // a pin -- `llvm@22.1.8`, the ordinary payload -- so they entered this
        // branch, found llvm in the index, and were listed on a host that
        // cannot produce them.
        //
        // The discriminator the paragraph appeals to is real but is not the
        // pin: it is whether a PACKAGE can supply the target's system. An
        // Apple SDK is not redistributable, so none can, which makes every
        // Apple row like `aarch64-macos` and unlike `x86_64-windows-musl`.
        // Stating it removes the reliance on an empty field.
        //
        //
        // AND AN APPLE ROW A PLATFORM SERVES IS NOT AN SDK'S (2026.11.12.1): the
        // musl identities of macOS take their system from the platform's
        // packages and need no SDK. They are listed where their system is this
        // machine's, as they were while `host_can_serve` answered every Apple
        // row by the host's system -- then as if a payload produced them, now
        // as what the data says, the graph's. (They build on every host; the
        // list and the matrix name them on a macOS host only, as before.)
        const bool platformServesHere = t->system_is_host() && std::ranges::any_of(
            mcpp::toolchain::target::providers(), [&](auto const* p) {
                return !p->platform.empty() && mcpp::toolchain::target::serves(*p, info.canonical);
            });
        bool graphCouldServe = false;
        if (!planned && !installable_here(*t) && !info.pin.empty()
            && (platformServesHere || !t->is_apple())) {
            auto at = info.pin.find('@');
            auto fam = info.pin.substr(0, at == std::string_view::npos
                                              ? info.pin.size() : at);
            for (auto const& idx : mcpp::toolchain::available_toolchain_indexes())
                if (idx.ximName == fam) { graphCouldServe = true; break; }
        }
        if (!planned && !installable_here(*t) && !graphCouldServe) continue;
        TargetRow r;
        r.target    = std::string(info.canonical);
        r.note      = note_for(*t);
        // Render the pin in the same "family version" shape as installed rows.
        std::string pin(info.pin);
        if (auto at = pin.find('@'); at != std::string::npos) pin[at] = ' ';
        r.toolchain = pin.empty() ? "—" : pin;
        r.pin       = std::string(info.pin);
        r.platform  = std::string(info.platform);
        // Three answers, not two. "available" means a payload here produces it;
        // "via dependency graph" means the compiler is here and the system has
        // to come from packages — a different thing to do next, so a different
        // word.
        r.status    = planned          ? "planned"
                    : graphCouldServe  ? "via dependency graph"
                                       : "available";
        r.rank      = planned ? 2 : 1;
        targetRows.push_back(std::move(r));
    }
    std::sort(targetRows.begin(), targetRows.end(),
        [](const TargetRow& a, const TargetRow& b){
            if (a.rank != b.rank) return a.rank < b.rank;
            return a.target < b.target;
        });

    nlohmann::json jsonTargets = nlohmann::json::array();
    for (auto& r : targetRows)
        jsonTargets.push_back({
            {"target",    r.target},
            {"note",      r.note},
            {"toolchain", r.toolchain},
            {"pin",       r.pin},
            // The platform a build of the target uses when nothing selects
            // one (SPEC-013 §7); null: the engine's own conventions.
            {"platform",  r.platform.empty() ? nlohmann::json(nullptr) : nlohmann::json(r.platform)},
            {"status",    r.status},
            {"default",   r.isDefault},
        });
    if (json) {
        mcpp::wire::emit({
            .kind    = "mcpp.toolchain.list",
            .effects = {},
            .data    = nlohmann::json{
                {"host",       mcpp::toolchain::triple::host_triple().str()},
                {"toolchains", jsonToolchains},
                {"targets",    jsonTargets},
            },
        });
        return 0;
    }
    if (!targetRows.empty()) {
        // The cells as the table shows them: the platform package without its namespace, `name
        // version`; a cell with nothing in it is `-` (ASCII, SPEC-012 §3.1; the envelope keeps its
        // own spelling of a row without a toolchain).
        struct Cells { std::string target, note, toolchain, platform; };
        std::vector<Cells> cells;
        std::size_t wTarget = 6, wNote = 4, wToolchain = 9, wPlatform = 8;
        for (auto& r : targetRows) {
            std::string platform = "-";
            if (!r.platform.empty()) {
                platform = r.platform.substr(r.platform.find('.') == std::string::npos
                                                 ? 0 : r.platform.find('.') + 1);
                if (auto at = platform.find('@'); at != std::string::npos) platform[at] = ' ';
            }
            cells.push_back({r.target, r.note.empty() ? "-" : r.note,
                             r.toolchain.empty() || r.toolchain == "—" ? "-" : r.toolchain, platform});
            wTarget = std::max(wTarget, cells.back().target.size());
            wNote = std::max(wNote, cells.back().note.size());
            wToolchain = std::max(wToolchain, cells.back().toolchain.size());
            wPlatform = std::max(wPlatform, cells.back().platform.size());
        }
        // Each column as wide as its widest cell and two spaces apart: a fixed width let a long
        // target or toolchain run into the next column.
        const auto line = [&](std::string_view t, std::string_view n, std::string_view tc, std::string_view pl) {
            return std::format("{:<{}}{:<{}}{:<{}}{:<{}}", t, wTarget + 2, n, wNote + 2, tc, wToolchain + 2, pl, wPlatform + 2);
        };
        mcpp::ui::report_heading("Targets:");
        std::println("  {:<3}{}", "", mcpp::ui::styled(mcpp::ui::Role::Heading,
            line("TARGET", "NOTE", "TOOLCHAIN", "PLATFORM") + "STATUS"));
        for (std::size_t i = 0; i < targetRows.size(); ++i) {
            const auto& r = targetRows[i];
            const auto& c = cells[i];
            std::println("  {:<3}{}{}", r.isDefault ? "*" : "", line(c.target, c.note, c.toolchain, c.platform),
                r.status.starts_with("installed") ? mcpp::ui::styled(mcpp::ui::Role::Good, r.status) : r.status);
        }
    }

    // ── Available toolchains: versions known to the local index, per family,
    //    excluding family@version pairs already installed ──────────────────
    std::map<mcpp::toolchain::Family, std::vector<std::string>> avail;
    for (auto& idx : mcpp::toolchain::available_toolchain_indexes()) {
        for (auto& v : list_available_xpkg_versions(cfg, idx.ximName)) {
            // Skip the `["latest"] = { ref = … }` alias entries.
            if (v.empty() || !std::isdigit(static_cast<unsigned char>(v[0])))
                continue;
            bool installed = std::any_of(famvers.begin(), famvers.end(),
                [&](const FamVer& f){ return f.family == idx.family && f.version == v; });
            if (installed) continue;
            auto& vec = avail[idx.family];
            if (std::find(vec.begin(), vec.end(), v) == vec.end())
                vec.push_back(v);
        }
    }
    if (!avail.empty()) {
        mcpp::ui::report_heading("Available toolchains:");
        for (auto& [family, versions] : avail) {
            std::sort(versions.begin(), versions.end(), version_greater);
            std::string joined;
            for (auto& v : versions) {
                if (!joined.empty()) joined += " / ";
                joined += v;
            }
            std::println("  {:<3}{} {}", "",
                mcpp::toolchain::family_name(family), joined);
        }
        mcpp::diag::closing("toolchain", "mcpp toolchain install <family> <version> installs one");
    }
    return 0;
}

// Parse-and-attach the optional `--target <triple>` axis onto a spec.
// Validates against the known-target vocabulary (with did-you-mean).
// Returns non-zero exit code on error, 0 on success.
int attach_target_arg(mcpp::toolchain::ToolchainSpec& spec,
                      const std::string& targetArg) {
    if (targetArg.empty()) return 0;
    auto t = mcpp::toolchain::triple::parse(targetArg);
    if (!t || !mcpp::toolchain::triple::is_known_target(*t)) {
        auto suggestion = mcpp::toolchain::triple::did_you_mean(targetArg);
        mcpp::ui::error(std::format(
            "unknown target '{}'{}\n       known targets: run `mcpp toolchain list`",
            targetArg,
            suggestion ? std::format(" — did you mean '{}'?", *suggestion) : ""));
        return 2;
    }
    spec.target = *t;
    return 0;
}

std::expected<bool, std::string>
ensure_declared_runtime(const mcpp::config::GlobalConfig& cfg,
                        mcpp::runtime::RuntimeBinding& binding) {
    namespace rt = mcpp::runtime;
    if (!(mcpplibs::os::host() == mcpplibs::os::platform::linux)) return false;
    if (rt::runtime_provider(binding.runtimeId) != "glibc") return false;
    // The toolchains the provider installs run on this runtime (design
    // 2026-10-16 §7.2), not on whatever it installs newest; pinned once its
    // payload is there, which is what the provider's links point at.
    const auto provider = mcpp::provider::open(mcpp::config::make_xlings_env(cfg));
    if (!binding.libraryDirs.empty()) {
        provider->pin_runtime(binding.runtimeId, /*relink=*/false);
        return false;
    }

    const auto target = "xim:" + binding.runtimeId;
    mcpp::log::verbose("toolchain", std::format(
        "declared runtime {} has no installed payload; installing {}",
        binding.runtimeId, target));
    mcpp::fetcher::Fetcher fetcher(cfg);
    mcpp::fetcher::InstallProgressHandler progress;
    if (auto installed = fetcher.resolve_xpkg_path(target, mcpp::fetcher::PayloadIntent::Use, &progress); !installed)
        return std::unexpected(std::format(
            "the C runtime the toolchain runs on, {}, is not installed: {}", target, installed.error().message));
    provider->pin_runtime(binding.runtimeId, /*relink=*/true);
    auto again = rt::resolve_runtime_binding(binding.selection, {}, cfg.xlingsHome());
    if (!again) return false;
    binding = std::move(*again);
    return true;
}

int toolchain_install(const mcpp::config::GlobalConfig& cfg,
                             const std::string& pos0, const std::string& pos1,
                             const std::string& targetArg) {
        // Accept three input shapes — they all collapse to (family, version):
        //   mcpp toolchain install gcc 16.1.0      → ("gcc", "16.1.0")
        //   mcpp toolchain install gcc@16.1.0      → ("gcc", "16.1.0")
        //   mcpp toolchain install gcc 15          → ("gcc", "15")  partial
        // plus the target axis:
        //   mcpp toolchain install gcc 16 --target x86_64-windows-gnu
        //   mcpp toolchain install --target x86_64-linux-musl   (family from pin)
        // (parsed before the bootstrap check: system toolchains need no
        // bootstrap, and an invalid spec should not report a bootstrap error)
        std::string pos0Eff = pos0;
        if (pos0Eff.empty() && !targetArg.empty()) {
            // Family omitted: take the target's convention pin (the row's
            // provider's toolchain for musl / windows-gnu targets).
            if (auto t = mcpp::toolchain::triple::parse(targetArg)) {
                if (auto* info = mcpp::toolchain::triple::find_known_target(*t);
                    info && !info->pin.empty())
                    pos0Eff = std::string(info->pin);
            }
        }
        auto spec = mcpp::toolchain::parse_toolchain_spec(
            pos0Eff, pos1);
        if (!spec) {
            mcpp::ui::error(std::format(
                "{}; e.g. `mcpp toolchain install {}`", spec.error(),
                mcpp::toolchain::triple::pins::install_words(mcpp::toolchain::triple::pins::kFirstRunNoMsvc)));
            return 2;
        }
        mcpp::toolchain::print_compat_hint(*spec);
        if (int rc = attach_target_arg(*spec, targetArg); rc != 0) return rc;

        // msvc@system: mcpp never installs the machine's Visual Studio —
        // report what's there, or point at both ways forward.
        // (msvc@<toolset> is NOT a system spec and falls through to the xim
        // package path below, like every other family.)
        if (mcpp::toolchain::is_system_toolchain(*spec)) {
            if (!(mcpplibs::os::host() == mcpplibs::os::platform::windows)) return msvc_wrong_host();
            if (auto inst = mcpp::toolchain::msvc::detect_installation()) {
                msvc_print_detected(*inst);
                mcpp::ui::line("");
                mcpp::ui::line("This is the machine's own Visual Studio — mcpp does not manage it.");
                mcpp::ui::line("Tip: `mcpp toolchain default msvc` to make it the default,");
                mcpp::ui::line("     or `mcpp toolchain install msvc <toolset>` for a pinned one");
                mcpp::ui::line("     that does not depend on what this machine has installed.");
                return 0;
            }
            mcpp::ui::error(mcpp::toolchain::msvc::install_guidance());
            return 1;
        }

        // Toolchain install needs patchelf (ELF fixup) and ninja (build).
        // Fail early if bootstrap is incomplete rather than producing a
        // broken toolchain with missing fixups.
        auto bsProblem = mcpp::config::check_base_init(cfg);
        if (!bsProblem.empty()) {
            mcpp::ui::error(std::format(
                "{}\n  help: run `mcpp self init --force` to reset and re-initialize",
                bsProblem));
            return 1;
        }

        auto pkg = mcpp::toolchain::to_xim_package(*spec);

        // The one resolution of a request (resolve_toolchain_spec).
        if (auto resolved = resolve_toolchain_spec(cfg, *spec); resolved.version != spec->version) {
            mcpp::ui::info("Resolved", std::format("{} → {}", spec->spec_str(), resolved.spec_str()));
            spec = resolved;
            pkg = mcpp::toolchain::to_xim_package(*spec);
        }

        mcpp::ui::info("Installing",
            std::format("{} via mcpp's xlings", spec->display()));
        mcpp::log::verbose("toolchain", std::format(
            "install: target='{}' xlingsHome='{}'", pkg.target(), cfg.xlingsHome().string()));
        mcpp::log::debug("toolchain", std::format(
            "  ximName='{}' needsGccFixup={} xlingsBinary='{}'",
            pkg.ximName, pkg.needsGccPostInstallFixup, cfg.xlingsBinary.string()));
        mcpp::fetcher::Fetcher fetcher(cfg);
        mcpp::fetcher::InstallProgressHandler progress;

        mcpp::log::verbose("toolchain", std::format("installing main: {}", pkg.target()));
        // A previous `remove` may have parked a held payload beside this one;
        // by now whatever held it has exited, so free the bytes before adding
        // another few hundred MB.
        {
            auto vdir = mcpp::provider::open(mcpp::config::make_xlings_env(cfg))->pinned(pkg.ximName, pkg.ximVersion);
            sweep_parked_payloads(vdir.parent_path(), vdir);
        }
        // Provision (design 2026-10-17 D3): the command that asks for this
        // toolchain by name brings the index's current packaging; a build
        // keeps the installed one while it is usable.
        auto payload = fetcher.resolve_xpkg_path(pkg.target(), mcpp::fetcher::PayloadIntent::Provision, &progress);
        mcpp::log::verbose("toolchain", std::format("main install result: {}",
            payload ? ("ok → " + payload->root.string()) : payload.error().message));
        if (!payload) {
            mcpp::ui::error(std::format("install failed: {}", payload.error().message));
            return 1;
        }

        // A pinned MSVC toolset shares the ACQUISITION with gcc (the xim
        // install above) and the RESOLUTION with msvc@system (below) — the
        // two axes are independent, so neither gets a private copy of the
        // other's logic.
        //
        // What it does not share is the bin/-shaped frontend lookup and the
        // ELF post-install fixup: an msvc payload keeps cl.exe under
        // VC/Tools/MSVC/<ver>/bin/Hostx64/x64, and there is nothing to
        // patchelf on a PE toolchain.
        if (spec->family == mcpp::toolchain::Family::Msvc) {
            // Where the payload IS — not `payload->root`, which is the
            // fetcher's guess and guesses wrong here. That rule and its
            // reasons live in `resolve_managed_msvc`, because a build needs
            // exactly the same one and the two used to spell it out
            // separately. `resolve_xpkg_path` above is what INSTALLS; this is
            // what says where.
            auto inst = mcpp::toolchain::resolve_managed_msvc(
                mcpp::config::make_xlings_env(cfg), pkg);
            if (!inst) {
                mcpp::ui::error(std::format(
                    "{} — the payload is not what this version claims to be",
                    inst.error()));
                return 1;
            }
            msvc_print_detected(*inst, "Installed");
            msvc_warn_if_sdk_missing(*inst);
            mcpp::ui::status("Installed",
                std::format("{} → {}", pkg.display_spec(), inst->clPath.string()));
            if (cfg.defaultToolchain.empty()) {
                mcpp::ui::line("");
                mcpp::ui::line(std::format(
                    "Tip: `mcpp toolchain default {}` to make this the default.",
                    spec->spec_str()));
            }
            return 0;
        }

        // `payload_frontend` AND NOT `toolchain_frontend(payload->binDir, ...)`.
        //
        // This was one of the five sites the `frontendSubdir` note in
        // mcpp.toolchain.registry records: a caller that composes
        // `<root>/bin` itself cannot see where the package says its compiler
        // is. Four were repaired and this one was not, so
        // `mcpp toolchain install emsdk 6.0.9` fetched the archive correctly
        // and then looked for `clang++` in `bin/` -- while `em++` is in
        // `emscripten/`.
        //
        // It also picks up the payload's own descriptor, which is the whole
        // point of having one: the install path and the build path now ask the
        // same function where the compiler is, so they cannot disagree.
        auto binR = mcpp::toolchain::payload_frontend(payload->root, pkg);
        if (!binR) {
            mcpp::ui::error(binR.error());
            return 1;
        }
        auto bin = *binR;
        if (bin.empty() || !std::filesystem::exists(bin)) {
            mcpp::ui::error(std::format(
                "installed package has no known C++ frontend in '{}'",
                mcpp::toolchain::payload_frontend_dir(payload->root, pkg).string()));
            return 1;
        }

        // The toolchain runs on the runtime its provider bound it to (design
        // 2026-10-16 §7.2); mcpp writes nothing into it. What it needs is
        // that runtime installed: `mcpp toolchain install` is the path that
        // needs it MOST, before any build has provided it. There is no project
        // here, so the selection is mcpp's default environment, which is what
        // `RuntimeSelection{}` means.
        if (!mcpp::toolchain::runtime_payload_kind(pkg, payload->root).empty()) {
            if (auto rb = mcpp::runtime::resolve_runtime_binding(
                    mcpp::provider::runtime::RuntimeSelection{}, {}, cfg.xlingsHome()))
                if (auto provided = ensure_declared_runtime(cfg, *rb); !provided) {
                    mcpp::ui::error(provided.error());
                    return 1;
                }
        }   // a binding that cannot be resolved degrades, as on the build path

        // Held from its install, before a build names it: the store's
        // collection keeps what a root names (design 2026-11-22 §3.11).
        mcpp::provider::roots::use_dirs({payload->root});
        mcpp::ui::status("Installed",
            std::format("{} → {}", pkg.display_spec(), bin.string()));
        if (cfg.defaultToolchain.empty()) {
            mcpp::ui::line("");
            mcpp::ui::line(std::format(
                "Tip: `mcpp toolchain default {}{}` to make this the default.",
                spec->spec_str(),
                spec->target.empty()
                    ? std::string{}
                    : std::format(" --target {}", spec->target.str())));
        }
        return 0;
    }

int toolchain_set_default(const mcpp::config::GlobalConfig& cfg,
                                 const std::string& pos0, const std::string& pos1,
                                 const std::string& targetArg) {
    auto pkgsDir = mcpp::provider::open(mcpp::config::make_xlings_env(cfg))->store();
    auto xlEnv = mcpp::config::make_xlings_env(cfg);
        // Accept three input shapes (mirrors `install`):
        //   mcpp toolchain default gcc@16.1.0
        //   mcpp toolchain default gcc 16.1.0
        //   mcpp toolchain default gcc 15        ← partial; picks highest 15.x.y
        auto spec = mcpp::toolchain::parse_toolchain_spec(
            pos0, pos1);
        if (!spec) {
            mcpp::ui::error(std::format(
                "{}; e.g. `mcpp toolchain default {}`", spec.error(),
                mcpp::toolchain::triple::pins::kFirstRunNoMsvc));
            return 2;
        }
        mcpp::toolchain::print_compat_hint(*spec);
        if (int rc = attach_target_arg(*spec, targetArg); rc != 0) return rc;

        // msvc@system: locate + identify the machine's own MSVC, persist the
        // stable spec (never a concrete version — config survives VS
        // updates). A versioned msvc spec is a payload and falls through.
        if (mcpp::toolchain::is_system_toolchain(*spec)) {
            if (!(mcpplibs::os::host() == mcpplibs::os::platform::windows)) return msvc_wrong_host();
            auto inst = mcpp::toolchain::msvc::detect_installation();
            if (!inst) {
                mcpp::ui::error(mcpp::toolchain::msvc::install_guidance());
                return 1;
            }
            msvc_print_detected(*inst);
            auto wr = mcpp::config::write_default_toolchain(cfg, "msvc@system");
            if (!wr) {
                mcpp::ui::error(wr.error().message);
                return 1;
            }
            // Clear the target axis too: a stale default_target (e.g.
            // x86_64-windows-gnu left by a previous mingw default) would
            // otherwise hijack the next build — the target's convention pin
            // overrides the toolchain, silently building with gcc instead
            // of the just-selected cl.exe. Caught by ci-windows e2e 99.
            if (auto wt = mcpp::config::write_default_target(cfg, ""); !wt) {
                mcpp::ui::error(wt.error().message);
                return 1;
            }
            mcpp::ui::status("Default", std::format(
                "set to msvc@system (was: {})",
                cfg.defaultToolchain.empty() ? "<none>" : cfg.defaultToolchain));

            return 0;
        }

        // A PINNED TOOLSET THIS MACHINE HAS NEEDS NO PACKAGE, which is what the
        // same spelling means to a build (`msvc@<toolset>` takes an installed
        // toolset first). `xim:` asks for the package and skips this.
        if ((mcpplibs::os::host() == mcpplibs::os::platform::windows)
            && spec->family == mcpp::toolchain::Family::Msvc
            && !spec->ecosystemOnly) {
            if (auto inst = mcpp::toolchain::msvc::system_installation_matching(
                    spec->version, mcpp::toolchain::msvc::ToolsetNeeds{})) {
                auto wr = mcpp::config::write_default_toolchain(cfg, spec->spec_str());
                if (!wr) {
                    mcpp::ui::error(wr.error().message);
                    return 1;
                }
                if (auto wt = mcpp::config::write_default_target(cfg, ""); !wt) {
                    mcpp::ui::error(wt.error().message);
                    return 1;
                }
                mcpp::ui::status("Default", std::format(
                    "set to {} (installed: {}; was: {})", spec->spec_str(),
                    inst->clPath.string(),
                    cfg.defaultToolchain.empty() ? "<none>" : cfg.defaultToolchain));
                return 0;
            }
        }

        auto pkg = mcpp::toolchain::to_xim_package(*spec);

        // The one resolution of a request (resolve_toolchain_spec): the same
        // version `mcpp toolchain install` and a build select.
        spec = resolve_toolchain_spec(cfg, *spec);
        pkg = mcpp::toolchain::to_xim_package(*spec);

        auto installDir = mcpp::provider::open(xlEnv)->pinned(pkg.ximName, pkg.ximVersion);
        // A RESOLVABLE COMPILER, not a directory that exists. A removal that
        // could not delete the last empty directories leaves a skeleton
        // behind (see remove_payload_tree), and `exists()` would call that
        // skeleton an installed toolchain and then hand it to a build.
        //
        // Same rule as everywhere else in this round: installed means usable,
        // not present.
        auto installedFrontend = mcpp::toolchain::payload_frontend(installDir, pkg);
        if (!installedFrontend) {
            mcpp::ui::error(installedFrontend.error());
            return 1;
        }
        if (installedFrontend->empty()) {
            // Before "not installed", check whether this is the retired
            // `msvc@<cl-version>` spelling — otherwise the advice is to
            // install a toolset that does not exist and never will.
            if (spec->family == mcpp::toolchain::Family::Msvc) {
                if (auto hint = mcpp::toolchain::msvc::cl_version_spelling_hint(
                        spec->version)) {
                    mcpp::ui::error(*hint);
                    return 1;
                }
            }
            mcpp::ui::error(std::format(
                "{} is not installed. Run `mcpp toolchain install {} {}{}` first.",
                spec->display(), mcpp::toolchain::family_name(spec->family),
                spec->version.empty() ? pkg.ximVersion : spec->version,
                spec->target.empty()
                    ? std::string{}
                    : std::format(" --target {}", spec->target.str())));
            return 1;
        }
        // Persist the pair: the toolchain axis in [toolchain].default, the
        // target axis in [toolchain].default_target (empty = host). Legacy
        // combined spellings in existing configs keep parsing via compat.
        auto wr = mcpp::config::write_default_toolchain(cfg, spec->spec_str());
        if (!wr) {
            mcpp::ui::error(wr.error().message);
            return 1;
        }
        if (auto wt = mcpp::config::write_default_target(cfg, spec->target.str()); !wt) {
            mcpp::ui::error(wt.error().message);
            return 1;
        }
        mcpp::ui::status("Default", std::format(
            "set to {} (was: {})", spec->display(),
            cfg.defaultToolchain.empty() ? "<none>" : cfg.defaultToolchain));
        return 0;
    }

int toolchain_remove(const mcpp::config::GlobalConfig& cfg,
                            const std::string& pos0,
                            const std::string& pos1,
                            const std::string& targetArg) {
    auto xlEnv = mcpp::config::make_xlings_env(cfg);
        auto parsedSpec = mcpp::toolchain::parse_toolchain_spec(pos0, pos1);
        if (!parsedSpec) {
            mcpp::ui::error(std::format(
                "{}; e.g. `mcpp toolchain remove {}`", parsedSpec.error(),
                mcpp::toolchain::triple::pins::install_words(mcpp::toolchain::triple::pins::kFirstRunNoMsvc)));
            return 2;
        }
        if (mcpp::toolchain::is_system_toolchain(*parsedSpec)) {
            mcpp::ui::error(
                "msvc@system is the machine's own Visual Studio, managed by the "
                "Visual Studio Installer — mcpp cannot remove it.\n"
                "  A toolset mcpp installed can be removed by naming it:\n"
                "    mcpp toolchain remove msvc@<toolset>");
            return 1;
        }
        // A family alone is a well-formed spec that names no payload. Say
        // that, rather than "invalid spec 'gcc'", which reads as if the family
        // itself were wrong (#284).
        if (parsedSpec->version.empty()) {
            mcpp::ui::error(std::format(
                "`toolchain remove` needs the exact version to uninstall; "
                "e.g. `mcpp toolchain remove {0} <version>` or `{0}@<version>`",
                mcpp::toolchain::family_name(parsedSpec->family)));
            return 2;
        }
        mcpp::toolchain::print_compat_hint(*parsedSpec);
        if (int rc = attach_target_arg(*parsedSpec, targetArg); rc != 0) return rc;
        auto pkg = mcpp::toolchain::to_xim_package(*parsedSpec);
        auto spec = parsedSpec->display();
        auto installDir = mcpp::provider::open(xlEnv)->pinned(pkg.ximName, pkg.ximVersion);
        std::error_code ec;
        if (!std::filesystem::exists(installDir, ec)) {
            mcpp::ui::error(std::format("{} is not installed", spec));
            return 1;
        }
        sweep_parked_payloads(installDir.parent_path(), installDir);
        if (!remove_payload_tree(installDir, ec)) {
            // Say that the payload is now BROKEN, not merely that removal
            // failed. `remove_all` deletes what it can before it stops, so a
            // failed remove is not a no-op: what is left is a toolchain with
            // holes in it, and someone who reads "remove failed" and moves on
            // will meet those holes as a build error instead.
            mcpp::ui::error(std::format(
                "remove failed: {}{}\n"
                "         The payload is now INCOMPLETE — files were deleted "
                "before this one\n"
                "         blocked the rest. Close whatever holds it and run "
                "the same command\n"
                "         again; do not build with this toolchain until it "
                "removes cleanly.",
                ec.message(),
                first_undeletable(installDir)
                    .transform([](const std::filesystem::path& p) {
                        return std::format("\n         stuck at: {}", p.string());
                    })
                    .value_or(std::string{})));
            return 1;
        }
        mcpp::ui::status("Removed", spec);
        // The persisted default may be the removed payload under either the
        // canonical or a legacy spelling — compare parsed identities.
        if (auto def = mcpp::toolchain::parse_toolchain_spec(cfg.defaultToolchain);
            def && def->family == parsedSpec->family
                && def->version == parsedSpec->version
                && def->target == parsedSpec->target) {
            mcpp::diag::warning("toolchain", std::format(
                "default toolchain '{}' was just removed; consider `mcpp toolchain default <other>`",
                spec));
        }
        return 0;
    }

} // namespace mcpp::toolchain

