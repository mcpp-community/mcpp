// mcpp.provider.xlings.provider — xlings as mcpp's package provider: the
// port's Layout and Provider over the adapter's commands and layout
// (mcpp.provider.xlings, mcpp.provider.xlings.subos_info).

export module mcpp.provider.xlings.provider;

import std;
import mcpp.provider;
import mcpp.provider.xlings;
import mcpp.provider.xlings.subos_info;
import mcpp.compat.legacy_dirs;
import nlohmann.json;
import mcpp.diag;
import mcpp.libs.json_fields;
import mcpplibs.os.fs;

export namespace mcpp::provider::xlings {

class XlingsLayout final : public mcpp::provider::Layout {
public:
    std::filesystem::path store_of(const std::filesystem::path& path) const override {
        return paths::xpkgs_from_compiler(path).value_or(std::filesystem::path{});
    }
    std::filesystem::path beside(const std::filesystem::path& path, std::string_view name,
                                 std::string_view requiredRel) const override {
        return paths::find_sibling_package(path, name, requiredRel).value_or(std::filesystem::path{});
    }
    std::filesystem::path beside_tool(const std::filesystem::path& path, std::string_view name) const override {
        return paths::find_sibling_tool(path, name).value_or(std::filesystem::path{});
    }
    std::filesystem::path beside_binary(const std::filesystem::path& path, std::string_view name,
                                        std::string_view binaryRel) const override {
        return paths::find_sibling_binary(path, name, binaryRel).value_or(std::filesystem::path{});
    }
    std::string declared_dependency(const std::filesystem::path& path, std::string_view name) const override {
        return paths::declared_dependency(path, name).value_or(std::string{});
    }
    std::filesystem::path environment_of(const std::filesystem::path& compiler) const override {
        return paths::subos_dir_of(compiler).value_or(std::filesystem::path{});
    }
    int revision_of(const std::filesystem::path& payloadDir) const override {
        return paths::installed_revision(payloadDir).value_or(-1);
    }
    bool install_failed(const std::filesystem::path& payloadDir) const override {
        return paths::install_failed(payloadDir);
    }
    std::filesystem::path home_store() const override {
        return paths::active_home_xpkgs().value_or(std::filesystem::path{});
    }
    std::filesystem::path in_home_store(std::string_view name, std::string_view requiredRel) const override {
        return paths::find_home_tool(name, requiredRel).value_or(std::filesystem::path{});
    }
    std::string source_release(std::string_view version) const override {
        return paths::source_release(version);
    }
    std::filesystem::path store_in(const std::filesystem::path& dataRoot) const override { return dataRoot / "xpkgs"; }
    std::string legacy_install_dir(const std::filesystem::path& store, std::string_view qualifiedName,
                                   std::string_view shortName,
                                   const std::vector<std::string>& prefixes) const override {
        return mcpp::compat::scan_legacy_install_dirs(store, qualifiedName, shortName, prefixes).value_or(std::string{});
    }
    std::filesystem::path store_of_home(const std::filesystem::path& home) const override {
        return home / "data" / "xpkgs";
    }
    std::filesystem::path home_of_store(const std::filesystem::path& store) const override {
        return store.parent_path().parent_path();
    }
    // xlings' store-roots specification: `<home>/data/roots/<owner>/`.
    std::filesystem::path roots_of(const std::filesystem::path& store, std::string_view owner) const override {
        return store.parent_path() / "roots" / std::string(owner);
    }
    // A home's environment as a payload's build bakes it into its compiler: `subos/default`, or
    // `subos/current`, the link a home keeps to its active environment (gcc 16.2.0 revision 1
    // was built in `/w/xh/subos/current`). Either names the building home's, not this one's.
    bool is_default_environment(std::string_view dir) const override {
        return dir.ends_with("subos/default") || dir.ends_with("subos/current");
    }
    bool is_store(const std::filesystem::path& dir) const override {
        return dir.filename() == "xpkgs" && dir.parent_path().filename() == "data";
    }
    std::filesystem::path tool_in(const std::filesystem::path& store, std::string_view name) const override {
        return store / std::format("xim-x-{}", name);
    }
    std::vector<mcpp::provider::StoreEntry> entries(const std::filesystem::path& store) const override {
        std::vector<mcpp::provider::StoreEntry> out;
        std::error_code ec;
        for (auto it = std::filesystem::directory_iterator(store, ec); !ec && it != std::filesystem::directory_iterator{};
             it.increment(ec)) {
            if (!it->is_directory(ec)) continue;
            const auto pkg = it->path().filename().string();
            const auto sep = pkg.find("-x-");
            if (sep == std::string::npos) continue;
            std::error_code vec;
            for (auto v = std::filesystem::directory_iterator(it->path(), vec); !vec && v != std::filesystem::directory_iterator{};
                 v.increment(vec)) {
                if (!v->is_directory(vec)) continue;
                const auto ver = v->path().filename().string();
                if (ver.empty() || ver.front() == '.') continue;
                out.push_back({pkg.substr(0, sep), pkg.substr(sep + 3), ver, v->path()});
            }
        }
        return out;
    }
    mcpp::provider::StoreEntry entry_of(const std::filesystem::path& path) const override {
        // <store>/<ns>-x-<name>/<version>/...: the chain of ancestors, leaf first.
        std::vector<std::filesystem::path> chain;
        for (auto p = path;; p = p.parent_path()) {
            chain.push_back(p);
            if (!p.has_parent_path() || p.parent_path() == p) break;
        }
        for (std::size_t i = 1; i < chain.size(); ++i) {
            if (chain[i].filename() != "xpkgs") continue;
            const auto pkg = chain[i - 1].filename().string();
            const auto sep = pkg.find("-x-");
            if (sep == std::string::npos) return {};
            mcpp::provider::StoreEntry e{pkg.substr(0, sep), pkg.substr(sep + 3), {}, {}};
            if (i >= 2) {
                e.version = chain[i - 2].filename().string();
                e.dir = chain[i - 2];
            }
            return e;
        }
        return {};
    }
    std::string kind_of(const std::filesystem::path& path) const override {
        const auto s = path.generic_string();
        if (s.find("registry/data/xpkgs") != std::string::npos) return "payload";
        if (s.find("registry/subos") != std::string::npos) return "environment";
        if (s.find("registry/data/") != std::string::npos) return "index";
        return {};
    }
    std::filesystem::path environment(const std::filesystem::path& home, std::string_view name) const override {
        return home / "subos" / std::string(name);
    }
    std::vector<std::filesystem::path> environments(const std::filesystem::path& home) const override {
        std::vector<std::filesystem::path> out;
        std::error_code ec;
        for (auto it = std::filesystem::directory_iterator(home / "subos", ec);
             !ec && it != std::filesystem::directory_iterator{}; it.increment(ec)) {
            // `current` names another environment of the same home.
            if (it->path().filename() == "current" || !it->is_directory(ec)) continue;
            out.push_back(it->path());
        }
        return out;
    }
    std::filesystem::path project_home(const std::filesystem::path& projectRoot) const override {
        return projectRoot / ".mcpp" / ".xlings";
    }
    // A project's own environment is `_` (xlings.toml XT-2, a project scope's `subos/_`).
    std::filesystem::path project_environment(const std::filesystem::path& projectRoot) const override {
        return project_home(projectRoot) / "subos" / "_";
    }
    std::filesystem::path description(const std::filesystem::path& environment) const override {
        return environment / ".xlings.json";
    }
    std::vector<std::filesystem::path> index_dirs(const std::filesystem::path& dataRoot) const override {
        std::vector<std::filesystem::path> out;
        std::error_code ec;
        for (auto it = std::filesystem::directory_iterator(dataRoot, ec); !ec && it != std::filesystem::directory_iterator{};
             it.increment(ec)) {
            if (!it->is_directory(ec)) continue;
            const auto n = it->path().filename().string();
            if (n == "xpkgs" || n == "runtimedir" || n == "stale" || n.starts_with(".")) continue;
            if (n == "xim-index-repos") {
                std::error_code rec;
                for (auto r = std::filesystem::directory_iterator(it->path(), rec);
                     !rec && r != std::filesystem::directory_iterator{}; r.increment(rec))
                    if (r->is_directory(rec)) out.push_back(r->path());
                continue;
            }
            out.push_back(it->path());
        }
        std::ranges::sort(out);
        return out;
    }
    bool index_data_present(const std::filesystem::path& data) const override {
        std::error_code ec;
        auto reposDir = data / "xim-index-repos";
        if (std::filesystem::exists(reposDir / "xim-indexrepos.json", ec)) return true;
        for (const auto& base : {reposDir, data}) {
            if (!std::filesystem::is_directory(base, ec)) continue;
            for (auto const& entry : std::filesystem::directory_iterator(base, ec))
                if (entry.is_directory(ec) && std::filesystem::exists(entry.path() / "pkgs", ec)) return true;
        }
        return false;
    }
    std::vector<std::filesystem::path> descriptor_candidates(const std::filesystem::path& data,
                                                             std::string_view name) const override {
        return paths::descriptor_candidates(data, name);
    }
    mcpp::provider::runtime_info::Info runtime_info(const std::filesystem::path& environment) const override {
        return subos::read(environment);
    }
    std::string index_revision(const std::filesystem::path& indexDir) const override {
        return xlings::index_revision(indexDir).value_or(std::string{});
    }
    std::vector<std::filesystem::path> index_roots_of(const std::filesystem::path& home) const override {
        return paths::index_roots_of(home);
    }
    std::vector<std::filesystem::path> stores_of(const std::filesystem::path& home) const override {
        return paths::stores_of(home);
    }
    std::vector<std::string> indices_of(const std::filesystem::path& home) const override {
        return paths::indices_of(home);
    }
    std::filesystem::path own_store(const std::filesystem::path& mcppHome) const override {
        // xlings takes a store only by the name `xpkgs` (a payload's path is
        // its identity, <store>/<ns>-x-<name>/<version>).
        return mcppHome / "xpkgs";
    }
    std::vector<mcpp::provider::Upstream> upstream_of(const std::filesystem::path& dir) const override {
        std::error_code ec;
        // An mcpp home: the provider home under it serves xim, its store the
        // namespaces of mcpp's indices -- never xim from a plain xlings home's
        // view of mcpp's packages (design §8.3).
        if (std::filesystem::is_regular_file(dir / "registry" / ".xlings.json", ec))
            return {{dir / "registry", {}, {"xim"}}, {dir / "registry", own_store(dir), {}}};
        if (std::filesystem::is_regular_file(dir / ".xlings.json", ec))
            return {{dir, {}, {"xim"}}};
        return {};
    }
    // A Luban system (xlings design 2026-10-21 §3.7): its os-release says
    // ID=luban and /usr/lib/xlings-abi is the runtime xlings bound; its root
    // record (/etc/xlings/usr) names its generation, <home>/subos/<name>/root/usr
    // -- /xlings for one installed on a machine, the path of the home that
    // made it for one made on a host.
    bool declared_system_root(const std::filesystem::path& root) const override {
        std::error_code ec;
        if (!std::filesystem::exists(root / "usr/lib/xlings-abi", ec)) return false;
        std::ifstream in(root / "etc/os-release");
        for (std::string line; std::getline(in, line);) {
            if (!line.starts_with("ID=")) continue;
            auto id = line.substr(3);
            if (id.size() >= 2 && (id.front() == '"' || id.front() == '\'')) id = id.substr(1, id.size() - 2);
            return id == "luban";
        }
        return false;
    }
    std::filesystem::path system_home(const std::filesystem::path& root) const override {
        if (!declared_system_root(root)) return {};
        std::ifstream in(root / "etc/xlings/usr");
        std::string line;
        if (!std::getline(in, line)) return {};
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        const std::filesystem::path usr = std::filesystem::path(line).lexically_normal();
        const auto rootDir = usr.parent_path(), instance = rootDir.parent_path(), subos = instance.parent_path();
        if (!usr.is_absolute() || usr.filename() != "usr" || rootDir.filename() != "root" || subos.filename() != "subos") return {};
        std::error_code ec;
        const auto home = subos.parent_path();
        return std::filesystem::is_directory(home, ec) ? home : std::filesystem::path{};
    }
    bool is_provider_index(std::string_view name) const override {
        // xlings' default index and the ones it adds beside it.
        return name == "xim" || name == "awesome" || name == "scode" || name == "d2x";
    }
};

class XlingsProvider final : public mcpp::provider::Provider {
public:
    explicit XlingsProvider(mcpp::provider::Location at) : env_(std::move(at)) {}
    const mcpp::provider::Location& location() const override { return env_; }

    std::filesystem::path payload(const mcpp::provider::PackageRef& ref) const override {
        return paths::xpkg_payload(env_, ref).value_or(std::filesystem::path{});
    }
    std::filesystem::path pinned(std::string_view tool, std::string_view version) const override {
        return paths::xim_tool(env_, tool, version);
    }
    std::filesystem::path versions(std::string_view tool) const override { return paths::xim_tool_root(env_, tool); }
    void remember(const mcpp::provider::DataEvent& installTargets) const override {
        paths::record_resolutions(env_, paths::parse_install_targets(installTargets.payloadJson));
    }

    std::filesystem::path store() const override { return paths::xpkgs_base(env_); }
    std::vector<std::filesystem::path> stores() const override { return paths::stores(env_); }
    std::vector<mcpp::provider::PayloadStatus> status(std::span<const mcpp::provider::PackageRef> refs) const override {
        std::vector<mcpp::provider::PayloadStatus> out;
        if (refs.empty()) return out;
        nlohmann::json args{{"targets", nlohmann::json::array()}};
        for (const auto& r : refs) args["targets"].push_back(mcpp::provider::to_string(r));
        auto r = xlings::call(env_, "payload_status", args.dump(), nullptr);
        if (!r || r->exitCode != 0) return out;
        for (const auto& d : r->dataEvents) {
            if (d.dataKind != "payload_status") continue;
            auto j = nlohmann::json::parse(d.payloadJson, nullptr, false);
            if (!j.is_object() || !j.contains("targets") || !j["targets"].is_array()) continue;
            for (const auto& t : j["targets"]) {
                mcpp::provider::PayloadStatus ps;
                ps.request = mcpp::libs::json_fields::text(t, "request");
                ps.ns = mcpp::libs::json_fields::text(t, "namespace");
                ps.name = mcpp::libs::json_fields::text(t, "name");
                ps.version = mcpp::libs::json_fields::text(t, "version");
                if (t.contains("revision") && t["revision"].is_number_integer()) ps.revision = t["revision"].get<int>();
                ps.dir = mcpp::libs::json_fields::text(t, "payload_dir");
                ps.origin = mcpp::libs::json_fields::text(t, "origin");
                if (t.contains("installed_revision") && t["installed_revision"].is_number_integer())
                    ps.installedRevision = t["installed_revision"].get<int>();
                ps.complete = t.value("complete", false);
                if (t.contains("floor") && t["floor"].is_number_integer()) ps.floor = t["floor"].get<int>();
                // COMPAT(internal:provider-protocol-1.10): an xlings before
                // 2026.10.17.1 reports no `usable` / `current`, and its
                // `complete` already required the recipe's revision -- so it
                // is both, read as 1.10 meant it. A vendored xlings that cannot
                // be updated (no newer source beside this mcpp) keeps the
                // behaviour it had.
                ps.usable = t.contains("usable") ? t.value("usable", false) : ps.complete;
                ps.current = t.contains("current") ? t.value("current", false) : ps.complete;
                ps.error = mcpp::libs::json_fields::text(t, "error");
                out.push_back(std::move(ps));
            }
        }
        if (out.size() != refs.size()) out.clear();
        return out;
    }
    std::vector<mcpp::provider::InstalledPackage> installed() const override {
        std::vector<mcpp::provider::InstalledPackage> out;
        auto r = xlings::capability_record(env_, "list_packages", nlohmann::json::object(), "installed_packages");
        if (!r || !r->contains("packages") || !(*r)["packages"].is_array()) {
            mcpp::diag::degraded("provider/registry",
                std::format("the packages of the registry could not be listed{}{}", r ? "" : ": ", r ? "" : r.error()),
                "`mcpp::xpkg_command` answers no words for them");
            return out;
        }
        for (const auto& row : (*r)["packages"]) {
            if (!row.is_object() || !row.contains("start") || !row["start"].is_object()) continue;
            mcpp::provider::InstalledPackage package{.dir = mcpp::libs::json_fields::text(row, "payload_dir")};
            for (const auto& item : row["start"].items())
                package.start.emplace(item.key(), mcpp::libs::json_fields::texts(row["start"], item.key()));
            out.push_back(std::move(package));
        }
        return out;
    }
    std::filesystem::path sysroot() const override { return paths::sysroot(env_); }
    std::filesystem::path bin_dir() const override { return paths::sandbox_bin(env_); }
    bool initialized() const override {
        std::error_code ec;
        return std::filesystem::exists(paths::sandbox_init_marker(env_), ec);
    }
    std::filesystem::path data_root() const override { return paths::index_data(env_); }
    std::filesystem::path config_file() const override {
        return (env_.projectDir.empty() ? env_.home : env_.projectDir) / ".xlings.json";
    }
    std::filesystem::path state_dir() const override { return xlings::state_dir(env_); }
    std::vector<std::string> repos() const override {
        std::vector<std::string> out;
        auto r = xlings::capability_record(env_, "list_repos", nlohmann::json::object(), "repo_list");
        if (!r || !r->contains("repos") || !(*r)["repos"].is_array()) return out;
        for (const auto& row : (*r)["repos"]) {
            if (!row.is_object()) continue;
            const auto name = row.value("name", std::string{}), url = row.value("url", std::string{});
            if (!name.empty()) out.push_back(url.empty() ? name : std::format("{} -> {}", name, url));
        }
        return out;
    }

    std::expected<mcpp::provider::CallResult, std::string>
    call(std::string_view operation, std::string_view argsJson, mcpp::provider::EventHandler* handler) const override {
        return xlings::call(env_, operation, argsJson, handler);
    }
    int install_with_progress(std::string_view target, const mcpp::provider::BootstrapProgressCallback& cb,
                              bool quiet) const override {
        return xlings::install_with_progress(env_, target, cb, quiet);
    }
    int install_direct(std::string_view target, bool quiet) const override {
        return xlings::install_direct(env_, target, quiet);
    }
    int download_to(std::span<const std::string> refs, const std::filesystem::path& dir) const override {
        return xlings::download_to(env_, refs, dir);
    }
    int install_from(const std::filesystem::path& dir, std::span<const std::string> refs) const override {
        return xlings::install_from(env_, dir, refs);
    }
    std::expected<StoreCollection, std::string> collect_store(bool dryRun) const override {
        return xlings::collect_store(env_, dryRun);
    }
    bool make_from_bundle(const std::filesystem::path& dir) const override {
        return xlings::make_registry(env_, dir);
    }
    std::string adopt_index_snapshot(std::string_view name, const std::filesystem::path& snapshot) const override {
        return xlings::adopt_index_snapshot(env_, name, snapshot);
    }
    std::string command_prefix() const override { return build_command_prefix(env_); }
    std::string operation_command(std::string_view operation, std::string_view argsJson) const override {
        return build_interface_command(env_, operation, argsJson);
    }

    void seed(std::span<const mcpp::provider::SeedRepo> repos, std::string_view mirror,
              const mcpp::provider::ProjectEnv& penv) const override {
        seed_xlings_json(env_, repos, mirror, penv);
    }
    void set_upstreams(std::span<const mcpp::provider::Upstream> upstreams) const override {
        xlings::set_upstreams(env_, upstreams);
    }
    std::vector<mcpp::provider::Duplicate> duplicates() const override { return xlings::duplicates(env_); }
    std::string link_to_upstream(const mcpp::provider::Duplicate& d) const override {
        return xlings::link_to_upstream(env_, d);
    }
    std::expected<void, std::string> set_mirror(std::string_view mirror) const override { return config_set_mirror(env_, mirror); }
    std::string mirror() const override { return configured_mirror(env_); }
    mcpp::provider::NetworkReport check_network(std::chrono::milliseconds budget) const override {
        return network_check(env_, budget);
    }
    void ensure_initialized(bool quiet) const override { ensure_init(env_, quiet); }
    void pin_runtime(std::string_view runtimeId, bool /*relink*/) const override {
        // The home's pin is the provider's (`pin_runtime`), which writes nothing when it is already
        // in force. A reused home's runtime is its owner's (design 2026-12-18 §5.13).
        if (!env_.binary.empty()) return;
        mcpp::provider::Location global = env_;
        global.projectDir.clear();
        select_runtime(global, runtimeId);
    }
    void ensure_patchelf(bool quiet, const mcpp::provider::BootstrapProgressCallback& cb) const override {
        xlings::ensure_patchelf(env_, quiet, cb);
    }
    void ensure_ninja(bool quiet, const mcpp::provider::BootstrapProgressCallback& cb) const override {
        xlings::ensure_ninja(env_, quiet, cb);
    }
    void ensure_runner(bool quiet, const mcpp::provider::BootstrapProgressCallback& cb) const override {
        xlings::ensure_runner(env_, quiet, cb);
    }
    std::vector<std::string> home_tools() const override { return xlings::home_tools(); }
    std::filesystem::path usable_nasm() const override { return find_usable_nasm(env_).value_or(std::filesystem::path{}); }
    std::filesystem::path placed_nasm() const override { return find_sandbox_nasm(env_).value_or(std::filesystem::path{}); }
    bool nasm_is_from_host(const std::filesystem::path& bin) const override { return xlings::nasm_is_from_host(env_, bin); }

    std::vector<std::filesystem::path> index_roots() const override { return paths::index_roots(env_); }
    mcpp::provider::IndexStatus default_index_status(std::int64_t ttlSeconds) const override {
        return xlings::default_index_status(env_, ttlSeconds);
    }
    mcpp::provider::IndexStatus official_index_status(std::int64_t ttlSeconds) const override {
        return xlings::official_index_status(env_, ttlSeconds);
    }
    bool index_fresh(std::int64_t ttlSeconds) const override { return is_index_fresh(env_, ttlSeconds); }
    bool official_index_fresh(std::int64_t ttlSeconds) const override { return is_official_index_fresh(env_, ttlSeconds); }
    bool official_package_index_fresh(std::string_view package, std::int64_t ttlSeconds) const override {
        return is_official_package_index_fresh(env_, package, ttlSeconds);
    }
    bool official_package_present(std::string_view package) const override {
        return xlings::official_package_present(env_, package);
    }
    std::expected<void, std::string> update_index(bool quiet) const override { return xlings::update_index(env_, quiet); }
    void ensure_index_fresh(std::int64_t ttlSeconds, bool quiet) const override {
        xlings::ensure_index_fresh(env_, ttlSeconds, quiet);
    }

private:
    mcpp::provider::Location env_;
};

const mcpp::provider::Layout& layout_instance();

} // namespace mcpp::provider::xlings

module :private;

namespace mcpp::provider::xlings {

const mcpp::provider::Layout& layout_instance() {
    static const XlingsLayout instance;
    return instance;
}

} // namespace mcpp::provider::xlings

