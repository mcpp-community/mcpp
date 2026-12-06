// mcpp.pm.package_info — one package of the indices, read in depth: `mcpp info <package>` (its
// card) and `mcpp info <package> --agent-skill-doc` (the sheet its author wrote), and the fetch of
// one package both share with `mcpp new --template <package>` (design 2026-12-06 §4.5.3, §4.6).
//
// A CARD IS GRADED BY WHERE EACH ROW LIVES. The descriptor answers the name, the versions, the
// systems, the license, the repository and the index; the manifest answers the kind, the
// features and the dependencies; the payload's files answer the modules, the templates and the
// sheet. An inline descriptor carries its manifest, a pointer descriptor names one inside the
// payload. By default nothing is fetched: what this home holds is answered, what it does not is
// named with the line that adds it (`--fetch`), and a payload already here gives the whole card.
// A provider's package has no manifest mcpp reads, so its card is the descriptor's rows alone and
// nothing is fetched for it.
export module mcpp.pm.package_info;

import std;
import mcpp.fetcher;
import nlohmann.json;

export namespace mcpp::pm {

// THE FETCH OF ONE PACKAGE: the payload of `version` placed in the home through the provider,
// with the same installation and lock a build takes, and nothing else -- no dependency of it, no
// build. An mcpp package's dependencies are in its manifest, which the provider does not read, so
// asking the provider for the package installs that package alone. Returns the version's
// directory.
std::expected<std::filesystem::path, std::string>
fetch_payload(Fetcher& fetcher, std::string_view lua, std::string_view ns, std::string_view shortName,
              std::string_view version);

struct InfoOptions {
    bool json  = false;
    bool fetch = false;
};
int package_info(const std::string& spelling, const InfoOptions& options);

// `mcpp info <package> --agent-skill-doc [--lines <n|all>]`: the package's sheet. `lines` is the
// reader's override of the manifest's line count.
int package_sheet(const std::string& spelling, std::optional<std::string> lines);

} // namespace mcpp::pm

module :private;

import mcpp.libs.path_identity;   // the sheet is read when its object is inside the package
import mcpp.config;
import mcpp.fetcher.progress;
import mcpp.lockfile;
import mcpp.manifest;
import mcpp.effects;
import mcpp.project;
import mcpp.pm.dep_spec;
import mcpp.pm.dependency_selector;
import mcpp.pm.descriptor;
import mcpp.pm.index_management;   // the kinds of package, the query's index refresh
import mcpp.pm.package_manifest;
import mcpp.modgraph.scanner;       // the files a package's `sources` select
import mcpp.modgraph.glob;
import mcpp.scaffold;               // a package's templates
import mcpp.toolchain.platform;
import mcpp.ui;
import mcpp.diag;
import mcpp.wire;

namespace mcpp::pm {

namespace {

namespace fs = std::filesystem;

std::string join(const std::vector<std::string>& v, std::string_view sep = ", ") {
    std::string out;
    for (auto const& s : v) out += (out.empty() ? "" : std::string(sep)) + s;
    return out;
}

// A package of the indices, found by the spelling a reader writes: `namespace.name`,
// `namespace:name` (the spelling earlier releases printed), or `index:name` for a provider's
// package, each with an optional `@version`.
struct Located {
    Fetcher::SearchHit      hit;
    Fetcher::HitDescription d;
    NamedPackage            named;
    std::string             wanted;
};

std::expected<Located, int> locate(Fetcher& f, const std::string& spelling) {
    const auto at = spelling.find('@');
    const auto name = spelling.substr(0, at);
    Located out;
    out.wanted = at == std::string::npos ? std::string{} : spelling.substr(at + 1);
    std::string key, shortName;
    if (const auto colon = name.find(':'); colon != std::string::npos) {
        if (colon == 0 || colon + 1 == name.size() || name.find(':', colon + 1) != std::string::npos) {
            mcpp::ui::error(std::format("'{}' is not a package's name; write namespace.name or index:name", name));
            return std::unexpected(2);
        }
        key = name;
        shortName = name.substr(colon + 1);
    } else {
        auto selector = parse_package_selector(name);
        if (!selector) {
            mcpp::ui::error(selector.error().message);
            return std::unexpected(2);
        }
        const auto c = normalize_package_selector(*selector);
        key = c.namespace_ + ":" + c.shortName;
        shortName = c.shortName;
    }
    auto found = find_package(f, key);
    if (!found) {
        mcpp::ui::error(std::format("no index holds {}\n  help: `mcpp search {}` lists the packages whose name holds it",
                                    name, shortName));
        return std::unexpected(1);
    }
    out.hit = std::move(found->hit);
    out.d = std::move(found->d);
    out.named = std::move(found->named);
    if (!out.wanted.empty() && std::ranges::find(out.d.versions, out.wanted) == out.d.versions.end()) {
        mcpp::ui::error(std::format("{} publishes no version {}; it has {}", out.named.identity, out.wanted,
                                    mcpp::manifest::join_versions_desc(out.d.versions, out.d.versions.size())));
        return std::unexpected(1);
    }
    return out;
}

// What the project in the working directory states and locks of a package.
struct InProject {
    std::string table, stated, locked;
};

InProject in_project(const NamedPackage& p) {
    InProject out;
    const auto root = mcpp::project::find_manifest_root(fs::current_path());
    if (!root) return out;
    if (auto m = mcpp::manifest::load(*root / "mcpp.toml")) {
        if (p.kind == PackageKind::Tool) {
            if (auto it = m->xlings.workspace.find(p.name); it != m->xlings.workspace.end()) {
                out.table = "xlings.workspace";
                // `[<index>:]<version>`: the version alone is what the card says.
                out.stated = it->second.substr(it->second.find(':') + 1);
                if (out.stated.empty()) out.stated = "any version";
            }
            return out;
        }
        for (auto [t, deps] : {std::pair{"dependencies", &m->dependencies},
                               std::pair{"dev-dependencies", &m->devDependencies},
                               std::pair{"build-dependencies", &m->buildDependencies}}) {
            auto dep = std::ranges::find_if(*deps, [&](auto const& kv) {
                return kv.second.namespace_ == p.ns && kv.second.shortName == p.name;
            });
            if (dep == deps->end()) continue;
            out.stated = dep->second.version.empty() ? std::string("a path or git source") : dep->second.version;
            out.table = t;
            break;
        }
    }
    if (auto lock = mcpp::lockfile::load(*root / "mcpp.lock"))
        for (auto const& l : lock->packages)
            if (l.namespace_ == p.ns && l.name == p.name) out.locked = l.version;
    return out;
}

// THE VERSION A CARD AND A SHEET ARE OF (design 2026-12-06 §4.5.3 item 5): the one the command
// line names, else the one the project's mcpp.lock holds, else the newest -- so a reader in a
// project reads of the version it uses.
std::string selected_version(const Located& p, const InProject& here) {
    if (!p.wanted.empty()) return p.wanted;
    if (!here.locked.empty() && std::ranges::contains(p.d.versions, here.locked)) return here.locked;
    return p.d.versions.empty() ? std::string{} : p.d.versions.front();
}

// The version's directory when this home holds its payload.
std::optional<fs::path> held(const Fetcher& f, const Located& p, const std::string& version) {
    if (version.empty()) return std::nullopt;
    auto dir = f.install_path(p.named.ns, p.named.name, version);
    if (!dir) return std::nullopt;
    if (!descriptor_payload_present(p.d.descriptor, *dir, p.named.name, version,
                                    mcpp::toolchain::platform::HostPlatform::current()))
        return std::nullopt;
    return dir;
}

// The newest version other than `except` whose payload this home holds.
std::optional<std::pair<std::string, fs::path>> other_held(const Fetcher& f, const Located& p,
                                                           const std::string& except) {
    for (auto const& v : p.d.versions)
        if (v != except)
            if (auto dir = held(f, p, v)) return std::pair{v, *dir};
    return std::nullopt;
}

// A package's sheet as this home has it.
struct Sheet {
    std::string state;          // present, absent, not-fetched
    std::string path;           // relative to the package's root
    fs::path    file;           // resolved
    bool        stated = false; // the manifest names it
    std::optional<std::size_t> lines;   // the manifest's count; unset: whole (stated) or 100
    std::string description;    // the front matter's
    std::size_t total = 0;      // lines of its body
    std::string body;           // without the front matter, printable
    bool        cut = false;    // larger than the size read
};

constexpr std::size_t kInferredLines = 100;
constexpr std::uintmax_t kSheetBytes = 256 * 1024;

// The package's root for the payload's files: the manifest's directory (pointer), or the version
// directory with the archive's one wrap layer (inline).
fs::path files_root(const fs::path& root, bool inlineForm) {
    if (!inlineForm) return root;
    std::error_code ec;
    std::vector<fs::path> dirs;
    for (auto const& e : fs::directory_iterator(root, ec))
        if (e.is_directory(ec) && !e.path().filename().string().starts_with('.')
            && e.path().filename() != "mcpp_generated")
            dirs.push_back(e.path());
    return dirs.size() == 1 ? dirs.front() : root;
}

// UTF-8 checked: an invalid sequence becomes U+FFFD.
std::string valid_utf8(std::string_view in) {
    std::string out;
    out.reserve(in.size());
    for (std::size_t i = 0; i < in.size();) {
        const auto c = static_cast<unsigned char>(in[i]);
        const std::size_t n = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xe ? 3 : (c >> 3) == 0x1e ? 4 : 0;
        bool ok = n != 0 && i + n <= in.size();
        for (std::size_t k = 1; ok && k < n; ++k) ok = (static_cast<unsigned char>(in[i + k]) >> 6) == 0x2;
        if (!ok) {
            out += "\xEF\xBF\xBD";
            ++i;
            continue;
        }
        out.append(in.substr(i, n));
        i += n;
    }
    return out;
}

// The sheet a manifest states, or the README it infers, at `root`. A path that leads out of the
// package once its links are resolved, or names no regular file, is not read: a link in a payload
// does not bring a file from elsewhere into an agent's context.
Sheet read_sheet(const fs::path& root, const mcpp::manifest::Manifest& m) {
    Sheet s;
    s.stated = !m.package.agentSkillDoc.empty();
    s.lines = m.package.agentSkillDocLines;
    std::error_code ec;
    if (s.stated) {
        s.path = m.package.agentSkillDoc;
        s.file = root / mcpp::modgraph::native_path_from_generic(s.path);
    } else {
        // README.md, the name compared without case; of several, README.md, else the first by name.
        std::vector<fs::path> readmes;
        for (auto const& e : fs::directory_iterator(root, ec)) {
            auto n = e.path().filename().string();
            std::ranges::transform(n, n.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (n == "readme.md" && e.is_regular_file(ec)) readmes.push_back(e.path());
        }
        std::ranges::sort(readmes, [](const fs::path& a, const fs::path& b) {
            if ((a.filename() == "README.md") != (b.filename() == "README.md")) return a.filename() == "README.md";
            return a.filename() < b.filename();
        });
        if (readmes.empty()) {
            s.state = "absent";
            return s;
        }
        s.file = readmes.front();
        s.path = s.file.filename().generic_string();
    }
    // The objects the root and the file name, links resolved: the file is read when it is inside.
    const auto realRoot = mcpp::libs::path_identity::identity(root);
    const auto resolved = mcpp::libs::path_identity::identity(s.file);
    const auto rel = realRoot && resolved ? resolved->lexically_relative(*realRoot) : fs::path{};
    if (rel.empty() || *rel.begin() == ".." || !fs::is_regular_file(*resolved, ec)) {
        s.state = "absent";
        return s;
    }
    const auto& real = *resolved;
    std::ifstream in(real, std::ios::binary);
    std::string bytes(static_cast<std::size_t>(std::min<std::uintmax_t>(fs::file_size(real, ec), kSheetBytes)), '\0');
    in.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    bytes.resize(static_cast<std::size_t>(in.gcount()));
    s.cut = fs::file_size(real, ec) > kSheetBytes;
    if (bytes.starts_with("\xEF\xBB\xBF")) bytes.erase(0, 3);
    std::string text;
    for (std::size_t i = 0; i < bytes.size(); ++i)
        if (bytes[i] != '\r' || (i + 1 < bytes.size() && bytes[i + 1] != '\n')) text += bytes[i] == '\r' ? '\n' : bytes[i];
    text = printable(valid_utf8(text));
    // Agent Skills' front matter: its description is the card's, its body the sheet.
    if (text.starts_with("---\n")) {
        if (const auto end = text.find("\n---\n", 4); end != std::string::npos) {
            const auto front = std::string_view(text).substr(4, end - 4);
            for (std::size_t i = 0; i < front.size();) {
                const auto eol = std::min(front.find('\n', i), front.size());
                const auto line = front.substr(i, eol - i);
                if (line.starts_with("description:")) {
                    auto v = line.substr(12);
                    while (!v.empty() && v.front() == ' ') v.remove_prefix(1);
                    s.description = std::string(v);
                }
                i = eol + 1;
            }
            text.erase(0, end + 5);
            text.erase(0, std::min(text.find_first_not_of('\n'), text.size()));
        }
    }
    s.total = static_cast<std::size_t>(std::ranges::count(text, '\n')) + (!text.empty() && text.back() != '\n');
    s.body = std::move(text);
    s.state = "present";
    return s;
}

// What a package's manifest and files answer, read from the version this home holds.
struct Contents {
    std::string state = "not-fetched";   // read, not-fetched, unreadable
    std::string from;                    // index (inline) or payload
    std::string version;
    std::string error;
    bool        inlineForm = false;
    bool        files = false;           // the payload's files were read
    std::string kind;
    std::vector<std::pair<std::string, std::string>> modules;   // name, feature
    std::vector<mcpp::manifest::FeatureInfo> features;
    // A dependency: its key, and its version (or `path`, `git`); a build dependency: its key and
    // whether its build program's library reaches the consumer's (`reexport`).
    std::vector<std::pair<std::string, std::string>> dependencies;
    std::vector<std::pair<std::string, bool>> buildDependencies;
    std::vector<std::string> templates;
    Sheet sheet;
    fs::path root;
};

// `export module <name>;` of a module interface, partitions aside.
std::string module_of(const fs::path& file) {
    static const std::regex declared{R"(^\s*export\s+module\s+([A-Za-z_][\w.]*)\s*;)"};
    std::ifstream in(file);
    for (std::string line; std::getline(in, line);) {
        std::smatch m;
        if (std::regex_search(line, m, declared)) return m[1].str();
    }
    return {};
}

std::string requirement_of(const mcpp::manifest::DependencySpec& d) {
    return !d.version.empty() ? d.version : !d.path.empty() ? std::string("path") : std::string("git");
}

Contents read_contents(const Located& p, const std::string& version, const std::optional<fs::path>& dir) {
    Contents c;
    c.inlineForm = descriptor_is_inline(p.d.descriptor);
    c.from = c.inlineForm ? "index" : "payload";
    if (!c.inlineForm && !dir) return c;
    const auto host = mcpp::toolchain::platform::HostPlatform::current();
    auto m = installed_manifest(p.d.descriptor, dir.value_or(fs::path{}), p.named.name, version, host);
    if (!m) {
        c.state = "unreadable";
        c.error = m.error().format("the manifest");
        return c;
    }
    c.state = "read";
    c.version = version;
    const auto& mf = m->manifest;
    bool lib = false, bin = false;
    for (auto const& t : mf.targets) {
        lib = lib || t.kind == mcpp::manifest::Target::Library || t.kind == mcpp::manifest::Target::SharedLibrary;
        bin = bin || t.kind == mcpp::manifest::Target::Binary || t.kind == mcpp::manifest::Target::Application;
    }
    c.kind = lib && bin ? "library and program" : bin ? "program" : "library";
    c.features = mcpp::manifest::feature_catalog(mf);
    for (auto const& [k, d] : mf.dependencies) c.dependencies.emplace_back(k, requirement_of(d));
    for (auto const& [k, d] : mf.buildDependencies) c.buildDependencies.emplace_back(k, d.reexport);
    if (!dir) return c;
    // The payload's files: the modules its sources declare, its templates, its sheet.
    c.files = true;
    c.root = files_root(m->root, c.inlineForm);
    std::set<std::string> seen;
    for (auto const& file : mcpp::modgraph::select_sources(m->root, mf.modules.sources, false))
        if (auto name = module_of(file); !name.empty() && seen.insert(name).second) c.modules.emplace_back(name, "");
    for (auto const& [feature, globs] : mf.buildConfig.featureSources)
        for (auto const& file : mcpp::modgraph::select_sources(m->root, globs, false))
            if (auto name = module_of(file); !name.empty() && seen.insert(name).second)
                c.modules.emplace_back(name, feature);
    if (auto t = mcpp::scaffold::list_templates(m->root))
        for (auto const& e : *t) c.templates.push_back(e.name);
    c.sheet = read_sheet(c.root, mf);
    return c;
}

// The rows `--fetch` would add, by where they live.
std::string unread_rows(const Contents& c) {
    if (c.state == "read" && c.files) return {};
    if (c.state == "read") return "its modules and sheet";
    return "its kind, features, dependencies, modules and sheet";
}

} // namespace

std::expected<fs::path, std::string>
fetch_payload(Fetcher& fetcher, std::string_view lua, std::string_view ns, std::string_view shortName,
              std::string_view version) {
    if (auto installed = fetcher.install_path(ns, shortName, version)) return *installed;
    const auto fq = ns.empty() ? std::string(shortName) : std::format("{}.{}", ns, shortName);
    // The wire address is the descriptor's own `<namespace>:<literal name>` (SPEC-001 §6).
    auto wireAddr = mcpp::manifest::xpkg_wire_address(lua, ns, shortName);
    mcpp::ui::info("Downloading", std::format("{} v{}", fq, version));
    mcpp::fetcher::InstallProgressHandler progress;
    std::vector<std::string> targets{std::format("{}@{}", wireAddr.target, version)};
    auto r = fetcher.install(targets, &progress);
    if (!r) return std::unexpected(std::format("fetch '{}@{}': {}", fq, version, r.error().message));
    if (r->exitCode != 0) return std::unexpected(std::format("fetch '{}@{}' failed (exit {})", fq, version, r->exitCode));
    auto installed = fetcher.install_path(ns, shortName, version);
    if (!installed) return std::unexpected(std::format("package '{}@{}' install path missing after fetch", fq, version));
    return *installed;
}

int package_info(const std::string& spelling, const InfoOptions& o) {
    auto cfg = mcpp::config::load_or_init(/*quiet=*/false, mcpp::fetcher::make_bootstrap_progress_callback());
    if (!cfg) { mcpp::ui::error(cfg.error().message); return 4; }
    if (!refresh_for_query(*cfg)) return no_local_index();
    mcpp::fetcher::Fetcher f(*cfg);
    auto found = locate(f, spelling);
    if (!found) return found.error();
    const auto& p = *found;
    const bool tool = p.named.kind == PackageKind::Tool;
    // The index a tool's descriptor is in is its spelling's prefix (`xim:fx`); a
    // search hit names the default index for every package.
    const std::string index = tool ? p.named.identity.substr(0, p.named.identity.find(':')) : p.hit.source;
    const auto here = in_project(p.named);
    const auto version = selected_version(p, here);
    const auto host = mcpp::toolchain::platform::HostPlatform::current();
    std::vector<std::string> systems;
    for (auto const& platform : mcpp::toolchain::platform::xpkg_platforms) {
        const auto platformKey = mcpp::toolchain::platform::TargetPlatform::for_lint_of(platform);
        if (std::ranges::contains(mcpp::manifest::list_xpkg_versions(p.d.descriptor, platformKey), version))
            systems.emplace_back(platform);
    }

    // The manifest and the files: of the selected version, fetched when asked; else of the newest
    // version this home holds, said as such.
    bool fetched = false;
    Contents c;
    std::string heldVersion;
    if (tool && o.fetch) {
        mcpp::diag::note("info", std::format("{} is a provider's package: its payload holds no file mcpp reads, and "
                                             "nothing is fetched", p.named.identity));
    } else if (!tool) {
        auto dir = held(f, p, version);
        if (!dir && o.fetch && !version.empty()) {
            if (mcpp::effects::offline_mode() || mcpp::effects::effect_denied("write-global-cache")) {
                const auto effect = mcpp::effects::offline_mode() ? "network" : "write-global-cache";
                mcpp::effects::note_effect_refused(effect, std::format("fetch {}@{}", p.named.identity, version));
                mcpp::ui::error(std::format("--fetch downloads {} {}, and this run denies {}\n  help: {}",
                                            p.named.identity, version, effect, mcpp::effects::offline_remedy()));
                return 5;
            }
            auto got = fetch_payload(f, p.d.descriptor, p.named.ns, p.named.name, version);
            if (!got) { mcpp::ui::error(got.error()); return 1; }
            fetched = true;
            dir = held(f, p, version);
        }
        if (dir) {
            c = read_contents(p, version, dir);
        } else if (auto other = other_held(f, p, version)) {
            heldVersion = other->first;
            c = read_contents(p, other->first, other->second);
        } else {
            c = read_contents(p, version, std::nullopt);
        }
    }

    const std::string add = version.empty() ? std::string{} : std::format("mcpp add {}@{}", p.named.identity, version);
    const std::string usage = std::format("mcpp info {} --agent-skill-doc", p.named.identity);
    if (o.json) {
        std::vector<mcpp::wire::Effect> effects{mcpp::wire::Effect::InitMcppHome};
        if (fetched) effects.insert(effects.end(), {mcpp::wire::Effect::Network, mcpp::wire::Effect::WriteGlobalCache});
        mcpp::wire::Envelope env{.kind = "mcpp.info", .effects = effects};
        nlohmann::json modules = nlohmann::json::array();
        for (auto const& [name, feature] : c.modules)
            modules.push_back(feature.empty() ? nlohmann::json{{"name", name}}
                                              : nlohmann::json{{"name", name}, {"feature", feature}});
        nlohmann::json dependencies = nlohmann::json::array(), buildDependencies = nlohmann::json::array();
        for (auto const& [name, requirement] : c.dependencies)
            dependencies.push_back({{"name", name}, {"requirement", requirement}});
        for (auto const& [name, reexport] : c.buildDependencies)
            buildDependencies.push_back({{"name", name}, {"reexport", reexport}});
        nlohmann::json sheet = nullptr;
        if (!tool)
            sheet = {{"state", c.files ? c.sheet.state : std::string("not-fetched")},
                     {"path", c.sheet.path}, {"lines", c.sheet.total}, {"stated", c.sheet.stated},
                     {"description", c.sheet.description}};
        // The features of 2026.12.4.1's envelope, answered from the same reading.
        FeatureAnswer features{.version = c.version.empty() ? version : c.version,
                               .state = c.state == "read" ? "declared" : c.state == "unreadable" ? "unreadable" : "not-installed",
                               .from = c.from, .list = c.features, .error = c.error};
        env.data = {{"id", p.named.identity}, {"identity", p.named.identity},
                    {"kind", tool ? "tool" : "package"}, {"namespace", p.named.ns}, {"name", p.named.name},
                    {"description", printable(p.hit.description)}, {"index", index},
                    {"versions", p.d.versions}, {"version", version}, {"systems", systems},
                    {"licenses", p.d.catalog.licenses}, {"repo", p.d.catalog.repo}, {"mcppPackage", !tool},
                    {"features", tool ? nlohmann::json(nullptr) : feature_answer_json(features)},
                    {"manifest", tool ? nlohmann::json(nullptr)
                                      : nlohmann::json{{"state", c.state}, {"from", c.from},
                                                       {"version", c.version.empty() ? nlohmann::json(nullptr) : nlohmann::json(c.version)}}},
                    {"modules", modules}, {"dependencies", dependencies},
                    {"buildDependencies", buildDependencies}, {"templates", c.templates},
                    {"agentSkillDoc", sheet},
                    {"stated", here.stated.empty() ? nlohmann::json(nullptr) : nlohmann::json{{"table", here.table}, {"version", here.stated}}},
                    {"locked", here.locked.empty() ? nlohmann::json(nullptr) : nlohmann::json(here.locked)},
                    {"add", add}};
        mcpp::wire::emit(env);
        return 0;
    }

    using mcpp::ui::Role;
    using mcpp::ui::styled;
    constexpr std::size_t kKey = 15;
    // A terminal shows a row whole or cut at its edge with `...`, as `search` does; a pipe and an
    // agent read it whole. A value that carries its style is short and is not cut.
    const auto columns = mcpp::ui::result_columns();
    const auto fitted = [&](std::string_view value, std::string_view aside) -> std::string {
        const std::size_t used = 2 + kKey + (aside.empty() ? 0 : 3 + mcpp::ui::display_width(aside));
        if (columns == 0 || value.find('\x1b') != std::string_view::npos || columns < used + 8
            || used + mcpp::ui::display_width(value) <= columns)
            return std::string(value);
        return std::string(value.substr(0, columns - used - 3)) + "...";
    };
    const auto row = [&](std::string_view key, std::string_view value, std::string_view aside = {}) {
        std::println("  {}{}{}{}", styled(Role::Field, key), std::string(kKey - std::min(kKey - 1, key.size()), ' '),
                     fitted(value, aside), aside.empty() ? std::string{} : "   " + styled(Role::Aside, aside));
    };
    const auto more = [&](std::string_view value, std::string_view aside = {}) {
        std::println("  {}{}{}", std::string(kKey, ' '), fitted(value, aside),
                     aside.empty() ? std::string{} : "   " + styled(Role::Aside, aside));
    };
    const auto list = [&](std::string_view key, const std::vector<std::string>& values) {
        if (values.empty()) { row(key, "none"); return; }
        row(key, values.front());
        for (std::size_t i = 1; i < values.size(); ++i) more(values[i]);
    };

    mcpp::ui::result_block();
    std::println("{} {}   {}", styled(Role::Literal, p.named.identity), version, join(p.d.catalog.licenses));
    if (!p.hit.description.empty()) std::println("{}", printable(p.hit.description));
    std::println("");
    row("versions", p.d.versions.empty() ? std::string("none published")
                    : std::format("{} ({})", mcpp::manifest::join_versions_desc(p.d.versions, mcpp::manifest::kVersionsShown),
                                  p.d.versions.size()));
    row("systems", systems.empty() ? std::string("none") : join(systems));
    if (!p.d.catalog.repo.empty()) row("repository", p.d.catalog.repo);
    row("index", index);
    if (tool) {
        row("kind", "tool or runtime", "(the project environment, [xlings.workspace])");
    } else if (c.state != "not-fetched") {
        std::println("");
        if (!heldVersion.empty())
            std::println("  {}", styled(Role::Aside, std::format("from {}, the version this home holds ({}: --fetch)",
                                                                 heldVersion, version)));
        if (c.state == "unreadable") {
            row("manifest", "unreadable", c.error);
        } else {
            row("kind", c.kind);
            if (c.files) {
                if (c.modules.empty()) row("modules", "none");
                for (std::size_t i = 0; i < c.modules.size(); ++i) {
                    const auto aside = c.modules[i].second.empty() ? std::string{}
                                     : std::format("(feature {})", c.modules[i].second);
                    if (i == 0) row("modules", c.modules[i].first, aside);
                    else more(c.modules[i].first, aside);
                }
            }
            if (c.features.empty()) row("features", "none");
            for (std::size_t i = 0; i < c.features.size(); ++i) {
                const auto& ft = c.features[i];
                const auto text = ft.isDefault ? ft.name + " (default)" : ft.name;
                if (i == 0) row("features", text, printable(ft.description));
                else more(text, printable(ft.description));
            }
            std::vector<std::string> lines;
            for (auto const& [name, requirement] : c.dependencies) lines.push_back(std::format("{} {}", name, requirement));
            list("dependencies", lines);
            lines.clear();
            for (auto const& [name, reexport] : c.buildDependencies)
                lines.push_back(reexport ? std::format("{} (re-exported)", name) : name);
            list("build deps", lines);
            if (c.files) {
                list("templates", c.templates);
                if (c.sheet.state == "present") {
                    const auto shown = c.sheet.lines ? *c.sheet.lines : c.sheet.stated ? c.sheet.total : kInferredLines;
                    row("skill doc", std::format("{}, {} lines{}", c.sheet.path, c.sheet.total,
                                                 c.sheet.description.empty() ? std::string{} : ": " + c.sheet.description),
                        shown < c.sheet.total ? std::format("(the first {} printed)", shown) : std::string{});
                } else {
                    row("skill doc", "none");
                }
            }
        }
    }
    if (!here.table.empty()) {
        std::println("");
        row("this project", std::format("[{}] {}", here.table, here.stated),
            here.locked.empty() ? std::string{} : std::format("locked {}", here.locked));
    }
    std::println("");
    if (!add.empty() && here.table.empty()) row("add", styled(Role::Literal, add));
    if (!tool) row("usage", styled(Role::Literal, usage));
    // What `--fetch` adds, when something is unread and no other version stands in.
    if (!tool && heldVersion.empty())
        if (const auto rows = unread_rows(c); !rows.empty())
            mcpp::diag::closing("info", std::format("mcpp info {} --fetch adds {}", p.named.identity, rows));
    return 0;
}

int package_sheet(const std::string& spelling, std::optional<std::string> lines) {
    std::optional<std::size_t> wanted;
    bool all = false;
    if (lines) {
        std::size_t n = 0;
        const auto [end, ec] = std::from_chars(lines->data(), lines->data() + lines->size(), n);
        if (*lines == "all") all = true;
        else if (ec == std::errc{} && end == lines->data() + lines->size() && n > 0) wanted = n;
        else {
            mcpp::ui::error(std::format("--lines takes a number above 0 or `all`, not `{}`", *lines));
            return 2;
        }
    }
    auto cfg = mcpp::config::load_or_init(/*quiet=*/false, mcpp::fetcher::make_bootstrap_progress_callback());
    if (!cfg) { mcpp::ui::error(cfg.error().message); return 4; }
    if (!refresh_for_query(*cfg)) return no_local_index();
    mcpp::fetcher::Fetcher f(*cfg);
    auto found = locate(f, spelling);
    if (!found) return found.error();
    const auto& p = *found;
    if (p.named.kind == PackageKind::Tool) {
        mcpp::ui::error(std::format("{} is a provider's package, which carries no sheet for mcpp{}", p.named.identity,
                                    p.d.catalog.repo.empty() ? std::string{} : "\n  help: its documentation: " + p.d.catalog.repo));
        return 1;
    }
    const auto version = selected_version(p, in_project(p.named));
    // THE WHOLE ANSWER IS IN THE PAYLOAD (design 2026-12-06 principle 7): fetched when the home
    // does not hold it; offline, the version the home holds stands in, said as such.
    std::string note;
    auto dir = held(f, p, version);
    std::string from = version;
    if (!dir) {
        if (mcpp::effects::offline_mode() || mcpp::effects::effect_denied("write-global-cache")) {
            if (auto other = other_held(f, p, version)) {
                from = other->first;
                dir = other->second;
                note = std::format(" (the version this home holds; {} was not fetched: offline)", version);
            } else {
                const auto effect = mcpp::effects::offline_mode() ? "network" : "write-global-cache";
                mcpp::effects::note_effect_refused(effect, std::format("fetch {}@{}", p.named.identity, version));
                mcpp::ui::error(std::format("this home holds no version of {}, and this run denies {}\n  help: {}",
                                            p.named.identity, effect, mcpp::effects::offline_remedy()));
                return 5;
            }
        } else {
            auto got = fetch_payload(f, p.d.descriptor, p.named.ns, p.named.name, version);
            if (!got) { mcpp::ui::error(got.error()); return 1; }
            dir = held(f, p, version);
            if (!dir) { mcpp::ui::error(std::format("{} {}: the payload is incomplete after the fetch", p.named.identity, version)); return 1; }
        }
    }
    const auto c = read_contents(p, from, dir);
    if (c.state == "unreadable") { mcpp::ui::error(c.error); return 1; }
    if (c.sheet.state != "present") {
        mcpp::ui::error(std::format("{} {} has no sheet: its manifest states no agent_skill_doc and it has no README.md{}",
                                    p.named.identity, from,
                                    p.d.catalog.repo.empty() ? std::string{} : "\n  help: its documentation: " + p.d.catalog.repo));
        return 1;
    }
    const auto& s = c.sheet;
    const std::size_t limit = all ? s.total : wanted ? *wanted : s.lines ? *s.lines : s.stated ? s.total : kInferredLines;
    const std::size_t shown = std::min(limit, s.total);
    std::string body;
    std::size_t n = 0, at = 0;
    for (; n < shown && at < s.body.size(); ++n) {
        const auto eol = s.body.find('\n', at);
        at = eol == std::string::npos ? s.body.size() : eol + 1;
    }
    body = s.body.substr(0, at);
    if (!body.empty() && body.back() != '\n') body += '\n';
    const auto rest = shown < s.total ? std::format(" (all: --lines all)") : std::string{};
    auto text = std::format("---\npackage: {} {}{}\nfile: {} (written by the package's author, not by mcpp)\nlines: 1-{} of {}{}\n"
                            "root: {}\n{}---\n{}",
                            p.named.identity, from, note, s.path, shown, s.total, rest, c.root.generic_string(),
                            s.cut ? std::format("size: the first {} KiB were read\n", kSheetBytes / 1024) : std::string{}, body);
    if (shown < s.total)
        text += std::format("... {} more lines: mcpp info {} --agent-skill-doc --lines all\n", s.total - shown, p.named.identity);
    mcpp::ui::document(text);
    return 0;
}

} // namespace mcpp::pm
