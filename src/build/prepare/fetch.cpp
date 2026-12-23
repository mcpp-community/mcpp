// fetch.cpp -- what prepare_build reaches outside the tree: the `[xlings]`
// addresses a verb needs, installed and recorded, and the index cause a
// resolution failure carries.
// Declared in `:state`, or exported from prepare.cppm for the unit tests.

module mcpp.build.prepare;
import :state;

import mcpp.build.prepare_inputs;

import std;
import mcpp.build.refusal;
import mcpp.build.version_floor;
import mcpp.home;
import mcpp.effects;
import mcpp.run;
import nlohmann.json;
import mcpp.log;
import mcpp.manifest;
import mcpp.source_kind;
// For `resolve_version_match` / `list_installed_versions`: a bare compiler
// family named by the dependency graph resolves to a concrete version through
// exactly the path `mcpp toolchain default <family>` uses.
import mcpp.build.plan;
import mcpp.build.flags;          // compute_flags — the per-role contracts (#418)
import mcpp.build.graph_shape;  // #407: the graph says which mode wrote it
import mcpp.build.build_program;
import mcpp.build.backend;      // BuildOptions for the tool sub-build
import mcpp.build.ninja;        // make_ninja_backend — driving that sub-build
import mcpp.config;
import mcpp.provider;
import mcpp.provider.select;
import mcpp.fetcher;
import mcpp.pm.package_fetcher;   // the offline refusals every install path says alike
import mcpp.fetcher.progress;
import mcpp.pm.resolver;
import mcpp.pm.index_spec;
import mcpp.pm.index_contract;
import mcpp.pm.index_route;
import mcpp.pm.index_refresh;
import mcpp.pm.mangle;
import mcpp.pm.dep_spec;
import mcpp.pm.dependency_selector;
import mcpp.pm.lock_io;
import mcpp.ui;
import mcpp.log;

namespace mcpp::build {

std::vector<std::string>
applicable_xlings_addresses(const mcpp::manifest::Manifest& man,
                            const std::vector<std::string>& activeFeatures,
                            ToolPurpose purpose, bool isRoot) {
    using W = mcpp::manifest::ToolWhen;
    std::vector<std::string> out;
    auto wanted = [&](const std::string& address) {
        switch (man.xlings.when_of(address)) {
            case W::Always: return true;
            case W::Build:  return true;
            case W::Run:    return purpose == ToolPurpose::Run;
            case W::Dev:    return isRoot;
        }
        return true;
    };
    auto add = [&](const std::string& address) {
        if (!wanted(address)) return;
        if (std::ranges::find(out, address) == out.end()) out.push_back(address);
    };
    for (auto const& a : man.xlings.deps) add(a);
    // `[feature-xlings.<f>]` contributes only while `<f>` is active. A consumer
    // that never asks for `hardware` never downloads a probe driver — which is
    // the same mechanism `[feature-deps]` gives a package, applied to tools.
    for (auto const& f : activeFeatures)
        if (auto it = man.xlings.featureDeps.find(f);
            it != man.xlings.featureDeps.end())
            for (auto const& a : it->second) add(a);
    return out;
}

// Install a set of `[xlings.workspace]` addresses, and record that the list was
// done.
//
// EXTRACTED SO THE DEPENDENCY GRAPH CAN USE THE SAME PATH. This was the
// root project's provisioning, inline and reachable only from there. A
// board-support package that declares the emulator its machine needs is
// precisely the thing that should say so once, and a consumer that has to
// repeat the declaration to get it installed is the duplication such a package
// exists to remove — so the graph pass calls this with what the dependencies
// declared, under the same stamp discipline and the same auto-install gate.
//
// `label` names the caller in every message, because "which of the two passes
// is this" is the first thing a reader of the failure needs.
std::expected<void, std::string>
provision_xlings_addresses(const mcpp::config::GlobalConfig& cfg,
                           const std::vector<std::string>& declaredDeps,
                           const std::filesystem::path& legacyStampRoot,
                           std::string_view label) {
    if (declaredDeps.empty()) return {};
            // THE STAMP RECORDS A GLOBAL EFFECT, SO IT LIVES WHERE THE
            // EFFECT DOES. It used to sit in `<project>/.mcpp/`, while the
            // installation goes to the registry a few lines below — the
            // scope difference is deliberate and explained there. Two
            // consequences followed from the mismatch: wiping or replacing
            // `MCPP_HOME` left a project still claiming the packages were
            // installed, and `mcpp clean` (which removes `target/` and
            // never `.mcpp/`) could not clear it. Keyed by the LIST, not by
            // the project, because the installation is shared: two projects
            // declaring the same packages should pay for it once.
            //
            // A STAMP IS NOT A PRESENCE CHECK (#716). It records that the
            // list was installed once; a payload removed since -- `xlings
            // remove`, a pruned cache, a deleted directory -- left the stamp
            // claiming it, the build skipped provisioning and succeeded with
            // `xpkg_dir` answering "". So the stamp counts only while every
            // address still resolves to a payload, answered by the same lookup
            // `xpkg_dir` uses. That costs one record read or directory scan per
            // address, and it was blocked until the lookup could answer an
            // unpinned or two-segment address the way xlings resolved it.
            const auto stampDir = mcpp::home::root() / "provisioned";
            // `std::uint64_t`, not `std::size_t`: the offset basis below is
            // a 64-bit constant and a 32-bit host would truncate it, giving
            // that host a different key space for no reason anyone could
            // see. A collision is not a correctness problem either way —
            // the file stores the LIST and the comparison below is against
            // its content, so two lists sharing a key re-provision rather
            // than silently adopt each other's record.
            auto stamp_key = [&] {
                std::uint64_t h = 1469598103934665603ull;   // FNV-1a
                for (auto const& d : declaredDeps)
                    for (unsigned char ch : d + "\n")
                        { h ^= ch; h *= 1099511628211ull; }
                return std::format("xlings-deps-{:016x}", h);
            };
            const auto stamp = stampDir / stamp_key();
            // Idempotence by CONTENT, not by existence: editing the list
            // has to re-provision, and an unchanged list must not pay for
            // an xlings round-trip on every build.
            auto join_deps = [&](std::string_view sep) {
                std::string out;
                for (auto const& d : declaredDeps) {
                    if (!out.empty()) out += sep;
                    out += d;
                }
                return out;
            };
            std::string want;
            for (auto const& d : declaredDeps) { want += d; want += '\n'; }
            std::string have;
            if (std::ifstream in{stamp}; in)
                have.assign(std::istreambuf_iterator<char>(in), {});
            // The stamp the previous location left behind. Read, never
            // deleted: an older mcpp sharing the checkout still uses it,
            // and a stale extra file is cheaper than a downgrade that
            // re-provisions on every build.
            //
            // IT DOES NOT MEAN "PROVISIONED SUCCESSFULLY". The release
            // that wrote it did not read the result — that is the defect
            // above — so it means only "this list was attempted". Treating
            // it as proof would carry the bug across the very upgrade that
            // fixes it: a project whose dependency never installed would
            // adopt the stamp and stay silently broken.
            //
            // So it is consulted in ONE place, below, where the alternative
            // is worse: the auto-install gate. Online, nothing is adopted
            // and every project re-provisions once, which is a cheap round
            // trip that re-validates the claim.
            const auto legacyStamp = legacyStampRoot / ".mcpp" / ".xlings-deps.stamp";
            auto legacy_stamp_matches = [&] {
                std::string legacy;
                if (std::ifstream in{legacyStamp}; in)
                    legacy.assign(std::istreambuf_iterator<char>(in), {});
                return legacy == want;
            };
            const auto xlEnv = mcpp::config::make_xlings_env(cfg);
            std::vector<std::string> missing;
            if (have == want)
                for (auto const& d : declaredDeps)
                    if (!mcpp::provider::payload(*mcpp::provider::open(xlEnv), mcpp::provider::parse_ref(d)))
                        missing.push_back(d);
            if (!missing.empty()) {
                std::string list;
                for (auto const& m : missing) list += (list.empty() ? "" : ", ") + m;
                mcpp::log::verbose("xlings", std::format(
                    "{}: recorded as provisioned in {}, but no payload is "
                    "installed for: {}", label, stamp.string(), list));
                if (mcpp::effects::install_sources() == mcpp::effects::InstallSources::None
                    || mcpp::effects::no_auto_install()) {
                    const std::string release =
                        mcpp::effects::no_auto_install() ? std::string("unset MCPP_NO_AUTO_INSTALL")
                                                         : mcpp::effects::offline_remedy();
                    refusal::record(refusal::Code::OfflineDownloadRequired);
                    return std::unexpected(std::format(
                        "{} are recorded as provisioned, but these payloads "
                        "are not installed: {}\n"
                        "       record: {}\n"
                        "       install them yourself with:\n"
                        "         xlings install {}\n"
                        "       or {} to let mcpp do it.",
                        label, list, stamp.string(), join_deps(" "), release));
                }
            }
            bool needProvision = (have != want) || !missing.empty();
            if (needProvision && missing.empty()) {
                // THE AUTO-INSTALL GATE, WHICH THIS PATH DID NOT HAVE.
                //
                // `[toolchain]` is the precedent this whole mechanism cites
                // ("the same 'declare it and mcpp provisions it on first
                // use' contract"), and that path refuses on either knob and
                // names the one that fired — see the auto-install branch
                // above. This one honoured neither, so a CI exporting
                // MCPP_NO_AUTO_INSTALL specifically to prevent an unasked
                // download got one anyway, from a path that had never heard
                // of the variable.
                //
                // Placed inside `have != want`, so it gates the ATTEMPT and
                // not the block: a project whose packages are already
                // provisioned still builds offline, which is the behaviour
                // that would otherwise regress.
                if (mcpp::effects::install_sources() == mcpp::effects::InstallSources::None
                    || mcpp::effects::no_auto_install()) {
                    // THE ONE PLACE THE LEGACY STAMP IS TRUSTED, and the
                    // reason is that relocating a record must not refuse a
                    // build that worked yesterday. Every project that had
                    // already provisioned carries the old stamp and no new
                    // one, so on the first build after upgrading it reads
                    // as un-provisioned — and here, with the network shut
                    // off, there is no way to find out otherwise. Refusing
                    // would be a regression caused entirely by moving a
                    // file, which is the least defensible kind.
                    //
                    // Proceeding is the pre-upgrade behaviour exactly: if
                    // the packages really are missing, the build fails
                    // downstream on a missing header, as it did before.
                    // The registry stamp is NOT written — nothing here
                    // verified anything.
                    if (!legacy_stamp_matches()) {
                        const std::string release =
                            mcpp::effects::no_auto_install() ? std::string("unset MCPP_NO_AUTO_INSTALL")
                                                             : mcpp::effects::offline_remedy();
                        refusal::record(refusal::Code::OfflineDownloadRequired);
                        return std::unexpected(std::format(
                            "{} are declared but not provisioned, "
                            "and auto-install is off.\n"
                            "       declared: {}\n"
                            "       install them yourself with:\n"
                            "         xlings install {}\n"
                            "       or {} to let mcpp do it.",
                            label, join_deps(", "), join_deps(" "), release));
                    }
                    mcpp::log::verbose("xlings",
                        std::format("{}: auto-install is off and this project "
                        "carries a pre-2026.9.1.1 provisioning stamp for the "
                        "same list; proceeding without re-checking", label));
                    // Deliberately NOT writing the registry stamp: nothing
                    // here verified anything, and a record of a check that
                    // did not happen is the defect this release removes.
                    needProvision = false;
                }
            }
            if (needProvision) {
                mcpp::ui::status("Provisioning",
                    std::format("{} ({})", label, join_deps(", ")));
                // An address whose index a `[index.repos.<name>]` table
                // redirects is installed from that source, and says so: an
                // installation from a branch checkout must not read as one
                // from the published index (#634, C4).
                std::set<std::string> redirected;
                for (auto const& d : declaredDeps) {
                    const auto colon = d.find(':');
                    if (colon == std::string::npos) continue;
                    const auto index = d.substr(0, colon);
                    for (auto const& r : cfg.indexRepos) {
                        if (!r.fromConfig || r.name != index) continue;
                        if (r.name == "mcpplibs" && r.url == mcpp::config::kMcpplibsIndexUrl)
                            continue;
                        if (redirected.insert(index).second)
                            mcpp::ui::status("Index", std::format(
                                "{} -> {} ([index.repos.{}] in config.toml)",
                                r.name, r.url, r.name));
                    }
                }
                // GLOBAL scope, and the scope is the whole point.
                //
                // The obvious alternative -- `install_packages` against
                // `make_project_xlings_env` -- installs at PROJECT scope,
                // and that measurably does not work: on a fresh MCPP_HOME
                // the headers land in
                // `<proj>/.mcpp/.xlings/subos/_/usr/include` while
                // `--sysroot` names `<MCPP_HOME>/registry/subos/default`,
                // so `#include <gbm.h>` still failed with the dependency
                // installed and declared. Two SubOS views, and the payload
                // in the one the compiler does not read.
                //
                // `make_xlings_env` is the GLOBAL env, so this lands in the
                // registry whose SubOS *is* mcpp's sysroot -- the same
                // place `[toolchain]` has always installed into. A project
                // dependency and a toolchain dependency now agree on where
                // they live, which is the only arrangement in which one
                // `--sysroot` can see both.
                //
                // `install_packages` rather than `resolve_xpkg_path`: the
                // latter requires `<name>@<version>` and rejects a bare
                // `mesa`, while a manifest is entitled to name a package
                // without pinning it. install_packages resolves the version
                // itself and reports an ambiguous name with its candidates,
                // which is the error the author can act on.
                // Built with the JSON library rather than by formatting
                // the strings in. `deps` is manifest input, so a name
                // containing a quote or a backslash would otherwise emit
                // malformed JSON and the failure would surface as an
                // unrelated xlings parse error naming neither the manifest
                // nor the key.
                nlohmann::json args;
                args["targets"] = declaredDeps;
                args["yes"]     = true;

                mcpp::fetcher::InstallProgressHandler progress;
                auto r = mcpp::provider::open(xlEnv)->call("install_packages", args.dump(), &progress);
                // `if (!r)` IS NOT THE FAILURE TEST, AND TESTING ONLY
                // IT MADE THIS PATH REPORT SUCCESS FOR EVERY FAILURE XLINGS
                // CAN REPORT.
                //
                // `xlings::call` returns `expected<CallResult, string>` and
                // is in the VALUE state whenever the child ran at all — the
                // error channel means "the call did not happen". A
                // capability's own status arrives inside `CallResult`,
                // parsed off the NDJSON `{"kind":"result","exitCode":N}`
                // line, because the xlings process itself exits 0 by design
                // once it has spoken the protocol.
                //
                // Measured before this fix: a manifest declaring a package
                // that cannot exist printed `Provisioning [xlings] deps
                // (…)`, xlings answered `E_NOT_FOUND` with `exitCode: 1`,
                // and mcpp stamped it as done and reported a successful
                // build. #531 was written because "the declaration looked
                // accepted and did nothing" is the worst shape a config key
                // can have; unread, its own fix reproduced that shape and
                // the stamp made it permanent.
                //
                // The correct idiom is not new — the dependency install
                // path in this same file reads `r->exitCode` — it was
                // simply not applied here.
                const bool called   = r.has_value();
                const int  childRc  = called ? r->exitCode : -1;
                if (!called || childRc != 0) {
                    // Prefer xlings' own message: for an unresolvable name
                    // it names the repos it searched and whether the index
                    // is current, which is the part the author can act on.
                    std::string why = !called ? r.error()
                        : (r->error ? r->error->message
                                    : std::format("xlings exited {}", childRc));
                    if (auto captured = progress.captured_error();
                        !captured.empty() && called && !r->error)
                        why = captured;
                    // The hint is where "run `xlings update` if the package
                    // was just published" lives, and for the commonest
                    // failure — a name that is not in the synced index —
                    // it is the whole of the actionable content.
                    if (called && r->error && !r->error->hint.empty())
                        why += "\n       " + r->error->hint;
                    if (called && mcpp::effects::offline_mode())
                        return std::unexpected(mcpp::pm::offline_unavailable(label, why));
                    // xlings' own diagnostic, with its hint, IS the report
                    // (design 2026-10-26 D17). This used to end with "you can
                    // install them manually with: xlings install …" -- the
                    // same install, which meets the same refusal, so the one
                    // line of advice was the one that could not help. An
                    // ambiguous bare name ("mesa" matching two repos) lands
                    // here, and xlings' own message names the candidates.
                    return std::unexpected(std::format(
                        "provisioning {} failed: {}\n"
                        "       the whole failure is in ~/.mcpp/log/mcpp.log; `mcpp self doctor` "
                        "reports the state of mcpp's package home",
                        label, why));
                }
                // What xlings resolved each address to, where it says so
                // (protocol 1.1). Recorded per address so every later lookup
                // -- the root's, a member's, a dependency's build program --
                // gets xlings' answer rather than a re-derivation of it.
                for (auto const& e : r->dataEvents)
                    if (e.dataKind == "install_targets")
                        mcpp::provider::open(xlEnv)->remember(e);
                // Written only on success, for the same reason the check
                // above exists: a stamp is a record that the effect
                // happened, and recording an effect that did not is worse
                // than not recording it — the next build skips the attempt.
                std::error_code sec;
                std::filesystem::create_directories(stamp.parent_path(), sec);
                if (std::ofstream out{stamp}; out) out << want;
            }
            // Payloads this run used (`mcpp fetch --to`), as declared: the
            // provider resolves an address that names no version.
            for (auto const& d : declaredDeps) mcpp::effects::note_package_used(d);
    return {};
}

std::string with_index_cause(std::string msg) {
    if (auto hint = mcpp::pm::unusable_index_hint(); !hint.empty())
        msg += "\n" + hint;
    return msg;
}

} // namespace mcpp::build
