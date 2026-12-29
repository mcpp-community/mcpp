// mcpp.pm.index_management — registry/index operations: search, list, add,
// remove, update, pin, unpin.
// Bodies moved verbatim from the CLI layer. Zero behavior change.

export module mcpp.pm.index_management;

import std;
import mcpp.config;
import mcpp.fetcher;
import mcpp.manifest;
import mcpp.toolchain.platform;
import mcpp.provider;
import nlohmann.json;
import mcpp.wire;   // `--format json` (design 2026-10-26 §5.6)

namespace mcpp::pm {

// THE TWO KINDS OF PACKAGE (design 2026-12-06 §4.5.1). An mcpp package (a
// library, a plugin, a platform) is written as its manifest key,
// `namespace.name`, and goes to `[dependencies]`; a provider's package (a tool,
// a runtime, a sysroot, a toolchain) is written as its `[xlings.workspace]`
// key, `index:name`, and goes to the project environment. The kind is the
// descriptor's (mcpp#992: it states an `mcpp` field, or sits outside the
// provider's official index), never the spelling's: a provider has several
// indices, and a name's shape says nothing about which is which.
export enum class PackageKind { Library, Tool };

export struct NamedPackage {
    PackageKind kind = PackageKind::Library;
    std::string identity;   // `mcpplibs.cmdline`, `xim:fx`: what search prints and add takes
    std::string ns;         // the hit's first half: a namespace or an index
    std::string name;
};

export NamedPackage name_hit(const Fetcher::SearchHit& hit, const Fetcher::HitDescription& d);

// The package an index holds under `key` (`namespace:name`, `index:name`), with its descriptor:
// what `mcpp info` and `mcpp add` read a spelling's kind from. nullopt: no index holds it, or the
// search could not be made (its error has been reported).
export struct FoundPackage {
    Fetcher::SearchHit      hit;
    Fetcher::HitDescription d;
    NamedPackage            named;
};
export std::optional<FoundPackage> find_package(Fetcher& f, std::string_view key);

// Text from an index or a payload, written to a terminal: every byte below a
// space but the tab and the line feed, and DEL, is dropped, so a descriptor
// cannot move the cursor or retitle the window (design 2026-12-06 principle 8).
export std::string printable(std::string_view text);

// The index a query reads (design 2026-12-06 §4.10): refreshed when older than
// its time to live; when it could not be (offline, unreachable), the answer is
// the local one, and the line before it says how old that is.
//
// Returns false when the home holds no index to answer from; the query then
// ends with `no_local_index()`.
export bool refresh_for_query(const mcpp::config::GlobalConfig& cfg);
// A query with no index in the home (design 2026-12-06 §4.10): exit 5 offline,
// where fetching it is the refused effect, else 1 (the network failed).
export int no_local_index();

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
export int search_packages(const std::string& keyword, bool allVersions, bool json = false);

// `mcpp index list` — global registries + project [indices].
// `--format json`: the `mcpp.index` envelope -- `registries` (name, url,
// default) and the project's effective `indices` (name, and a path or a url
// with its pin, tag or revision).
export int index_list(bool json = false);

// `mcpp index add <name> <url>`.
export int index_add(const std::string& name, const std::string& url);

// `mcpp index remove <name>`.
export int index_remove(const std::string& name);

// What the refreshed index packages anew of what is installed (design
// 2026-10-17 D6): said here, where the index changed, and not by the next
// build, which keeps every usable payload.
export void report_newer_packagings(const mcpp::provider::Provider& p);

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
export int index_update(const std::string& filterName);

// `mcpp index status` — read-only, offline snapshot of the local indexes.
// Never touches the network: reports presence/freshness/age and, when an
// index is missing or stale, points at the explicit `mcpp index update`.
export int index_status();

// `mcpp index pin <name> [<rev>]` — empty rev falls back to mcpp.lock.
export int index_pin(const std::string& name, std::string rev);

// `mcpp index unpin <name>`.
export int index_unpin(const std::string& name);

} // namespace mcpp::pm

module :private;

import mcpp.fetcher.progress;
import mcpp.effects;
import mcpp.build.refusal;   // offline-download-required: a query whose index the home lacks
import mcpp.project;
import mcpp.pm.index_copy;
import mcpp.pm.index_spec;
import mcpp.pm.index_route;
import mcpp.pm.dependency_selector;   // `mcpp info`: the package named, as `mcpp add` reads it
import mcpp.pm.package_manifest;    // a package's features (mcpp#992)
import mcpp.ui;
import mcpp.provider.select;
import mcpp.diag;   // the closing `tip:` line

namespace mcpp::pm {

NamedPackage name_hit(const Fetcher::SearchHit& hit, const Fetcher::HitDescription& d) {
    NamedPackage out;
    const auto colon = hit.name.find(':');
    out.ns = colon == std::string::npos ? std::string{} : hit.name.substr(0, colon);
    out.name = colon == std::string::npos ? hit.name : hit.name.substr(colon + 1);
    // A hit whose descriptor no index root holds is the provider's listing alone.
    out.kind = !d.descriptor.empty() && d.mcppPackage ? PackageKind::Library : PackageKind::Tool;
    out.identity = out.ns.empty() ? out.name
                 : out.ns + (out.kind == PackageKind::Library ? "." : ":") + out.name;
    return out;
}

std::optional<FoundPackage> find_package(Fetcher& f, std::string_view key) {
    const auto colon = key.find(':');
    const auto shortName = colon == std::string_view::npos ? key : key.substr(colon + 1);
    auto hits = f.search(shortName);
    if (!hits) {
        mcpp::ui::error(hits.error().message);
        return std::nullopt;
    }
    const auto hit = std::ranges::find_if(*hits, [&](auto const& h) { return h.name == key; });
    if (hit == hits->end()) return std::nullopt;
    FoundPackage out{*hit, f.describe_hits(std::span(&*hit, 1)).front(), {}};
    out.named = name_hit(out.hit, out.d);
    return out;
}

std::string printable(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const unsigned char c : text)
        if (c >= 0x20 ? c != 0x7f : (c == '\t' || c == '\n')) out += static_cast<char>(c);
    return out;
}

// How long ago, in the largest unit that is at least one.
std::string ago(std::int64_t seconds) {
    const auto unit = [](std::int64_t n, std::string_view one) {
        return std::format("{} {}{} ago", n, one, n == 1 ? "" : "s");
    };
    if (seconds < 60) return "just now";
    if (seconds < 3600) return unit(seconds / 60, "minute");
    if (seconds < 86400) return unit(seconds / 3600, "hour");
    return unit(seconds / 86400, "day");
}

bool refresh_for_query(const mcpp::config::GlobalConfig& cfg) {
    auto xlEnv = mcpp::config::make_xlings_env(cfg);
    const auto provider = mcpp::provider::open(xlEnv);
    if (provider->index_fresh(cfg.searchTtlSeconds)) return true;
    if (!mcpp::effects::offline_mode()) {
        mcpp::ui::status("Updating", "package index (auto-refresh)");
        provider->ensure_index_fresh(cfg.searchTtlSeconds, /*quiet=*/true);
        if (provider->index_fresh(cfg.searchTtlSeconds)) return true;
    }
    const auto status = provider->default_index_status(cfg.searchTtlSeconds);
    if (!status.present) return false;
    if (status.age)
        mcpp::diag::note("index", std::format("the local indices, refreshed {}", ago(status.ageSeconds())));
    return true;
}

int no_local_index() {
    if (mcpp::effects::offline_mode()) {
        mcpp::build::refusal::record(mcpp::build::refusal::Code::OfflineDownloadRequired);
        mcpp::ui::error("this home holds no package index, and the run uses no network\n"
                        "  help: run the command once without --offline, which fetches the index");
        return 5;
    }
    mcpp::ui::error("this home holds no package index, and it could not be fetched\n"
                    "  help: check the network, then `mcpp index update`");
    return 1;
}

int search_packages(const std::string& keyword, bool allVersions, bool json) {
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
    if (!refresh_for_query(*cfg)) return no_local_index();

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
            const auto named = name_hit(h, d);
            nlohmann::json e{
                {"id", h.name},
                {"identity", named.identity},
                {"kind", named.kind == PackageKind::Library ? "package" : "tool"},
                {"namespace", ns},
                {"name", name},
                {"description", h.description},
                {"versions", d.versions},
                {"licenses", d.catalog.licenses},
                {"repo", d.catalog.repo},
                // A tool's descriptor is in the index its spelling names (`xim:fx`).
                {"index", named.kind == PackageKind::Tool ? ns : h.source},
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
        std::println("No package matches {}", keyword);
        std::println("help: mcpp index update refreshes the indices");
        return 0;
    }
    // ONE LINE A PACKAGE, IN TWO SECTIONS (design 2026-12-06 §4.5.2): what a
    // reader decides which package to read `info` of by is the name to copy,
    // the newest version and the sentence; the libraries come first, so a
    // reader looking for one stops at the second heading.
    struct Row {
        NamedPackage named;
        std::vector<std::string> versions;
        std::string description;
        int rank = 3;
    };
    const auto lower = [](std::string_view t) {
        std::string out(t);
        for (auto& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return out;
    };
    const auto word = lower(keyword);
    const auto described = f.describe_hits(*hits);
    std::vector<Row> rows;
    for (std::size_t i = 0; i < hits->size(); ++i) {
        Row r{name_hit((*hits)[i], described[i]), described[i].versions,
              printable((*hits)[i].description)};
        const auto name = lower(r.named.name), identity = lower(r.named.identity);
        // By relevance: the name is the keyword, begins with it, holds it, or
        // only the description does.
        r.rank = name == word || identity == word ? 0
               : name.starts_with(word) || identity.starts_with(word) ? 1
               : identity.find(word) != std::string::npos ? 2 : 3;
        rows.push_back(std::move(r));
    }
    // The official namespace (or index) first within a rank, then by name.
    const auto official = [](const NamedPackage& n) {
        return n.ns == (n.kind == PackageKind::Library ? std::string(mcpp::manifest::kDefaultNamespace) : "xim");
    };
    std::ranges::stable_sort(rows, [&](const Row& a, const Row& b) {
        if (a.named.kind != b.named.kind) return a.named.kind == PackageKind::Library;
        if (a.rank != b.rank) return a.rank < b.rank;
        if (official(a.named) != official(b.named)) return official(a.named);
        return a.named.identity < b.named.identity;
    });
    std::size_t nameWidth = 0, versionWidth = 0;
    for (auto const& r : rows) {
        nameWidth = std::max(nameWidth, r.named.identity.size());
        versionWidth = std::max(versionWidth, r.versions.empty() ? std::size_t{1} : r.versions.front().size());
    }
    // A terminal shows each line whole or cut at its edge with `...`; a pipe
    // and an agent read the whole line.
    const auto columns = mcpp::ui::result_columns();
    std::size_t libraries = 0, tools = 0;
    for (auto const& r : rows) ++(r.named.kind == PackageKind::Library ? libraries : tools);
    std::optional<PackageKind> section;
    for (auto const& r : rows) {
        if (section != r.named.kind) {
            const bool lib = r.named.kind == PackageKind::Library;
            mcpp::ui::report_heading(std::format("{} ({}):", lib ? "Libraries" : "Tools and runtimes", lib ? libraries : tools),
                                     /*first=*/!section);
            section = r.named.kind;
        }
        const std::string version = r.versions.empty() ? std::string("-") : r.versions.front();
        const std::size_t column = 2 + nameWidth + 3 + versionWidth + 3;
        std::string description = r.description;
        if (columns > column + 4 && column + description.size() > columns)
            description = description.substr(0, columns - column - 3) + "...";
        std::println("  {}{}   {}{}   {}", mcpp::ui::styled(mcpp::ui::Role::Literal, r.named.identity),
                     std::string(nameWidth - r.named.identity.size(), ' '), version,
                     std::string(versionWidth - version.size(), ' '), description);
        if (allVersions && r.versions.size() > 1)
            std::println("{}{}", std::string(2 + nameWidth + 3, ' '),
                         mcpp::manifest::join_versions_desc(r.versions, r.versions.size()));
    }
    // Where to go next, as the last line and in one short sentence (design 2026-12-06 §4.4): the
    // table `add` writes to is the line `add` prints, and the kinds are the sections above.
    mcpp::diag::closing("search", "mcpp info <name> shows a package; mcpp add <name> adds it");
    return 0;
}

int index_list(bool json) {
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

int index_add(const std::string& name, const std::string& url) {
    auto cfg = mcpp::config::load_or_init(/*quiet=*/false, mcpp::fetcher::make_bootstrap_progress_callback());
    if (!cfg) { mcpp::ui::error(cfg.error().message); return 4; }
    mcpp::fetcher::Fetcher f(*cfg);
    auto r = f.add_repo(name, url);
    if (!r) { mcpp::ui::error(r.error().message); return 1; }
    mcpp::ui::status("Added", std::format("registry `{}` -> {}", name, url));
    return 0;
}

int index_remove(const std::string& name) {
    auto cfg = mcpp::config::load_or_init(/*quiet=*/false, mcpp::fetcher::make_bootstrap_progress_callback());
    if (!cfg) { mcpp::ui::error(cfg.error().message); return 4; }
    mcpp::fetcher::Fetcher f(*cfg);
    auto r = f.remove_repo(name);
    if (!r) { mcpp::ui::error(r.error().message); return 1; }
    mcpp::ui::status("Removed", std::format("registry `{}`", name));
    return 0;
}

void report_newer_packagings(const mcpp::provider::Provider& p) {
    const auto stale = mcpp::provider::not_current(p);
    if (stale.empty()) return;
    mcpp::ui::status("Note", "the index has newer packagings of installed payloads:");
    for (const auto& st : stale) mcpp::ui::line(std::format("           {}", mcpp::provider::describe_currency(st)));
    mcpp::ui::line("           builds keep the installed ones; `mcpp toolchain install <toolchain>` takes the new one");
}

// The project's own indices. A git index is mcpp's checkout (mcpp.pm.index_copy); an artifact is the
// provider's, which fetches all of the project's at once.
int update_project_indices(const mcpp::config::GlobalConfig& cfg, const std::filesystem::path& root,
                           const std::map<std::string, IndexSpec>& indices, std::string_view filterName) {
    int failed = 0;
    std::vector<std::string> artifacts;
    for (auto const& [name, spec] : indices) {
        if (spec.is_builtin() || (!filterName.empty() && name != filterName)) continue;
        if (spec.is_local()) {
            mcpp::ui::status("Skipped", std::format("index `{}` is a local path", name));
            continue;
        }
        if (!index_copy::applies(spec)) {
            artifacts.push_back(name);
            continue;
        }
        const auto made = index_copy::fetch(root, spec);
        if (made)
            mcpp::ui::status("Updated", std::format("project index `{}` ({}, {})", name,
                                                    index_copy::reference(spec), made->commit.substr(0, 12)));
        else
            mcpp::ui::error(std::format("project index `{}`: {}", name, made.error()));
        failed |= !made;
    }
    mcpp::config::ensure_project_index_dir(cfg, root, indices);
    if (artifacts.empty()) return failed;
    const auto env = mcpp::config::make_project_xlings_env(cfg, root);
    const auto fetched = mcpp::provider::open(env)->update_index();
    for (auto const& name : artifacts) {
        if (fetched) mcpp::ui::status("Updated", std::format("project index `{}`", name));
        else         mcpp::ui::error(std::format("project index `{}` was not refreshed: {}", name, fetched.error()));
    }
    return failed | !fetched;
}

int index_update(const std::string& filterName) {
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
    if (const auto refreshed = mcpp::provider::open(xlEnv)->update_index(); !refreshed) {
        mcpp::ui::error(std::format("package index not refreshed: {}", refreshed.error()));
        return 1;
    }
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
            if (const int failed = update_project_indices(*cfg, *root, m->indices, filterName); failed != 0) return failed;
        }
    }

    mcpp::ui::status("Updated", "index refresh complete");
    return 0;
}

int index_status() {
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
                     label, state, fmt_age(st.ageSeconds()),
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

int index_pin(const std::string& name, std::string rev) {
    auto root = mcpp::project::find_manifest_root(std::filesystem::current_path());
    if (!root) {
        mcpp::ui::error(mcpp::project::no_project_message());
        return 2;
    }

    // No rev given: the commit the project's copy of the index is at.
    if (rev.empty())
        if (auto effective = mcpp::project::load_effective_manifest(*root))
            if (const auto it = effective->manifest.indices.find(name); it != effective->manifest.indices.end())
                rev = index_copy::inspect(*root, it->second).commit;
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

int index_unpin(const std::string& name) {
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

