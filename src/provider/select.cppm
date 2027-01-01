// mcpp.provider.select — the one provider mcpp uses, and the only module
// outside src/provider/xlings/ that names the adapter
// (.github/tools/check_provider_boundary.py). Everything else imports this
// and speaks the port's words (mcpp.provider).

export module mcpp.provider.select;

import std;
import mcpp.provider;

import mcpp.provider.xlings;
import mcpp.provider.xlings.inprocess;
import mcpp.provider.xlings.subos_info;

export namespace mcpp::provider {

// What a payload path says (its store, what is beside it), asked of no program.
const Layout& layout();

// The provider at `at`: its program, its home, the project it acts for.
std::unique_ptr<Provider> open(const Location& at);

// The port's questions, each "none" as std::nullopt.
namespace detail {
std::optional<std::filesystem::path> some(std::filesystem::path p);
} // namespace detail
std::optional<std::filesystem::path> store_of(const std::filesystem::path& path);
std::optional<std::filesystem::path> beside(const std::filesystem::path& path, std::string_view name,
                                            std::string_view requiredRel = {});
std::optional<std::filesystem::path> beside_tool(const std::filesystem::path& path, std::string_view name);
std::optional<std::filesystem::path> beside_binary(const std::filesystem::path& path, std::string_view name,
                                                   std::string_view binaryRel);
std::optional<std::string> declared_dependency(const std::filesystem::path& path, std::string_view name);
std::optional<std::filesystem::path> environment_of(const std::filesystem::path& compiler);
std::optional<int> revision_of(const std::filesystem::path& payloadDir);
// A STORE'S PATH NAMES CONTENT TOGETHER WITH THE PACKAGING REVISION (mcpp#1140). The payload of a version is replaced
// under its own path when the index states a newer revision of it, so what is kept by such a path (an object, a BMI, a
// build directory) is kept by the path and `revision_of` its payload.
// The payload `path` lies in, `<store>/<package>/<version>`.
std::optional<std::filesystem::path> payload_holding(const std::filesystem::path& path);
// The payloads beneath `stores` that `text`, the words of a command, names a path of.
std::vector<std::filesystem::path> payloads_named(std::string_view text, std::span<const std::filesystem::path> stores);
bool install_failed(const std::filesystem::path& payloadDir);
std::optional<std::filesystem::path> home_store();
std::optional<std::filesystem::path> in_home_store(std::string_view name, std::string_view requiredRel = {});
std::optional<std::string> index_revision(const std::filesystem::path& indexDir);
std::optional<std::filesystem::path> payload(const Provider& p, const PackageRef& ref);
// The nasm a build may use (the host's first, then the provider's), and the
// one the provider placed.
// The installed payloads of the provider's own store whose packaging is not
// the index's current one, as the provider reports them (design 2026-10-17
// D6). Shown where the index changes and where a person looks at what is
// installed (`index update`, `toolchain list`, doctor), never inside a build:
// a build keeps a usable payload. Empty when the provider cannot say.
std::vector<PayloadStatus> not_current(const Provider& p);

// "llvm@23.1.3 (revision 0 → 1)", and what using it means when it is below the
// index's floor.
std::string describe_currency(const PayloadStatus& st);

std::optional<std::filesystem::path> usable_nasm(const Provider& p);
std::optional<std::filesystem::path> placed_nasm(const Provider& p);

// A runtime environment's declared variables, merged into `ambient` (`set`
// fills an absent one, `prepend` goes in front of what is there).
std::vector<std::pair<std::string, std::string>>
resolve_env(const runtime_info::Info& info, const std::filesystem::path& environment,
            const std::function<std::optional<std::string>(std::string_view)>& ambient = {});

// What the provider program at `binary` says it is, and why it cannot serve
// this mcpp (empty: it can) -- the handshake the machine's xlings passes, against
// the requirement table, never against a version (design 2026-12-18 §5.4). An
// empty `binary` is the linked library, whose answer is known when mcpp is built.
ProviderInfo describe(const std::filesystem::path& binary);
std::string unmet(const ProviderInfo& info);
// The home the machine's xlings at `binary` uses for the person running mcpp, as it answers.
std::optional<std::filesystem::path> home_answered(const std::filesystem::path& binary);
// The order of platforms the person's environment takes packages from, `project` being the directory whose own
// declaration is read first (design 2027-01-01 §6.1). Empty: none states one.
std::vector<std::string> environment_platforms(const std::filesystem::path& project);
// The provider's home of this process, as the configuration decided it (design 2026-12-18 D22):
// what `home_store` and the payload lookups read.
void use_home(const std::filesystem::path& home);

// The provider's name, as a reader is told it.
inline constexpr std::string_view kName = "xlings";
// The pinned tools mcpp provisions through the provider.
inline const std::string_view kPatchelfVersion = mcpp::provider::xlings::pinned::kPatchelfVersion;
inline const std::string_view kNinjaVersion    = mcpp::provider::xlings::pinned::kNinjaVersion;
inline constexpr std::string_view kNasmVersion     = mcpp::provider::xlings::pinned::kNasmVersion;

// The provider's error lines of a failed run, the last `limit`.
std::vector<std::string> error_tail(std::string_view text, std::size_t limit = 20);

// A bound on an index refresh, set from `[index] refresh_timeout`.
void set_index_refresh_timeout(std::chrono::seconds timeout);

} // namespace mcpp::provider

module :private;

import mcpp.provider.xlings.provider;

namespace mcpp::provider {

const Layout& layout() { return mcpp::provider::xlings::layout_instance(); }

std::unique_ptr<Provider> open(const Location& at) {
    return std::make_unique<mcpp::provider::xlings::XlingsProvider>(at);
}

} // namespace mcpp::provider

namespace mcpp::provider::detail {

std::optional<std::filesystem::path> some(std::filesystem::path p) {
    if (p.empty()) return std::nullopt;
    return p;
}

} // namespace mcpp::provider::detail

namespace mcpp::provider {

std::optional<std::filesystem::path> store_of(const std::filesystem::path& path) {
    return detail::some(layout().store_of(path));
}

std::optional<std::filesystem::path> beside(const std::filesystem::path& path, std::string_view name,
                                            std::string_view requiredRel) {
    return detail::some(layout().beside(path, name, requiredRel));
}

std::optional<std::filesystem::path> beside_tool(const std::filesystem::path& path, std::string_view name) {
    return detail::some(layout().beside_tool(path, name));
}

std::optional<std::filesystem::path> beside_binary(const std::filesystem::path& path, std::string_view name,
                                                   std::string_view binaryRel) {
    return detail::some(layout().beside_binary(path, name, binaryRel));
}

std::optional<std::string> declared_dependency(const std::filesystem::path& path, std::string_view name) {
    auto v = layout().declared_dependency(path, name);
    if (v.empty()) return std::nullopt;
    return v;
}

std::optional<std::filesystem::path> environment_of(const std::filesystem::path& compiler) {
    return detail::some(layout().environment_of(compiler));
}

std::optional<int> revision_of(const std::filesystem::path& payloadDir) {
    const int r = layout().revision_of(payloadDir);
    if (r < 0) return std::nullopt;
    return r;
}

std::optional<std::filesystem::path> payload_holding(const std::filesystem::path& path) {
    const auto store = store_of(path);
    if (!store) return std::nullopt;
    const auto within = path.lexically_normal().lexically_relative(store->lexically_normal());
    auto part = within.begin();
    auto payload = *store;
    for (int i = 0; i < 2; ++i, ++part) {
        if (part == within.end() || part->empty() || *part == "." || *part == "..") return std::nullopt;
        payload /= *part;
    }
    return payload;
}

std::vector<std::filesystem::path> payloads_named(std::string_view text, std::span<const std::filesystem::path> stores) {
    std::string words(text);
    std::ranges::replace(words, '\\', '/');   // a native spelling of Windows
    // What ends a name of a path in a command: the next separator, a quotation mark, the word's own end.
    constexpr std::string_view ends{"/\"' \t\n\0;,:=", 11};
    std::set<std::filesystem::path> found;
    for (auto const& store : stores) {
        const auto root = store.lexically_normal().generic_string() + "/";
        for (auto at = words.find(root); at != std::string::npos; at = words.find(root, at + root.size())) {
            const auto name = at + root.size();
            const auto slash = words.find_first_of(ends, name);
            if (slash == std::string::npos || words[slash] != '/') continue;
            const auto end = std::min(words.find_first_of(ends, slash + 1), words.size());
            if (slash > name && end > slash + 1) found.insert(store / words.substr(name, slash - name) / words.substr(slash + 1, end - slash - 1));
        }
    }
    return {found.begin(), found.end()};
}

bool install_failed(const std::filesystem::path& payloadDir) { return layout().install_failed(payloadDir); }

std::optional<std::filesystem::path> home_store() { return detail::some(layout().home_store()); }

std::optional<std::filesystem::path> in_home_store(std::string_view name, std::string_view requiredRel) {
    return detail::some(layout().in_home_store(name, requiredRel));
}

std::optional<std::string> index_revision(const std::filesystem::path& indexDir) {
    auto r = layout().index_revision(indexDir);
    if (r.empty()) return std::nullopt;
    return r;
}

std::optional<std::filesystem::path> payload(const Provider& p, const PackageRef& ref) {
    return detail::some(p.payload(ref));
}

std::vector<PayloadStatus> not_current(const Provider& p) {
    std::vector<PackageRef> refs;
    for (const auto& e : layout().entries(p.store()))
        if (!e.ns.empty() && !e.name.empty() && !e.version.empty()) refs.push_back({e.ns, e.name, e.version});
    std::vector<PayloadStatus> out;
    for (auto& st : p.status(refs))
        if (st.error.empty() && st.complete && !st.current) out.push_back(std::move(st));
    return out;
}

std::string describe_currency(const PayloadStatus& st) {
    auto text = std::format("{}@{} (packaging revision {} → {})", st.name, st.version,
                            st.installedRevision, st.revision);
    if (!st.usable) text += std::format(" — below the index's floor {}; the next build replaces it", st.floor);
    return text;
}

std::optional<std::filesystem::path> usable_nasm(const Provider& p) { return detail::some(p.usable_nasm()); }

std::optional<std::filesystem::path> placed_nasm(const Provider& p) { return detail::some(p.placed_nasm()); }

std::vector<std::pair<std::string, std::string>>
resolve_env(const runtime_info::Info& info, const std::filesystem::path& environment,
            const std::function<std::optional<std::string>(std::string_view)>& ambient) {
    return mcpp::provider::xlings::subos::resolve_env(info, environment, ambient);
}

ProviderInfo describe(const std::filesystem::path& binary) {
    if (binary.empty()) return mcpp::provider::xlings::inprocess::info();
    return mcpp::provider::xlings::describe(binary);
}

std::string unmet(const ProviderInfo& info) { return mcpp::provider::xlings::unmet(info); }

std::optional<std::filesystem::path> home_answered(const std::filesystem::path& binary) {
    return mcpp::provider::xlings::home_answered(binary);
}

std::vector<std::string> environment_platforms(const std::filesystem::path& project) {
    return mcpp::provider::xlings::inprocess::environment_platforms(project);
}

void use_home(const std::filesystem::path& home) { mcpp::provider::xlings::paths::use_home(home); }

std::vector<std::string> error_tail(std::string_view text, std::size_t limit) {
    return mcpp::provider::xlings::stderr_error_tail(text, limit);
}

void set_index_refresh_timeout(std::chrono::seconds timeout) {
    mcpp::provider::xlings::set_index_refresh_timeout(timeout);
}

} // namespace mcpp::provider

