// mcpp.pm.index_management — registry/index operations: search, list, add,
// remove, update, pin, unpin.
// Bodies moved verbatim from the CLI layer. Zero behavior change.

export module mcpp.pm.index_management;

import std;
import mcpp.config;
import mcpp.fetcher;
import mcpp.fetcher.progress;
import mcpp.lockfile;
import mcpp.manifest;
import mcpp.effects;
import mcpp.project;
import mcpp.pm.index_route;
import mcpp.pm.dependency_selector;   // `mcpp info`: the package named, as `mcpp add` reads it
import mcpp.pm.package_manifest;    // a package's features (mcpp#992)
import mcpp.toolchain.platform;
import mcpp.ui;
import mcpp.provider;
import mcpp.provider.select;
import nlohmann.json;
import mcpp.wire;   // `--format json` (design 2026-10-26 §5.6)

namespace mcpp::pm {

// `mcpp search <keyword> [--all-versions]`.
//
// Each hit line appends the versions the package publishes, merged across
// its descriptor's per-OS tables (#487): the latest three by default, all of
// them under --all-versions. A hit with no readable descriptor prints exactly
// as before — enrichment is best-effort display, never a failure.
//
// `--format json` (design 2026-10-26 §5.6): the `mcpp.search` envelope, one
// record per package with every version and the descriptor's licenses and
// repository. The keyword may be empty there, which lists the whole catalogue
// in one call -- what an editor's library browser reads instead of parsing
// the index's Lua itself.
export int search_packages(const std::string& keyword, bool allVersions, bool json = false) {
    auto cfg = mcpp::config::load_or_init(/*quiet=*/false, mcpp::fetcher::make_bootstrap_progress_callback());
    if (!cfg) { mcpp::ui::error(cfg.error().message); return 4; }

    // THE ONLY TIME-DRIVEN REFRESH LEFT IN MCPP, and deliberately so.
    //
    // Everywhere else the question is "can the resolver work with what is on
    // disk", which is answerable offline and therefore what #315 made the gate.
    // Search has no such local answer to check: the user is asking what EXISTS
    // upstream, so a stale index gives a confidently wrong answer ("no matches"
    // for a package published last week) rather than a slow one. A TTL is the
    // right instrument here — do not "unify" this with mcpp.pm.index_refresh.
    // Offline is still honoured: update_index() returns without touching the
    // network, and search reports whatever the local copy holds.
    auto xlEnv = mcpp::config::make_xlings_env(*cfg);
    if (!mcpp::provider::open(xlEnv)->index_fresh(cfg->searchTtlSeconds)) {
        mcpp::ui::status("Updating", "package index (auto-refresh)");
        mcpp::provider::open(xlEnv)->ensure_index_fresh(cfg->searchTtlSeconds, /*quiet=*/true);
    }

    mcpp::fetcher::Fetcher f(*cfg);
    auto hits = f.search(keyword);
    if (json) {
        mcpp::wire::Envelope env{.kind = "mcpp.search",
                                 .effects = {mcpp::wire::Effect::InitMcppHome}};
        if (!hits) {
            env.data = nullptr;
            env.diagnostics.push_back({"MCPP_SEARCH_FAILED", mcpp::wire::Severity::Error,
                                       hits.error().message});
            mcpp::wire::emit(env);
            return 1;
        }
        nlohmann::json packages = nlohmann::json::array();
        const auto described = f.describe_hits(*hits);
        const auto host = mcpp::toolchain::platform::HostPlatform::current();
        for (std::size_t i = 0; i < hits->size(); ++i) {
            const auto& h = (*hits)[i];
            const auto colon = h.name.find(':');
            const auto ns = colon == std::string::npos ? std::string{} : h.name.substr(0, colon);
            const auto name = colon == std::string::npos ? h.name : h.name.substr(colon + 1);
            const auto& d = described[i];
            nlohmann::json e{
                {"id", h.name},
                {"namespace", ns},
                {"name", name},
                {"description", h.description},
                {"versions", d.versions},
                {"licenses", d.catalog.licenses},
                {"repo", d.catalog.repo},
                {"index", h.source},
            };
            // The features of the newest version, read from what this
            // home holds and never by installing (mcpp#992, SPEC-010 §5).
            if (d.mcppPackage && !d.versions.empty()) {
                const auto& newest = d.versions.front();
                const auto dir = f.install_path(ns, name, newest).value_or(std::filesystem::path{});
                e["features"] = mcpp::pm::feature_answer_json(
                    mcpp::pm::package_features(d.descriptor, dir, name, newest, host));
            }
            packages.push_back(std::move(e));
        }
        env.data = {{"keyword", keyword}, {"packages", std::move(packages)}};
        mcpp::wire::emit(env);
        return 0;
    }
    if (!hits) { mcpp::ui::error(hits.error().message); return 1; }

    if (hits->empty()) {
        std::println("");
        std::println("No packages match `{}`.", keyword);
        return 0;
    }
    constexpr std::size_t kAllVersions = std::numeric_limits<std::size_t>::max();
    std::println("");
    for (auto& h : *hits) {
        auto versions = f.versions_for_hit(h);
        if (versions.empty()) {
            std::println("  {:<20}  {}", h.name, h.description);
        } else {
            std::println("  {:<20}  {}  ({})", h.name, h.description,
                         mcpp::manifest::join_versions_desc(
                             versions, allVersions ? kAllVersions
                                                   : mcpp::manifest::kVersionsShown));
        }
    }
    return 0;
}

// `mcpp info <package>[@<version>]` (2026.12.4.1): one package of the indices,
// in the depth `search` does not give a list -- its description, licenses and
// repository, every version and the systems the newest serves, whether it is an
// mcpp package and its features, what this project states and locks of it, and
// the `mcpp add` line. Read from the index descriptor and the project's files;
// nothing is installed.
//
// `--format json`: the `mcpp.info` envelope.
export int package_info(const std::string& spelling, bool json = false) {
    const auto at = spelling.find('@');
    const auto name = spelling.substr(0, at);
    const auto wanted = at == std::string::npos ? std::string{} : spelling.substr(at + 1);
    auto selector = mcpp::pm::parse_package_selector(name);
    if (!selector) { mcpp::ui::error(selector.error().message); return 2; }
    const auto coordinate = mcpp::pm::normalize_package_selector(*selector);
    // The full identity, the default namespace's packages included: the spelling `mcpp add` writes.
    const auto identity = coordinate.namespace_.empty()
        ? coordinate.shortName : std::format("{}.{}", coordinate.namespace_, coordinate.shortName);

    auto cfg = mcpp::config::load_or_init(/*quiet=*/false, mcpp::fetcher::make_bootstrap_progress_callback());
    if (!cfg) { mcpp::ui::error(cfg.error().message); return 4; }
    auto xlEnv = mcpp::config::make_xlings_env(*cfg);
    if (!mcpp::provider::open(xlEnv)->index_fresh(cfg->searchTtlSeconds)) {
        mcpp::ui::status("Updating", "package index (auto-refresh)");
        mcpp::provider::open(xlEnv)->ensure_index_fresh(cfg->searchTtlSeconds, /*quiet=*/true);
    }
    mcpp::fetcher::Fetcher f(*cfg);
    auto hits = f.search(coordinate.shortName);
    if (!hits) { mcpp::ui::error(hits.error().message); return 1; }
    const auto key = coordinate.namespace_ + ":" + coordinate.shortName;
    const auto hit = std::ranges::find_if(*hits, [&](auto const& h) { return h.name == key; });
    if (hit == hits->end()) {
        mcpp::ui::error(std::format("no index holds {}", identity));
        mcpp::ui::line(std::format("help: `mcpp search {}` lists the packages whose name holds it",
                                   coordinate.shortName));
        return 1;
    }
    const auto d = f.describe_hits(std::span(&*hit, 1)).front();
    if (!wanted.empty() && std::ranges::find(d.versions, wanted) == d.versions.end()) {
        mcpp::ui::error(std::format("{} publishes no version {}; it has {}", identity, wanted,
                                    mcpp::manifest::join_versions_desc(d.versions, d.versions.size())));
        return 1;
    }
    const auto version = !wanted.empty() ? wanted : d.versions.empty() ? std::string{} : d.versions.front();
    // The systems `version` is published for, by the descriptor's own platform tables.
    std::vector<std::string> systems;
    for (auto const& platform : mcpp::toolchain::platform::xpkg_platforms) {
        const auto platformKey = mcpp::toolchain::platform::TargetPlatform::for_lint_of(platform);
        if (std::ranges::contains(mcpp::manifest::list_xpkg_versions(d.descriptor, platformKey), version))
            systems.emplace_back(platform);
    }
    nlohmann::json features = nullptr;
    if (d.mcppPackage && !version.empty()) {
        const auto host = mcpp::toolchain::platform::HostPlatform::current();
        const auto dir = f.install_path(coordinate.namespace_, coordinate.shortName, version)
                             .value_or(std::filesystem::path{});
        features = mcpp::pm::feature_answer_json(mcpp::pm::package_features(
            d.descriptor, dir, coordinate.shortName, version, host));
    }
    // What this project states and locks of it.
    std::string stated, table, locked;
    if (auto root = mcpp::project::find_manifest_root(std::filesystem::current_path())) {
        if (auto m = mcpp::manifest::load(*root / "mcpp.toml")) {
            for (auto [t, deps] : {std::pair{"dependencies", &m->dependencies},
                                   std::pair{"dev-dependencies", &m->devDependencies},
                                   std::pair{"build-dependencies", &m->buildDependencies}}) {
                auto dep = std::ranges::find_if(*deps, [&](auto const& kv) {
                    return kv.second.namespace_ == coordinate.namespace_ && kv.second.shortName == coordinate.shortName;
                });
                if (dep == deps->end()) continue;
                stated = dep->second.version;
                table = t;
                break;
            }
        }
        if (auto lock = mcpp::lockfile::load(*root / "mcpp.lock"))
            for (auto const& p : lock->packages)
                if (p.namespace_ == coordinate.namespace_ && p.name == coordinate.shortName) locked = p.version;
    }
    const auto add = version.empty() ? std::string{} : std::format("mcpp add {}@{}", identity, version);
    if (json) {
        mcpp::wire::Envelope env{.kind = "mcpp.info", .effects = {mcpp::wire::Effect::InitMcppHome}};
        env.data = {{"id", identity}, {"namespace", coordinate.namespace_}, {"name", coordinate.shortName},
                    {"description", hit->description}, {"index", hit->source}, {"versions", d.versions},
                    {"version", version}, {"systems", systems}, {"licenses", d.catalog.licenses},
                    {"repo", d.catalog.repo}, {"mcppPackage", d.mcppPackage}, {"features", features},
                    {"stated", stated.empty() ? nlohmann::json(nullptr) : nlohmann::json{{"table", table}, {"version", stated}}},
                    {"locked", locked.empty() ? nlohmann::json(nullptr) : nlohmann::json(locked)},
                    {"add", add}};
        mcpp::wire::emit(env);
        return 0;
    }
    auto join = [](const std::vector<std::string>& v) {
        std::string out;
        for (auto const& s : v) out += (out.empty() ? "" : ", ") + s;
        return out;
    };
    std::println("");
    std::println("  {}  {}", identity, hit->description);
    std::println("    {:<11} {}", "versions", d.versions.empty() ? std::string("none published")
                                   : mcpp::manifest::join_versions_desc(d.versions, mcpp::manifest::kVersionsShown));
    if (!version.empty())
        std::println("    {:<11} {} ({})", "version", version, systems.empty() ? std::string("no system") : join(systems));
    if (!d.catalog.licenses.empty()) std::println("    {:<11} {}", "license", join(d.catalog.licenses));
    if (!d.catalog.repo.empty()) std::println("    {:<11} {}", "repository", d.catalog.repo);
    std::println("    {:<11} {} ({})", "index", hit->source,
                 d.mcppPackage ? "an mcpp package: its mcpp.toml states its modules and features"
                               : "a package the index installs; mcpp reads no manifest of it");
    if (features.is_object() && features.contains("features") && features["features"].is_array()
        && !features["features"].empty()) {
        std::vector<std::string> names;
        for (auto const& ft : features["features"])
            if (ft.is_object() && ft.contains("name")) names.push_back(ft["name"].get<std::string>());
        if (!names.empty()) std::println("    {:<11} {}", "features", join(names));
    }
    if (!stated.empty())
        std::println("    {:<11} [{}] {}{}", "this project", table, stated,
                     locked.empty() ? std::string{} : std::format(", locked {}", locked));
    if (!add.empty() && stated.empty()) std::println("    {:<11} {}", "add", add);
    return 0;
}

// `mcpp index list` — global registries + project [indices].
// `--format json`: the `mcpp.index` envelope -- `registries` (name, url,
// default) and the project's effective `indices` (name, and a path or a url
// with its pin, tag or revision).
export int index_list(bool json = false) {
    auto cfg = mcpp::config::load_or_init(/*quiet=*/false, mcpp::fetcher::make_bootstrap_progress_callback());
    if (!cfg) { mcpp::ui::error(cfg.error().message); return 4; }
    mcpp::fetcher::Fetcher f(*cfg);

    auto repos = f.list_repos();
    if (!repos) { mcpp::ui::error(repos.error().message); return 1; }
    if (json) {
        nlohmann::json registries = nlohmann::json::array();
        if (repos->empty())
            for (auto& r : cfg->indexRepos)
                registries.push_back({{"name", r.name}, {"url", r.url},
                                      {"default", r.name == cfg->defaultIndex}});
        else
            for (auto& r : *repos)
                registries.push_back({{"name", r.name}, {"url", r.url},
                                      {"default", r.name == cfg->defaultIndex}});
        nlohmann::json project = nlohmann::json::array();
        if (auto root = mcpp::project::find_manifest_root(std::filesystem::current_path()))
            for (auto& [name, spec] : mcpp::pm::effective_indices(*root)) {
                nlohmann::json e{{"name", name}};
                if (spec.is_local()) e["path"] = spec.path.generic_string();
                else {
                    e["url"] = spec.url;
                    if (spec.is_builtin()) e["pin"] = true;
                    if (!spec.tag.empty()) e["tag"] = spec.tag;
                    if (!spec.rev.empty()) e["rev"] = spec.rev;
                }
                project.push_back(std::move(e));
            }
        mcpp::wire::Envelope env{.kind = "mcpp.index",
                                 .effects = {mcpp::wire::Effect::InitMcppHome,
                                             mcpp::wire::Effect::ReadProject}};
        env.data = {{"registries", std::move(registries)}, {"indices", std::move(project)}};
        mcpp::wire::emit(env);
        return 0;
    }
    if (repos->empty()) {
        for (auto& r : cfg->indexRepos) {
            bool isDefault = (r.name == cfg->defaultIndex);
            std::println("  {:<15}  {}{}",
                         r.name, r.url, isDefault ? "  (default)" : "");
        }
    } else {
        for (auto& r : *repos)
            std::println("  {:<15}  {}{}", r.name, r.url, r.name == cfg->defaultIndex ? "  (default)" : "");
    }

    // Show project-level custom indices from mcpp.toml [indices].
    auto root = mcpp::project::find_manifest_root(std::filesystem::current_path());
    if (root) {
        // The effective `[indices]`: a member's own, `[workspace.indices]`, and
        // a workspace root's own read by position (#690; SPEC-004 §9.12, §9.13).
        // One function with the index router, so the list names what
        // resolution searches.
        const auto indices = mcpp::pm::effective_indices(*root);
        if (!indices.empty()) {
            std::println("");
            std::println("Project indices (mcpp.toml):");
            for (auto& [name, spec] : indices) {
                if (spec.is_local()) {
                    std::println("  {:<15}  {}  (local path)", name, spec.path.string());
                } else {
                    std::string suffix;
                    if (spec.is_builtin()) suffix = "  (pin)";
                    else if (!spec.tag.empty()) suffix = std::format("  (tag: {})", spec.tag);
                    else if (!spec.rev.empty()) suffix = std::format("  (rev: {})", spec.rev.substr(0, 8));
                    std::println("  {:<15}  {}{}", name, spec.url, suffix);
                }
            }
        }
    }
    return 0;
}

// `mcpp index add <name> <url>`.
export int index_add(const std::string& name, const std::string& url) {
    auto cfg = mcpp::config::load_or_init(/*quiet=*/false, mcpp::fetcher::make_bootstrap_progress_callback());
    if (!cfg) { mcpp::ui::error(cfg.error().message); return 4; }
    mcpp::fetcher::Fetcher f(*cfg);
    auto r = f.add_repo(name, url);
    if (!r) { mcpp::ui::error(r.error().message); return 1; }
    mcpp::ui::status("Added", std::format("registry `{}` -> {}", name, url));
    return 0;
}

// `mcpp index remove <name>`.
export int index_remove(const std::string& name) {
    auto cfg = mcpp::config::load_or_init(/*quiet=*/false, mcpp::fetcher::make_bootstrap_progress_callback());
    if (!cfg) { mcpp::ui::error(cfg.error().message); return 4; }
    mcpp::fetcher::Fetcher f(*cfg);
    auto r = f.remove_repo(name);
    if (!r) { mcpp::ui::error(r.error().message); return 1; }
    mcpp::ui::status("Removed", std::format("registry `{}`", name));
    return 0;
}

// What the refreshed index packages anew of what is installed (design
// 2026-10-17 D6): said here, where the index changed, and not by the next
// build, which keeps every usable payload.
export void report_newer_packagings(const mcpp::provider::Provider& p) {
    const auto stale = mcpp::provider::not_current(p);
    if (stale.empty()) return;
    mcpp::ui::status("Note", "the index has newer packagings of installed payloads:");
    for (const auto& st : stale) mcpp::ui::line(std::format("           {}", mcpp::provider::describe_currency(st)));
    mcpp::ui::line("           builds keep the installed ones; `mcpp toolchain install <toolchain>` takes the new one");
}

// `mcpp index update [name]` — empty filterName updates everything.
//
// NOTE on `name`: it only filters the PROJECT-level custom indices below. The
// global repos are always synced wholesale because `xlings update` has no
// per-index mode to call. Still tracked as a follow-up — the fix is upstream,
// in xlings.
//
// #540: the CLI now says this too. It used to promise "If given, update only
// this index", so the only place the limitation was written down was this
// comment, which nobody typing the command can read. A limitation recorded
// where only its implementers look is indistinguishable, from outside, from a
// feature that is broken.
export int index_update(const std::string& filterName) {
    auto cfg = mcpp::config::load_or_init(/*quiet=*/false, mcpp::fetcher::make_bootstrap_progress_callback());
    if (!cfg) { mcpp::ui::error(cfg.error().message); return 4; }

    // Explicit command: offline must refuse audibly rather than no-op. Left to
    // this layer because update_index() itself is a silent skip by design (it
    // is called from paths where proceeding locally is the right answer).
    if (mcpp::effects::offline_mode()) {
        mcpp::ui::error(std::format("offline mode is on — cannot update the package index ({})",
                                    mcpp::effects::offline_remedy()));
        return 1;
    }

    // Update global index repos.
    mcpp::ui::status("Updating", "all index repos");
    auto xlEnv = mcpp::config::make_xlings_env(*cfg);
    int rc = mcpp::provider::open(xlEnv)->update_index();
    if (rc != 0) { mcpp::ui::error("index update failed"); return 1; }
    report_newer_packagings(*mcpp::provider::open(xlEnv));

    // Also update project-level custom indices if present.
    auto root = mcpp::project::find_manifest_root(std::filesystem::current_path());
    if (root) {
        // The effective manifest: a member inherits the workspace's
        // `[indices]` (#690, W4).
        std::optional<mcpp::manifest::Manifest> m;
        if (auto effective = mcpp::project::load_effective_manifest(*root))
            m = std::move(effective->manifest);
        if (m && !m->indices.empty()) {
            if (auto twice = mcpp::config::index_location_named_twice(*root, m->indices); !twice.empty()) {
                mcpp::ui::error(twice);
                return 1;
            }
            // filterName: optional single-index filter (parameter).
            for (auto& [idxName, spec] : m->indices) {
                if (!filterName.empty() && idxName != filterName) continue;
                if (spec.is_local()) {
                    mcpp::ui::status("Skipped", std::format("index `{}` is a local path", idxName));
                    continue;
                }
                if (spec.is_builtin()) continue;
                // Re-sync the project-level clone via xlings.
                mcpp::config::ensure_project_index_dir(*cfg, *root, m->indices);
                auto projEnv = mcpp::config::make_project_xlings_env(*cfg, *root);
                int prc = mcpp::provider::open(projEnv)->update_index();
                if (prc != 0) {
                    mcpp::ui::error(std::format("project index `{}` update failed", idxName));
                } else {
                    mcpp::ui::status("Updated", std::format("project index `{}`", idxName));
                }
                break;  // ensure_project_index_dir handles all custom indices at once
            }
        }
    }

    mcpp::ui::status("Updated", "index refresh complete");
    return 0;
}

// `mcpp index status` — read-only, offline snapshot of the local indexes.
// Never touches the network: reports presence/freshness/age and, when an
// index is missing or stale, points at the explicit `mcpp index update`.
export int index_status() {
    auto cfg = mcpp::config::load_or_init(/*quiet=*/false, mcpp::fetcher::make_bootstrap_progress_callback());
    if (!cfg) { mcpp::ui::error(cfg.error().message); return 4; }
    auto xlEnv = mcpp::config::make_xlings_env(*cfg);

    auto fmt_age = [](std::int64_t s) -> std::string {
        if (s < 0)      return "unknown";
        if (s < 90)     return std::format("{}s ago", s);
        if (s < 5400)   return std::format("{}m ago", s / 60);
        if (s < 172800) return std::format("{}h ago", s / 3600);
        return std::format("{}d ago", s / 86400);
    };
    auto show = [&](const char* label, const mcpp::provider::IndexStatus& st) {
        std::string state = !st.present ? "missing"
                          :  st.fresh   ? "fresh"
                          :              "stale";
        // The revision is the index's CONTENT identity (see index_revision):
        // it is what actually tells you whether two machines — or a CI cache
        // and a laptop — hold the same index, which the age never could.
        std::println("  {:<10} {:<8} {:<12} {:<12} {}",
                     label, state, fmt_age(st.ageSeconds),
                     st.rev.value_or("-"), st.dir.string());
    };

    auto official = mcpp::provider::open(xlEnv)->official_index_status(cfg->searchTtlSeconds);
    auto deflt    = mcpp::provider::open(xlEnv)->default_index_status(cfg->searchTtlSeconds);

    std::println("");
    std::println("  {:<10} {:<8} {:<12} {:<12} {}",
                 "index", "state", "refreshed", "revision", "path");
    show("xim", official);
    show("mcpplibs", deflt);
    std::println("");

    bool anyMissing = !official.present || !deflt.present;
    if (anyMissing) {
        mcpp::ui::status("Hint", "an index is missing — run `mcpp index update` to fetch it");
    } else {
        std::println("  Up to date locally. Refresh on demand with `mcpp index update`.");
    }
    return 0;
}

// `mcpp index pin <name> [<rev>]` — empty rev falls back to mcpp.lock.
export int index_pin(const std::string& name, std::string rev) {
    auto root = mcpp::project::find_manifest_root(std::filesystem::current_path());
    if (!root) {
        mcpp::ui::error(mcpp::project::no_project_message());
        return 2;
    }

    // If no rev supplied, try to get it from the lockfile.
    if (rev.empty()) {
        auto lockPath = *root / "mcpp.lock";
        auto lockRes = mcpp::lockfile::load(lockPath);
        if (lockRes) {
            for (auto& idx : lockRes->indices) {
                if (idx.name == name) { rev = idx.rev; break; }
            }
        }
    }
    if (rev.empty()) {
        mcpp::ui::error(std::format(
            "no revision found for index `{}`. Run `mcpp index update` first, or supply a rev.",
            name));
        return 1;
    }

    // Read mcpp.toml as text and insert/update rev field in [indices.<name>].
    auto tomlPath = *root / "mcpp.toml";
    std::ifstream is(tomlPath);
    if (!is) { mcpp::ui::error(std::format("cannot read '{}'", tomlPath.string())); return 1; }
    std::stringstream ss; ss << is.rdbuf();
    std::string text = ss.str();
    is.close();

    // Strategy: find the [indices] section, then find/create the key.
    // For short form `name = "url"`, replace with long form.
    // For long form `[indices.<name>]` or inline `name = { ... }`, insert/update rev.
    // Use a simple approach: find `[indices]` section, then search for the key name.
    auto indicesPos = text.find("[indices]");
    if (indicesPos == std::string::npos) {
        mcpp::ui::error(std::format("no [indices] section in mcpp.toml for `{}`", name));
        return 1;
    }

    auto bodyStart = text.find('\n', indicesPos);
    if (bodyStart == std::string::npos) bodyStart = text.size();
    else bodyStart += 1;
    auto nextSec = text.find("\n[", bodyStart);
    // Avoid matching [indices.*] sub-tables — look for a line starting with [
    // that is NOT [indices.
    auto bodyEnd = std::string::npos;
    {
        auto pos = bodyStart;
        while (pos < text.size()) {
            auto nl = text.find("\n[", pos);
            if (nl == std::string::npos) break;
            auto secName = text.substr(nl + 2, 20);
            if (!secName.starts_with("indices.") && !secName.starts_with("indices]")) {
                bodyEnd = nl;
                break;
            }
            pos = nl + 2;
        }
    }
    if (bodyEnd == std::string::npos) bodyEnd = text.size();
    auto body = std::string_view(text).substr(bodyStart, bodyEnd - bodyStart);

    // Find the key line: `name = ...` within the indices body.
    auto keyPos = body.find(name);
    if (keyPos == std::string::npos) {
        mcpp::ui::error(std::format("index `{}` not found in [indices] section", name));
        return 1;
    }
    auto absKeyPos = bodyStart + keyPos;

    // Find the line containing this key.
    auto lineEnd = text.find('\n', absKeyPos);
    if (lineEnd == std::string::npos) lineEnd = text.size();
    auto lineContent = text.substr(absKeyPos, lineEnd - absKeyPos);

    // Check if it's inline table form: `name = { ... }`
    auto braceOpen = lineContent.find('{');
    if (braceOpen != std::string::npos) {
        // Inline table. Find the closing brace and insert/update rev.
        auto braceClose = lineContent.find('}', braceOpen);
        if (braceClose == std::string::npos) {
            mcpp::ui::error(std::format(
                "the inline table of index `{}` does not close on its line in mcpp.toml; "
                "`mcpp index pin` edits an entry written on one line", name));
            return 1;
        }
        auto tableContent = lineContent.substr(braceOpen + 1, braceClose - braceOpen - 1);
        auto revPos = tableContent.find("rev");
        if (revPos != std::string::npos) {
            // Replace existing rev value. Find the value start and end.
            auto eqPos = tableContent.find('=', revPos);
            auto valStart = tableContent.find('"', eqPos);
            auto valEnd = tableContent.find('"', valStart + 1);
            if (valStart != std::string::npos && valEnd != std::string::npos) {
                // Replace in the original text.
                auto absValStart = absKeyPos + braceOpen + 1 + valStart + 1;
                auto absValEnd = absKeyPos + braceOpen + 1 + valEnd;
                text.replace(absValStart, absValEnd - absValStart, rev);
            }
        } else {
            // Insert rev field before closing brace.
            auto absClose = absKeyPos + braceClose;
            std::string insert = std::format(", rev = \"{}\"", rev);
            text.insert(absClose, insert);
        }
    } else if (lineContent.find('"') != std::string::npos) {
        // Short form: `name = "url"` — convert to long form with rev.
        auto qStart = lineContent.find('"');
        auto qEnd = lineContent.find('"', qStart + 1);
        if (qStart != std::string::npos && qEnd != std::string::npos) {
            auto url = lineContent.substr(qStart + 1, qEnd - qStart - 1);
            std::string replacement = std::format("{} = {{ url = \"{}\", rev = \"{}\" }}",
                                                  name, url, rev);
            text.replace(absKeyPos, lineEnd - absKeyPos, replacement);
        }
    } else {
        mcpp::ui::error(std::format("cannot parse index `{}` entry in mcpp.toml", name));
        return 1;
    }

    std::ofstream os(tomlPath);
    if (!os) { mcpp::ui::error(std::format("cannot write '{}'", tomlPath.string())); return 1; }
    os << text;

    mcpp::ui::status("Pinned", std::format("index `{}` to rev {}", name, rev.substr(0, 12)));
    return 0;
}

// `mcpp index unpin <name>`.
export int index_unpin(const std::string& name) {
    auto root = mcpp::project::find_manifest_root(std::filesystem::current_path());
    if (!root) {
        mcpp::ui::error(mcpp::project::no_project_message());
        return 2;
    }

    auto tomlPath = *root / "mcpp.toml";
    std::ifstream is(tomlPath);
    if (!is) { mcpp::ui::error(std::format("cannot read '{}'", tomlPath.string())); return 1; }
    std::stringstream ss; ss << is.rdbuf();
    std::string text = ss.str();
    is.close();

    auto indicesPos = text.find("[indices]");
    if (indicesPos == std::string::npos) {
        mcpp::ui::error(std::format("no [indices] section in mcpp.toml for `{}`", name));
        return 1;
    }

    auto bodyStart = text.find('\n', indicesPos);
    if (bodyStart == std::string::npos) bodyStart = text.size();
    else bodyStart += 1;
    auto bodyEnd = std::string::npos;
    {
        auto pos = bodyStart;
        while (pos < text.size()) {
            auto nl = text.find("\n[", pos);
            if (nl == std::string::npos) break;
            auto secName = text.substr(nl + 2, 20);
            if (!secName.starts_with("indices.") && !secName.starts_with("indices]")) {
                bodyEnd = nl;
                break;
            }
            pos = nl + 2;
        }
    }
    if (bodyEnd == std::string::npos) bodyEnd = text.size();
    auto body = std::string_view(text).substr(bodyStart, bodyEnd - bodyStart);

    auto keyPos = body.find(name);
    if (keyPos == std::string::npos) {
        mcpp::ui::error(std::format("index `{}` not found in [indices] section", name));
        return 1;
    }
    auto absKeyPos = bodyStart + keyPos;

    auto lineEnd = text.find('\n', absKeyPos);
    if (lineEnd == std::string::npos) lineEnd = text.size();
    auto lineContent = text.substr(absKeyPos, lineEnd - absKeyPos);

    auto braceOpen = lineContent.find('{');
    if (braceOpen != std::string::npos) {
        auto braceClose = lineContent.find('}', braceOpen);
        if (braceClose == std::string::npos) {
            mcpp::ui::error(std::format(
                "the inline table of index `{}` does not close on its line in mcpp.toml; "
                "`mcpp index unpin` edits an entry written on one line", name));
            return 1;
        }
        auto tableContent = lineContent.substr(braceOpen + 1, braceClose - braceOpen - 1);
        auto revPos = tableContent.find("rev");
        if (revPos == std::string::npos) {
            mcpp::ui::info("Info", std::format("index `{}` has no rev to unpin", name));
            return 0;
        }
        // Remove `, rev = "..."` or `rev = "...", ` from the inline table.
        // Find the full `rev = "..."` span (including surrounding comma + spaces).
        auto absTableStart = absKeyPos + braceOpen + 1;
        auto absRevPos = absTableStart + revPos;

        // Find the extent: key = "value"
        auto eqPos = text.find('=', absRevPos);
        auto valStart = text.find('"', eqPos);
        auto valEnd = text.find('"', valStart + 1);
        if (valStart == std::string::npos || valEnd == std::string::npos) {
            mcpp::ui::error("cannot parse rev field in mcpp.toml");
            return 1;
        }
        auto fieldEnd = valEnd + 1;

        // Determine removal range including comma/spaces.
        auto removeStart = absRevPos;
        auto removeEnd = fieldEnd;
        // Check for leading ", " (comma before rev).
        if (removeStart >= 2 && text.substr(removeStart - 2, 2) == ", ") {
            removeStart -= 2;
        } else if (removeEnd < text.size() && text[removeEnd] == ',') {
            removeEnd += 1;
            if (removeEnd < text.size() && text[removeEnd] == ' ') removeEnd += 1;
        }
        // Also eat leading whitespace before "rev".
        while (removeStart > absTableStart && text[removeStart - 1] == ' ') removeStart--;

        text.erase(removeStart, removeEnd - removeStart);
    } else {
        mcpp::ui::info("Info", std::format(
            "index `{}` is in short form (no rev to unpin)", name));
        return 0;
    }

    std::ofstream os(tomlPath);
    if (!os) { mcpp::ui::error(std::format("cannot write '{}'", tomlPath.string())); return 1; }
    os << text;

    mcpp::ui::status("Unpinned", std::format("index `{}` (rev removed)", name));
    return 0;
}

} // namespace mcpp::pm
