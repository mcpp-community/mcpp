// mcpp.pm.commands — package-management CLI commands.
//
// Hosts `cmd_add` / `cmd_remove` / `cmd_update` — the user-facing
// commands that mutate `mcpp.toml` and `mcpp.lock`. Previously sat
// in `cli.cppm`'s detail namespace; PR-R5 of the pm subsystem refactor
// (`.agents/docs/2026-05-08-pm-subsystem-architecture.md`) moves them
// into the pm subsystem so `cli.cppm` is responsible only for the
// global CLI framework + non-pm commands.
//
// The bodies started life as a strict zero-behavior-change move out of
// `cli.cppm`; `cmd_add` has since grown the index existence gate (#305).

export module mcpp.pm.commands;

import std;
import mcpplibs.cmdline;

export namespace mcpp::pm::commands {

int cmd_add(const mcpplibs::cmdline::ParsedArgs& parsed);

int cmd_remove(const mcpplibs::cmdline::ParsedArgs& parsed);

int cmd_update(const mcpplibs::cmdline::ParsedArgs& parsed);

} // namespace mcpp::pm::commands

module :private;

import mcpp.config;
import mcpp.fetcher.progress;      // bootstrap progress for load_or_init
import mcpp.manifest;             // kDefaultNamespace alias
import mcpp.lockfile;             // load / write (still via shim)
import mcpp.pm.lock_io;           // parse_git_source: the branch an entry names
import mcpp.toolchain.platform;
import mcpp.pm.dep_spec;          // DependencyCoordinate
import mcpp.pm.dependency_selector; // same candidates the manifest parser derives
import mcpp.pm.index_route;       // shared index routing (with mcpp.build.prepare)
import mcpp.pm.index_refresh;     // shared refresh policy (with mcpp.build.prepare)
import mcpp.pm.resolver;          // is_version_constraint
import mcpp.project;              // shared find_manifest_root
import mcpp.ui;
import mcpp.diag;
import mcpp.provider;
import mcpp.provider.select;               // index freshness
import mcpp.pm.index_management;   // the kinds of package; the query's index refresh
import mcpp.fetcher;

namespace mcpp::pm::commands::detail {

// Render candidate coordinates the way prepare's resolution error does, so a
// rejected `mcpp add` and a failed `mcpp build` name the same identities.
std::string format_tried(
    const std::vector<mcpp::pm::DependencyCoordinate>& candidates) {
    std::string tried;
    for (auto& c : candidates) {
        if (!tried.empty()) tried += ", ";
        tried += c.namespace_.empty()
            ? std::format("(no namespace, {})", c.shortName)
            : std::format("({}, {})", c.namespace_, c.shortName);
    }
    return tried;
}

// A version the descriptor does not publish is worth flagging but not worth
// refusing over: version tables are per-OS, so "absent for this host" is not
// "absent". Say what IS published and let the user decide — the alternative is
// a hard failure on a dependency that resolves fine on the platform it was
// added for.
void warn_unpublished_version(std::string_view lua,
                                     std::string_view display,
                                     const std::string& version) {
    if (mcpp::pm::is_version_constraint(version)) return;
    auto versions = mcpp::manifest::list_xpkg_versions(
        lua, mcpp::toolchain::platform::HostPlatform::current());
    if (versions.empty()) return;
    if (std::ranges::find(versions, version) != versions.end()) return;

    std::string avail;
    for (auto& v : versions) {
        if (!avail.empty()) avail += ", ";
        avail += v;
    }
    mcpp::diag::warning("pm", std::format(
        "'{}' has no version {} published for this platform — available: {}",
        display, version, avail));
}

// The manifest's text, and its replacement, as `mcpp add` and `mcpp remove` read and write it.
std::optional<std::string> read_manifest(const std::filesystem::path& manifestPath) {
    std::ifstream in(manifestPath, std::ios::binary);
    if (!in) {
        mcpp::ui::error(std::format("cannot read '{}'", manifestPath.string()));
        return std::nullopt;
    }
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

bool write_manifest(const std::filesystem::path& manifestPath, std::string_view text) {
    std::ofstream os(manifestPath, std::ios::binary | std::ios::trunc);
    os.write(text.data(), static_cast<std::streamsize>(text.size()));
    os.close();
    if (!os) {
        mcpp::ui::error(std::format("write '{}' failed", manifestPath.string()));
        return false;
    }
    return true;
}

// A PROVIDER'S PACKAGE IS ADDED TO THE PROJECT ENVIRONMENT (design 2026-12-06 §4.5.1): a tool, a
// runtime, a sysroot, written into `[xlings.workspace]` under the key its search line printed.
// The verbs that need it are its `when`, as `--when` states it; a library's tables (`--dev`,
// `--build`) are not its words.
int add_tool(const std::filesystem::path& manifestPath, const mcpp::pm::FoundPackage& found,
                    std::string version, std::optional<std::string> when, std::string_view tableFlag) {
    const auto& id = found.named.identity;
    if (!tableFlag.empty()) {
        mcpp::ui::error(std::format("{} names a table of libraries, and {} is a tool\n  help: a tool states "
                                    "it with --when {}", tableFlag, id, tableFlag == "--dev" ? "dev" : "build"));
        return 2;
    }
    const auto& versions = found.d.versions;
    if (version.empty()) {
        if (versions.empty()) {
            mcpp::ui::error(std::format("{} publishes no version", id));
            return 1;
        }
        version = versions.front();
    } else if (!versions.empty() && std::ranges::find(versions, version) == versions.end()) {
        mcpp::ui::error(std::format("{} publishes no version {}; it has {}", id, version,
                                    mcpp::manifest::join_versions_desc(versions, versions.size())));
        return 1;
    }
    auto text = read_manifest(manifestPath);
    if (!text) return 2;
    auto edited = mcpp::manifest::upsert_workspace_text(*text, found.named.ns, found.named.name, version,
                                                        when.value_or(""));
    if (!edited) {
        mcpp::ui::error(edited.error());
        return 2;
    }
    if (!write_manifest(manifestPath, *edited)) return 2;
    const auto written = mcpp::manifest::parse_string(*edited);
    mcpp::ui::status("Added", std::format("{} {} to [xlings.{}]{}", id, version,
                                          written ? written->xlings.table : std::string("dependencies"),
                                          when ? std::format(" (when {})", *when) : std::string{}));
    mcpp::diag::closing("add", "mcpp build installs it for the build programs, the tests and mcpp run");
    return 0;
}

} // namespace mcpp::pm::commands::detail

namespace mcpp::pm::commands {

int cmd_add(const mcpplibs::cmdline::ParsedArgs& parsed) {
    std::string spec = parsed.positional(0);
    if (spec.empty()) {
        mcpp::ui::error("usage: mcpp add [<ns>.]<pkg>@<version>");
        return 2;
    }

    // Split exactly one optional @<version> tail before doing config or index
    // I/O. Multiple delimiters are never reinterpreted as part of a package
    // identity or version.
    std::string rawNameSpec, version;
    auto at = spec.find('@');
    if (at == std::string::npos) {
        rawNameSpec = spec;
    } else {
        if (spec.find('@', at + 1) != std::string::npos) {
            mcpp::ui::error(std::format(
                "invalid package spec '{}': multiple '@' delimiters", spec));
            return 2;
        }
        rawNameSpec = spec.substr(0, at);
        version = spec.substr(at + 1);
        // `name@` states a version and gives none; without the `@` the newest is taken.
        if (version.empty()) {
            mcpp::ui::error(std::format(
                "invalid package spec '{}': no version after '@'\n  help: `mcpp add {}` takes the newest version",
                spec, rawNameSpec));
            return 2;
        }
    }

    for (unsigned char ch : version) {
        if (ch < 0x20 || ch == 0x7f || ch == '"' || ch == '\\') {
            mcpp::ui::error(std::format(
                "invalid package version in '{}': unsafe TOML string character",
                spec));
            return 2;
        }
    }

    const bool dev = parsed.is_flag_set("dev"), buildDep = parsed.is_flag_set("build");
    if (dev && buildDep) {
        mcpp::ui::error("--dev and --build name two tables; give one");
        return 2;
    }
    const auto when = parsed.value("when");
    if (when && *when != "build" && *when != "run" && *when != "dev") {
        mcpp::ui::error(std::format("--when takes build, run or dev, not `{}`", *when));
        return 2;
    }

    auto root = mcpp::project::find_manifest_root(std::filesystem::current_path());
    if (!root) { mcpp::ui::error(mcpp::project::no_project_message()); return 2; }
    auto manifestPath = *root / "mcpp.toml";
    auto cfg = mcpp::config::load_or_init(
        /*quiet=*/false, mcpp::fetcher::make_bootstrap_progress_callback());
    if (!cfg) {
        mcpp::ui::error(cfg.error().message);
        return 4;
    }
    // The newest version is the index's answer: read it fresh (design
    // 2026-12-06 §4.10), or say how old the local one is.
    if (version.empty() && !mcpp::pm::refresh_for_query(*cfg)) return mcpp::pm::no_local_index();

    // Canonical CLI syntax is `[ns.]name@version`. A colon names a provider's
    // package (`xim:fx`), which goes to the project environment; for an mcpp
    // package it is the historical `ns:name@version` form, kept for one
    // migration release and normalized before validation, lookup,
    // diagnostics, or manifest mutation. The descriptor tells the two apart.
    bool legacyColon = false;
    std::string selectorSpelling = rawNameSpec;
    if (auto col = rawNameSpec.find(':'); col != std::string::npos) {
        if (rawNameSpec.find(':', col + 1) != std::string::npos
            || col == 0 || col + 1 == rawNameSpec.size()) {
            mcpp::ui::error(std::format(
                "invalid package spec '{}': expected <namespace>:<name>", spec));
            return 2;
        }
        mcpp::fetcher::Fetcher f(*cfg);
        if (auto found = mcpp::pm::find_package(f, rawNameSpec);
            found && found->named.kind == mcpp::pm::PackageKind::Tool)
            return detail::add_tool(manifestPath, *found, version, when,
                                    dev ? "--dev" : buildDep ? "--build" : "");
        legacyColon = true;
        selectorSpelling = std::format("{}.{}",
            rawNameSpec.substr(0, col), rawNameSpec.substr(col + 1));
    }

    auto parsedSelector = mcpp::pm::parse_package_selector(selectorSpelling);
    if (!parsedSelector) {
        mcpp::ui::error(parsedSelector.error().message);
        return 2;
    }
    auto coordinate = mcpp::pm::normalize_package_selector(*parsedSelector);
    const bool namespaceOmitted = !parsedSelector->namespace_.has_value();
    // Not const: a namespace-omitted selector that only the deprecated
    // bare-name rungs can serve is MIGRATED here, so what lands in mcpp.toml
    // is the canonical identity rather than the spelling that is going away.
    std::string canonicalSelector =
        mcpp::pm::format_package_selector(coordinate);
    const std::string& ns = coordinate.namespace_;
    const std::string& shortName = coordinate.shortName;

    if (legacyColon) {
        mcpp::diag::warning("pm", std::format(
            "package selector '{}' is deprecated; use `mcpp add {}{}`",
            rawNameSpec, canonicalSelector, version.empty() ? std::string{} : "@" + version));
    }
    if (when) {
        mcpp::ui::error(std::format("--when states when a tool is installed, and {} is a library\n  help: a "
                                    "library states it with --dev or --build", canonicalSelector));
        return 2;
    }

    // ── Existence gate (#305) ──────────────────────────────────────────
    // Refuse to write a dependency no index can serve, so a typo fails here
    // instead of halfway into the next `mcpp build`. Two rules keep the gate
    // from refusing packages that are perfectly real:
    //
    //   • It probes the SAME exact coordinate the manifest parser will derive
    //     from the key about to be written. A dotted selector is a namespace
    //     path, not an ordered search: `capi.lua` means only `(capi, lua)`.
    //   • It reads through mcpp.pm.index_route, the same routing
    //     `mcpp.build.prepare` resolves dependencies with. A package served by
    //     a project `[indices]` entry therefore counts as present, and a
    //     namespace no readable index can speak for is reported as unverified
    //     rather than rejected: refusing an add is only correct when absence
    //     was actually proven.
    {
        auto selector = mcpp::pm::make_direct_dependency_selector(
            ns, shortName, canonicalSelector);

        auto indices = mcpp::pm::effective_indices(*root);
        mcpp::pm::IndexRoute route{ &indices, *root, &*cfg };

        // One release train of diagnostics for the former dotted-candidate
        // rule. The old primary is never appended to the real lookup: its
        // presence only earns a warning with two copyable exact selectors.
        if (auto old = mcpp::pm::legacy_prefixed_coordinate(coordinate)) {
            auto oldSelector = mcpp::pm::make_direct_dependency_selector(
                old->namespace_, old->shortName,
                mcpp::pm::format_package_selector(*old));
            auto oldFound = mcpp::pm::lookup_descriptor(
                route, oldSelector.candidates);
            if (oldFound.hit) {
                mcpp::diag::warning("pm", std::format(
                    "package selector '{}' now resolves exactly to '{}'; an "
                    "older mcpp would select the existing package '{}'. Use "
                    "'{}' to keep the old identity or keep '{}' for the new "
                    "exact identity",
                    selectorSpelling, canonicalSelector,
                    mcpp::pm::format_package_selector(*old),
                    mcpp::pm::format_package_selector(*old),
                    canonicalSelector));
            }
        }

        auto found = mcpp::pm::lookup_descriptor(route, selector.candidates);
        if (!found.error.empty()) {
            mcpp::ui::error(found.error);
            return 2;
        }

        // Does the shared registry answer for any identity we tried? It is the
        // only index a refresh can do anything about — a project
        // `[indices] path = …` is whatever the user has on disk.
        const bool registryInvolved = std::ranges::any_of(selector.candidates,
            [&](const mcpp::pm::DependencyCoordinate& c) {
                auto* idx = route.find_for(c);
                return !idx || idx->is_builtin();
            });

        // Only pay for a refresh when the answer was "no" and the registry is
        // the thing that would have answered — a package already on disk costs
        // zero network round-trips. This site had the right shape before #315;
        // it now shares the decision with `mcpp build` instead of re-deriving
        // it, so the two cannot drift on debounce, offline or opt-out.
        if (!found.hit && found.conclusive && registryInvolved) {
            auto xlEnv = mcpp::config::make_xlings_env(*cfg);
            auto d = mcpp::pm::decide_for_miss(
                mcpp::pm::policy_for(*cfg), xlEnv, canonicalSelector);
            if (auto r = mcpp::pm::apply(d, xlEnv); !r)
                mcpp::diag::warning("pm", r.error());
            if (d.shouldRefresh)
                found = mcpp::pm::lookup_descriptor(route, selector.candidates);
            if (!found.error.empty()) {
                mcpp::ui::error(found.error);
                return 2;
            }
        }

        // One-release bare-name migration, mirroring build-time resolution.
        // `mcpp add` is the cheapest place a user can be moved off the old
        // spelling, because it can perform the edit for them: the warning here
        // is followed by the canonical identity actually being written.
        if (!found.hit && namespaceOmitted) {
            for (auto& legacy : mcpp::pm::legacy_bare_candidates(coordinate)) {
                auto legacySelector = mcpp::pm::make_direct_dependency_selector(
                    legacy.namespace_, legacy.shortName,
                    mcpp::pm::format_package_selector(legacy));
                auto legacyFound = mcpp::pm::lookup_descriptor(
                    route, legacySelector.candidates);
                if (!legacyFound.hit) continue;

                auto resolved = legacyFound.hit->coord;
                if (resolved.namespace_.empty())
                    resolved.namespace_ = legacyFound.hit->declaredNs;
                const auto previous = canonicalSelector;
                coordinate = resolved;
                canonicalSelector =
                    mcpp::pm::format_package_selector(coordinate);
                found = std::move(legacyFound);
                // The namespace-less rung can resolve to the same spelling the
                // user typed (an upstream package that declares no namespace at
                // all). Nothing is being migrated there, so say nothing.
                if (canonicalSelector != previous) {
                    mcpp::diag::warning("pm", std::format(
                        "'{}' matched no package; namespace omission means `{}` "
                        "only. '{}' does exist, so it is being written instead "
                        "— the deprecated bare-name search is removed in {}.",
                        previous, mcpp::pm::kDefaultNamespace,
                        canonicalSelector,
                        mcpp::pm::kBareNameFallbackRemovedIn));
                }
                break;
            }
        }

        if (!found.hit && found.conclusive) {
            std::string hint;
            if (!selector.candidates.empty()) {
                for (auto& suggestion : mcpp::pm::cross_namespace_suggestions(
                         route, selector.candidates.front().shortName)) {
                    hint += "\n    " + suggestion.fqn + suggestion.versions_label();
                }
            }
            if (!hint.empty()) {
                hint = "\n  a package with this name exists under another "
                       "namespace:" + hint;
            }
            if (registryInvolved) {
                hint += "\n  help: `mcpp index update` if it was published "
                        "recently";
            }
            if (!selector.candidates.empty()) {
                hint += "\n  route: " +
                    route.describe(selector.candidates.front().namespace_);
            }
            mcpp::ui::error(std::format(
                "package '{}' not found in any configured index\n  tried: {}{}",
                canonicalSelector, detail::format_tried(selector.candidates),
                hint));
            return 2;
        }
        if (!found.hit && version.empty()) {
            mcpp::ui::error(std::format(
                "no readable index covers '{}', so its newest version is not known\n  help: give it: "
                "mcpp add {}@<version>", canonicalSelector, canonicalSelector));
            return 2;
        }
        if (!found.hit) {
            mcpp::diag::warning("pm", std::format(
                "'{}' could not be verified — no readable index covers that "
                "namespace yet; adding it unchecked", canonicalSelector));
        } else if (version.empty()) {
            // NO VERSION WRITTEN: the newest the index publishes for this
            // host, written exactly -- the manifest stays reproducible, and
            // search, info and add need no version copied between them.
            auto newest = mcpp::pm::resolve_semver(coordinate.namespace_, coordinate.shortName, "*", route,
                                                   mcpp::toolchain::platform::HostPlatform::current());
            if (!newest) {
                mcpp::ui::error(newest.error());
                return 1;
            }
            version = *newest;
        } else {
            detail::warn_unpublished_version(
                found.hit->lua, canonicalSelector, version);
        }
    }

    auto source = detail::read_manifest(manifestPath);
    if (!source) return 2;

    // `mcpp add` and scaffold injection share one structured, source-preserving
    // editor. Default identities go under [dependencies]; foreign/nested
    // identities use [dependencies.<namespace>] with the short key.
    const auto tableKind = buildDep ? mcpp::manifest::DependencyTableKind::Build
                         : dev      ? mcpp::manifest::DependencyTableKind::Dev
                                    : mcpp::manifest::DependencyTableKind::Normal;
    const std::string table(mcpp::manifest::dependency_table_name(tableKind));
    auto edited = mcpp::manifest::upsert_dependency_text(*source, {
        .namespace_ = ns,
        .shortName = shortName,
        .version = version,
        .table = tableKind,
    });
    if (!edited) {
        mcpp::ui::error(edited.error());
        return 2;
    }
    if (!detail::write_manifest(manifestPath, *edited)) return 2;

    // The result, then where its usage is (design 2026-12-06 §4.4, §4.6.3).
    // The full identity, as the manifest now states it and as `mcpp info` takes it; the selector
    // form elides the default namespace.
    const auto identity = ns.empty() ? shortName : std::format("{}.{}", ns, shortName);
    mcpp::ui::status("Added", std::format("{} {} to [{}]", identity, version, table));
    mcpp::diag::closing("add", std::format("mcpp info {} --agent-skill-doc prints its usage", identity));
    return 0;
}

int cmd_remove(const mcpplibs::cmdline::ParsedArgs& parsed) {
    std::string name = parsed.positional(0);
    if (name.empty()) {
        mcpp::ui::error("usage: mcpp remove <pkg>");
        return 2;
    }

    auto root = mcpp::project::find_manifest_root(std::filesystem::current_path());
    if (!root) { mcpp::ui::error(mcpp::project::no_project_message()); return 2; }
    auto manifestPath = *root / "mcpp.toml";

    std::ifstream in(manifestPath);
    std::stringstream ss; ss << in.rdbuf();
    std::string text = ss.str();

    // A provider's package the project environment states (`mcpp add xim:fx`)
    // is removed from it; any other colon spelling is an mcpp package's.
    if (auto col = name.find(':'); col != std::string::npos && col > 0 && col + 1 < name.size()) {
        if (parsed.is_flag_set("dev") || parsed.is_flag_set("build")) {
            // A library's table; the tool's entry is looked for below as a dependency.
        } else if (auto tool = mcpp::manifest::remove_workspace_text(text, name.substr(0, col), name.substr(col + 1));
                   !tool) {
            mcpp::ui::error(tool.error());
            return 2;
        } else if (*tool) {
            if (!detail::write_manifest(manifestPath, **tool)) return 2;
            const auto before = mcpp::manifest::parse_string(text);
            mcpp::ui::status("Removed", std::format("{} from [xlings.{}]", name,
                                                    before ? before->xlings.table : std::string("dependencies")));
            return 0;
        }
    }

    // Accept the same canonical selector as `mcpp add`; retain `ns:name` as a
    // one-release migration alias.
    bool legacyColon = false;
    std::string selectorSpelling = name;
    if (auto col = name.find(':'); col != std::string::npos) {
        if (name.find(':', col + 1) != std::string::npos
            || col == 0 || col + 1 == name.size()) {
            mcpp::ui::error(std::format(
                "invalid package selector '{}': expected <namespace>:<name>",
                name));
            return 2;
        }
        legacyColon = true;
        selectorSpelling = std::format(
            "{}.{}", name.substr(0, col), name.substr(col + 1));
    }
    auto parsedSelector = mcpp::pm::parse_package_selector(selectorSpelling);
    if (!parsedSelector) {
        mcpp::ui::error(parsedSelector.error().message);
        return 2;
    }
    auto coordinate = mcpp::pm::normalize_package_selector(*parsedSelector);
    const auto canonicalSelector =
        mcpp::pm::format_package_selector(coordinate);
    const auto& ns = coordinate.namespace_;
    const auto& shortName = coordinate.shortName;
    const bool isDefaultNs = ns == mcpp::manifest::kDefaultNamespace;
    const std::string singleTableKey = isDefaultNs
        ? shortName : canonicalSelector;
    if (legacyColon) {
        mcpp::diag::warning("pm", std::format(
            "package selector '{}' is deprecated; use `mcpp remove {}`",
            name, canonicalSelector));
    }

    // The editor that `mcpp add` writes through, and the table the flags name.
    if (parsed.is_flag_set("dev") && parsed.is_flag_set("build")) {
        mcpp::ui::error("--dev and --build name two tables; give one");
        return 2;
    }
    const auto table = parsed.is_flag_set("build") ? mcpp::manifest::DependencyTableKind::Build
                     : parsed.is_flag_set("dev")   ? mcpp::manifest::DependencyTableKind::Dev
                                                   : mcpp::manifest::DependencyTableKind::Normal;
    const auto tableName = mcpp::manifest::dependency_table_name(table);
    auto removed = mcpp::manifest::remove_dependency_text(text, ns, shortName, table);
    if (!removed) {
        mcpp::ui::error(removed.error());
        return 2;
    }
    if (!*removed) {
        mcpp::ui::error(std::format(
            "no dependency '{}' in [{}] of mcpp.toml", canonicalSelector, tableName));
        return 1;
    }
    text = std::move(**removed);
    std::ofstream os(manifestPath);
    os << text;
    // The package's full identity, as `add` names it (`Added mcpplibs.cmdline …`).
    mcpp::ui::status("Removed", std::format("{} from [{}]", ns.empty() ? shortName : std::format("{}.{}", ns, shortName),
                                            tableName));
    // Also clean lockfile entry if present
    auto lockPath = *root / "mcpp.lock";
    if (std::filesystem::exists(lockPath)) {
        if (auto lock = mcpp::lockfile::load(lockPath); lock) {
            std::erase_if(lock->packages,
                [&](const auto& p) { return p.name == canonicalSelector; });
            if (auto written = mcpp::lockfile::write(*lock, lockPath); !written) {
                mcpp::ui::error(written.error().message);
                return 1;
            }
        }
    }
    return 0;
}

int cmd_update(const mcpplibs::cmdline::ParsedArgs& parsed) {
    std::optional<std::string> only;
    if (parsed.positional_count() > 0) only = parsed.positional(0);

    auto root = mcpp::project::find_manifest_root(std::filesystem::current_path());
    if (!root) { mcpp::ui::error(mcpp::project::no_project_message()); return 2; }

    // Refresh the index FIRST (#315/D6).
    //
    // Until #329 this command changed nothing at all: it dropped lock
    // entries and told the user to run `mcpp build`, but the build path
    // never read mcpp.lock. #329 made the lock authoritative for git
    // branch deps — `mcpp build` now deliberately rebuilds the recorded
    // commit — so dropping an entry here is the one thing that lets a
    // branch advance. That is half of what this command does; the index
    // refresh below is the other half, covering registry-served version
    // deps. Explicit intent, so no debounce and no TTL — but still
    // refused when offline, loudly, rather than silently doing nothing
    // again.
    // Skipped when nothing in the project is served by the shared registry:
    // syncing it does nothing for path deps, git deps or a project `[indices]`
    // entry, and paying a multi-repo network round-trip to achieve nothing is
    // the exact behaviour #315 is about.
    if (auto cfg = mcpp::config::load_or_init(
            /*quiet=*/false, mcpp::fetcher::make_bootstrap_progress_callback())) {
        // The effective manifest: `x.workspace = true` entries are resolved,
        // and a member that omits `version` still loads (#690, W4).
        std::optional<mcpp::manifest::Manifest> m;
        if (auto effective = mcpp::project::load_effective_manifest(*root))
            m = std::move(effective->manifest);
        bool registryInvolved = false;
        if (m) {
            auto indices = mcpp::pm::effective_indices(*root);
            mcpp::pm::IndexRoute route{ &indices, *root, &*cfg };
            for (auto& [_, spec] : m->dependencies)
                if (mcpp::pm::routes_to_builtin(route, spec)) { registryInvolved = true; break; }
            // A stated toolchain is an index's answer too (SPEC-006 §2.7):
            // the update re-resolves it against the refreshed index.
            if (!m->toolchain.byPlatform.empty()) registryInvolved = true;
        }
        if (registryInvolved) {
            auto xlEnv = mcpp::config::make_xlings_env(*cfg);
            if (auto r = mcpp::pm::force_refresh(xlEnv); !r) {
                mcpp::ui::error(r.error());
                return 1;
            }
        }
    } else {
        mcpp::diag::warning("pm", cfg.error().message);
    }

    auto lockPath = *root / "mcpp.lock";
    if (only) {
        // Targeted update — drop just that lock entry; next build will refetch.
        if (std::filesystem::exists(lockPath)) {
            auto lock = mcpp::lockfile::load(lockPath);
            if (lock) {
                // A branch is one commit for every package of its repository in
                // a resolution (mcpp#1089), so the entries of the same branch
                // are dropped with the one named, and the branch advances for all.
                std::optional<mcpp::pm::LockedGitSource> branch;
                for (auto const& p : lock->packages)
                    if (p.name == *only)
                        if (auto g = mcpp::pm::parse_git_source(p.source); g && g->refKind == "branch")
                            branch = std::move(*g);
                std::erase_if(lock->packages, [&](const auto& p) {
                    if (p.name == *only) return true;
                    if (!branch) return false;
                    auto g = mcpp::pm::parse_git_source(p.source);
                    return g && g->url == branch->url && g->refKind == "branch" && g->ref == branch->ref;
                });
                // A toolchain by its request (`xim:gcc@16`) or its package
                // (`gcc`): the next build resolves it again.
                std::erase_if(lock->toolchains, [&](const auto& t) {
                    std::string_view r = t.request;
                    if (r == *only) return true;
                    if (r.starts_with("xim:")) r.remove_prefix(4);
                    return r.starts_with(*only + "@");
                });
                if (auto written = mcpp::lockfile::write(*lock, lockPath); !written) {
                    mcpp::ui::error(written.error().message);
                    return 1;
                }
            }
        }
        mcpp::ui::status("Updated", std::format("{} in mcpp.lock", *only));
    } else {
        // Wholesale update — wipe the lockfile.
        std::error_code ec;
        std::filesystem::remove(lockPath, ec);
        mcpp::ui::status("Updated", "every dependency: mcpp.lock cleared");
    }
    mcpp::diag::closing("update", "mcpp build resolves again and writes mcpp.lock");
    return 0;
}

} // namespace mcpp::pm::commands

