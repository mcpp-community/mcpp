// The provider's in-process transport (design 2026-12-18 D4, §5.4): the registry's operations as
// calls of the linked libxlings. The library's observer hears the events the machine interface
// writes -- the same records, by kind -- so the mapping above reads one vocabulary on either
// transport. This unit and `main`'s worker line are the only places that import `libxlings.*`.
export module mcpp.provider.xlings.inprocess;

import std;
import mcpp.provider;

export namespace mcpp::provider::xlings::inprocess {

// A variable of a call: a value sets it, none removes it.
using Variable = std::pair<std::string, std::optional<std::string>>;

// Makes the registry at `home`, or brings it forward, with the indexes and the mirror mcpp states,
// and opens it for this process. Fetching the indexes runs under `variables`, what the program of
// the other transport would receive (an unreachable network among them). `runner`, when given, is
// the registry's entry (design X7). `handler` hears what it says while it does so.
std::expected<void, std::string> create(const std::filesystem::path& home, std::span<const SeedRepo> indexes,
                                        std::string_view mirror, const std::vector<Variable>& variables,
                                        const std::filesystem::path& runner, const std::filesystem::path& bundle,
                                        EventHandler& handler);

// Opens the registry at `home` for this process (one per process: another is refused).
std::expected<void, std::string> open(const std::filesystem::path& home);

// THE ORDER OF PLATFORMS THE PERSON'S ENVIRONMENT TAKES PACKAGES FROM (design 2027-01-01 §4, §6.1), as libxlings
// reads it: from the declarations of `project`, of the environment `XLINGS_ACTIVE_SUBOS` names in the home
// `XLINGS_HOME` (else `~/.xlings` of the person), and of the system. No home is opened. Empty: none states one.
std::vector<std::string> environment_platforms(const std::filesystem::path& project);

// Whether the version directory `version` of the store entry `entry` (`<ns>-x-<name>`) holds this machine's own
// release and not one of another platform (`<version>+<platform>`), as libxlings reads the path.
bool own_release(std::string_view entry, std::string_view version);

// A version as the provider writes a release of `platform`: alone where that is the machine's own platform, else with the
// platform after it. One word in a request and as the name of the payload's directory.
std::string release_of(std::string_view version, std::string_view platform);

// Whether the path holds a home the library opens.
bool holds_home(const std::filesystem::path& home);

// Whether what was stated in the registry at `home` is there. Not where there is none, nor where the file that
// holds it lost some of it, as one the end of the machine left empty (libxlings' `home_unreadable`): `create`
// states it again, and keeps the packages.
bool stands(const std::filesystem::path& home);

// A capability of the machine interface, run in this process on the registry at `at.home` (a
// project's scope when `at.projectDir` holds a declaration): each event reaches `onLine` as the
// line `xlings interface` writes for it (`progress`, `log`, `data` with `dataKind` and `payload`,
// `error`, `result`), in order, and the exit code is returned. `variables` are what the programs
// the operation starts and its recipes' hooks receive, as the out-of-process transport's program
// would (libxlings' Call::variables); mcpp's own environment is not changed. `shouldStop`, asked as
// each event is heard, stops the operation between its steps (`libxlings.cancelled`). A capability
// the library does not offer is an error naming it. With `at.system`, `install_packages` places the
// files of the packages for that system where `xlings --system` does, and nothing else is offered.
int call_lines(const Location& at, std::string_view capability, std::string_view argsJson,
               const std::vector<Variable>& variables,
               const std::function<void(std::string_view line)>& onLine,
               const std::function<bool()>& shouldStop = {});

// The handshake, from the library's constants: its release, the capabilities `call_lines` serves
// and the library's features.
ProviderInfo info();

// The mirror of the registry at `home`, as the library last answered or set it: read once when the
// registry is opened, so it is known while an operation runs, when the library takes no second
// call (the advice on slow downloads is given then).
std::string mirror(const std::filesystem::path& home);

}  // namespace mcpp::provider::xlings::inprocess

module :private;

import mcpp.invocation;
import nlohmann.json;
import libxlings;

namespace mcpp::provider::xlings::inprocess {

namespace {

using json = nlohmann::json;

std::string problem_text_(const libxlings::Problem& p) {
    std::string text = p.summary;
    for (const auto& action : p.actions)
        if (!action.command.empty()) text += std::format("\n  {}: {}", action.label, action.command);
    return text;
}

// The interface's code for a problem no error event preceded (libxlings §5): a kind of the library
// (`libxlings.not_found`, ...) is that kind's; any other, a refusal of the core, is what the
// interface writes after one, E_INTERNAL, and its record is the `diagnostic` the observer heard.
std::string wire_code_(const libxlings::Problem& p) {
    using enum libxlings::ErrorCode;
    static constexpr std::array<std::pair<std::string_view, libxlings::ErrorCode>, 10> kinds{{
        {"libxlings.invalid_input", InvalidInput}, {"libxlings.not_found", NotFound},
        {"libxlings.network", Network},            {"libxlings.disk_full", DiskFull},
        {"libxlings.permission", Permission},      {"libxlings.cancelled", Cancelled},
        {"libxlings.needs_administrator", NeedsRoot}, {"libxlings.unsupported", Unsupported},
        {"libxlings.foreign_machine", ForeignMachine}, {"libxlings.internal", Internal}}};
    const auto kind = std::ranges::find(kinds, std::string_view(p.code), &std::pair<std::string_view, libxlings::ErrorCode>::first);
    return std::string(libxlings::to_wire_string(kind == kinds.end() ? Internal : kind->second));
}

std::optional<std::string>& mirror_() {
    static std::optional<std::string> value;
    return value;
}

// The library's events as the provider's: the interface's NDJSON carries the same fields.
struct Bridge {
    EventHandler* handler{nullptr};
    std::function<bool()> shouldStop{};
    std::vector<Variable> variables{};
    libxlings::Cancel cancel{};
    CallResult result;

    libxlings::Call call() {
        return libxlings::Call{.observer = [this](const libxlings::Event& e) { hear_(e); }, .cancel = &cancel,
                               .variables = variables};
    }

    void hear_(const libxlings::Event& e) {
        if (shouldStop && shouldStop()) cancel.cancel();
        if (const auto* p = std::get_if<libxlings::ProgressEvent>(&e)) {
            if (handler) handler->on_progress({p->phase, static_cast<int>(p->percent * 100.0f), p->message});
        } else if (const auto* l = std::get_if<libxlings::LogEvent>(&e)) {
            static constexpr std::array<std::string_view, 4> levels{"debug", "info", "warn", "error"};
            LogEvent log{std::string(levels[static_cast<std::size_t>(l->level)]), l->message, l->passing};
            if (l->level == libxlings::LogLevel::error) result.stderrTail.push_back(l->message);
            if (handler) handler->on_log(log);
        } else if (const auto* d = std::get_if<libxlings::DataEvent>(&e)) {
            if (d->kind == "index_mirror")
                if (auto j = json::parse(d->json, nullptr, false); j.is_object() && j.contains("mirror") && j["mirror"].is_string())
                    mirror_() = j["mirror"].get<std::string>();
            DataEvent data{d->kind, d->json};
            result.dataEvents.push_back(data);
            if (handler) handler->on_data(data);
        } else if (const auto* x = std::get_if<libxlings::ErrorEvent>(&e)) {
            ErrorEvent error{std::string(libxlings::to_wire_string(x->code)), x->message, x->hint, x->recoverable};
            result.error = error;
            if (handler) handler->on_error(error);
        }
    }

    // The end of an operation: its answer, or its problem as the interface's error.
    template <class T>
    CallResult finish(const libxlings::Result<T>& answer) {
        result.exitCode = answer ? 0 : 1;
        if (!answer) {
            if (!result.error) {
                ErrorEvent error{wire_code_(answer.error()), problem_text_(answer.error()), {}, false};
                result.error = error;
                if (handler) handler->on_error(error);
            }
            if (result.stderrTail.size() > 20) result.stderrTail.erase(result.stderrTail.begin(), result.stderrTail.end() - 20);
        } else {
            result.stderrTail.clear();
        }
        result.resultJson = json{{"exitCode", result.exitCode}}.dump();
        if (handler) handler->on_result({result.exitCode, result.resultJson});
        return std::move(result);
    }
};

// A refresh that did not bring every index it was asked for up to date is a failed call (mcpp#1172): the library
// answers with a report, where `xlings update` and its interface end with 1. The reasons are in `index_synced`,
// which the observer hears in either transport.
CallResult refreshed_(Bridge& b, libxlings::Result<libxlings::index::SyncReport> report) {
    if (!report || report->complete) return b.finish(report);
    libxlings::Problem problem{.summary = "not every index was refreshed"};
    return b.finish(libxlings::Result<libxlings::index::SyncReport>(std::unexpected(std::move(problem))));
}

std::optional<libxlings::Home>& home_() {
    static std::optional<libxlings::Home> home;
    return home;
}

// The mirror, read from the library once the registry is open.
void learn_mirror_() {
    auto& home = home_();
    if (!home) return;
    auto scope = home->scope();
    if (!scope) return;
    if (auto m = libxlings::index::mirror(*scope, {})) mirror_() = *m;
}

std::vector<libxlings::PackageRef> refs_(const json& args, std::string_view key = "targets") {
    std::vector<libxlings::PackageRef> out;
    if (!args.contains(key) || !args[std::string(key)].is_array()) return out;
    for (const auto& t : args[std::string(key)])
        if (t.is_string())
            if (auto ref = libxlings::parse_package_ref(t.get<std::string>())) out.push_back(*ref);
    return out;
}

// The scope a Location names: a project's when its directory holds the declaration (its variant's
// when it names one), its state where the Location says; else the registry's current environment.
std::expected<libxlings::Scope, std::string> scope_(const Location& at) {
    auto& home = home_();
    if (!home) {
        if (auto opened = open(at.home); !opened) return std::unexpected(opened.error());
    }
    std::error_code ec;
    const auto declaration = at.projectDir / (at.variant.empty() ? std::string("xlings.toml")
                                                                 : std::format("xlings.{}.toml", at.variant));
    if (!at.projectDir.empty() && std::filesystem::is_regular_file(declaration, ec)) {
        auto scope = home->project(declaration, at.state);
        if (!scope) return std::unexpected(problem_text_(scope.error()));
        return *scope;
    }
    auto scope = home->scope();
    if (!scope) return std::unexpected(problem_text_(scope.error()));
    return *scope;
}

using Operation = std::function<CallResult(const libxlings::Scope&, const json&, Bridge&)>;

const std::map<std::string, Operation, std::less<>>& operations_() {
    static const std::map<std::string, Operation, std::less<>> table{
        {"install_packages", [](const libxlings::Scope& s, const json& a, Bridge& b) {
             libxlings::install::Options o{.activate = a.value("useAfterInstall", false),
                                           .reconfigure = a.value("reconfig", false),
                                           .keep_selection = a.value("keepSelection", false),
                                           .bundle = a.value("bundle", std::string{})};
             const auto refs = refs_(a);
             auto plan = libxlings::install::plan(s, refs, o, b.call());
             if (!plan) return b.finish(plan);
             return b.finish(libxlings::install::apply(s, *plan, b.call()));
         }},
        {"install_declared", [](const libxlings::Scope& s, const json& a, Bridge& b) {
             const libxlings::install::Options o{.reconfigure = a.value("reconfig", false),
                                                 .bundle = a.value("bundle", std::string{})};
             return b.finish(libxlings::install::declared(s, o, b.call()));
         }},
        {"plan_install", [](const libxlings::Scope& s, const json& a, Bridge& b) {
             return b.finish(libxlings::install::plan(s, refs_(a), {}, b.call()));
         }},
        {"payload_status", [](const libxlings::Scope& s, const json& a, Bridge& b) {
             return b.finish(libxlings::resolve::payloads(s, refs_(a), b.call()));
         }},
        {"list_packages", [](const libxlings::Scope& s, const json& a, Bridge& b) {
             return b.finish(libxlings::installed::list(s, a.value("filter", std::string{}), b.call()));
         }},
        {"update_packages", [](const libxlings::Scope& s, const json&, Bridge& b) {
             return refreshed_(b, libxlings::index::sync(s, b.call()));
         }},
        {"sync_index", [](const libxlings::Scope& s, const json& a, Bridge& b) {
             const auto dest = a.value("dest", std::string{});
             if (dest.empty()) return refreshed_(b, libxlings::index::sync(s, b.call()));
             return b.finish(libxlings::index::stage(s, a.value("name", std::string{}), dest, b.call()));
         }},
        {"search_packages", [](const libxlings::Scope& s, const json& a, Bridge& b) {
             return b.finish(libxlings::index::find(s, a.value("keyword", std::string{}), a.value("category", std::string{}), b.call()));
         }},
        {"network_endpoints", [](const libxlings::Scope& s, const json&, Bridge& b) {
             return b.finish(libxlings::network::endpoints(s, b.call()));
         }},
        {"probe_url", [](const libxlings::Scope& s, const json& a, Bridge& b) {
             return b.finish(libxlings::network::probe(s, a.value("url", std::string{}),
                                                       std::chrono::milliseconds(a.value("socket_timeout_ms", 2000)), b.call()));
         }},
        {"system_status", [](const libxlings::Scope& s, const json&, Bridge& b) {
             return b.finish(home_()->status(s, b.call()));
         }},
        {"list_repos", [](const libxlings::Scope& s, const json&, Bridge& b) {
             return b.finish(libxlings::index::repos(s, b.call()));
         }},
        {"add_repo", [](const libxlings::Scope& s, const json& a, Bridge& b) {
             return b.finish(libxlings::index::add_repo(s, a.value("name", std::string{}), a.value("url", std::string{}), b.call()));
         }},
        {"remove_repo", [](const libxlings::Scope& s, const json& a, Bridge& b) {
             return b.finish(libxlings::index::remove_repo(s, a.value("name", std::string{}), b.call()));
         }},
        {"adopt_index", [](const libxlings::Scope& s, const json& a, Bridge& b) {
             return b.finish(libxlings::index::adopt(s, a.value("name", std::string{}), a.value("snapshot", std::string{}), b.call()));
         }},
        {"index_mirror", [](const libxlings::Scope& s, const json&, Bridge& b) {
             return b.finish(libxlings::index::mirror(s, b.call()));
         }},
        {"set_index_mirror", [](const libxlings::Scope& s, const json& a, Bridge& b) {
             return b.finish(libxlings::index::set_mirror(s, a.value("mirror", std::string{}), b.call()));
         }},
        {"index_status", [](const libxlings::Scope& s, const json& a, Bridge& b) {
             return b.finish(libxlings::index::status(s, std::chrono::seconds(a.value("ttl_seconds", std::int64_t{0})), b.call()));
         }},
        {"collect_store", [](const libxlings::Scope& s, const json& a, Bridge& b) {
             return b.finish(libxlings::store::collect(s, a.value("dry_run", false), b.call()));
         }},
        {"store_upstreams", [](const libxlings::Scope& s, const json&, Bridge& b) {
             return b.finish(libxlings::store::upstreams(s, b.call()));
         }},
        {"set_store_upstreams", [](const libxlings::Scope& s, const json& a, Bridge& b) {
             std::vector<libxlings::store::Upstream> list;
             if (a.contains("upstreams") && a["upstreams"].is_array())
                 for (const auto& u : a["upstreams"]) {
                     if (!u.is_object()) continue;
                     libxlings::store::Upstream up{.home = u.value("home", std::string{}), .store = u.value("store", std::string{})};
                     if (u.contains("namespaces") && u["namespaces"].is_array())
                         for (const auto& ns : u["namespaces"])
                             if (ns.is_string()) up.namespaces.push_back(ns.get<std::string>());
                     list.push_back(std::move(up));
                 }
             return b.finish(libxlings::store::set_upstreams(s, list, b.call()));
         }},
        {"store_duplicates", [](const libxlings::Scope& s, const json&, Bridge& b) {
             return b.finish(libxlings::store::duplicates(s, b.call()));
         }},
        {"link_to_upstream", [](const libxlings::Scope& s, const json& a, Bridge& b) {
             return b.finish(libxlings::store::link_to_upstream(
                 s, {.local = a.value("local", std::string{}), .upstream = a.value("upstream", std::string{})}, b.call()));
         }},
        {"download_packages", [](const libxlings::Scope& s, const json& a, Bridge& b) {
             return b.finish(libxlings::store::download(s, refs_(a), a.value("to", std::string{}), b.call()));
         }},
        {"environment_info", [](const libxlings::Scope& s, const json&, Bridge& b) {
             return b.finish(libxlings::environment::info(s, b.call()));
         }},
        {"pin_runtime", [](const libxlings::Scope& s, const json& a, Bridge& b) {
             return b.finish(libxlings::environment::pin_runtime(s, a.value("runtime", std::string{}), b.call()));
         }},
    };
    return table;
}

// The files of packages for another system (`at.system`), in the store of the home of that system beneath
// this one, where `xlings --system` puts them; nothing of them is registered.
CallResult files_for_(const Location& at, const libxlings::Scope& s, const json& a, Bridge& b) {
    const auto dash = at.system.find('-');
    const libxlings::store::System system{at.system.substr(0, dash),
                                          dash == std::string::npos ? std::string{} : at.system.substr(dash + 1)};
    return b.finish(libxlings::store::fetch(s, system, refs_(a), at.home / "systems" / at.system / "data/xpkgs", b.call()));
}

}  // namespace

std::vector<std::string> environment_platforms(const std::filesystem::path& project) {
    const auto stated = [](std::string_view name) { return mcpp::invocation::get(std::string(name)).value_or(""); };
    std::filesystem::path home = stated("XLINGS_HOME");
    if (home.empty()) {
        auto user = stated("USERPROFILE");                 // set where the person's home is not `HOME`
        if (user.empty()) user = stated("HOME");
        if (!user.empty()) home = std::filesystem::path(user) / ".xlings";
    }
    return libxlings::environment::declared_platforms(
        {.home = home, .active = stated("XLINGS_ACTIVE_SUBOS"), .project = project});
}

bool own_release(std::string_view entry, std::string_view version) {
    const auto ref = libxlings::layout::payload_of(std::format("xpkgs/{}/{}", entry, version));
    return !ref || ref->platform.empty();
}

std::string release_of(std::string_view version, std::string_view platform) {
    return libxlings::layout::payload_dir({}, {.name = "package", .version = std::string(version),
                                               .platform = std::string(platform)}).filename().string();
}

bool holds_home(const std::filesystem::path& home) {
    std::error_code ec;
    return std::filesystem::exists(home / ".xlings.json", ec) || std::filesystem::exists(home / "home.json", ec);
}

std::expected<void, std::string> create(const std::filesystem::path& home, std::span<const SeedRepo> indexes,
                                        std::string_view mirror, const std::vector<Variable>& variables,
                                        const std::filesystem::path& runner, const std::filesystem::path& bundle,
                                        EventHandler& handler) {
    libxlings::CreateOptions options{.mirror = std::string(mirror), .runner = runner, .bundle = bundle};
    for (const auto& seed : indexes) {
        libxlings::IndexSource source{.name = seed.name, .url = seed.url, .dir = seed.dir, .store = seed.store,
                                      .source = seed.source};
        if (!seed.artifact.empty()) source.artifact.emplace_back("GLOBAL", seed.artifact);
        if (!seed.artifactCn.empty()) source.artifact.emplace_back("CN", seed.artifactCn);
        options.indexes.push_back(std::move(source));
    }
    Bridge bridge{.handler = &handler, .variables = variables};
    auto made = libxlings::Home::create(home, options, bridge.call());
    if (!made) return std::unexpected(problem_text_(made.error()));
    home_() = std::move(*made);
    learn_mirror_();
    return {};
}

std::expected<void, std::string> open(const std::filesystem::path& home) {
    auto opened = libxlings::Home::open(home);
    if (!opened) return std::unexpected(problem_text_(opened.error()));
    home_() = std::move(*opened);
    learn_mirror_();
    return {};
}

bool stands(const std::filesystem::path& home) {
    if (home_()) return true;
    if (!holds_home(home)) return false;
    auto opened = libxlings::Home::open(home);
    if (!opened) return opened.error().code != "libxlings.home_unreadable";
    home_() = std::move(*opened);
    learn_mirror_();
    return true;
}

std::string mirror(const std::filesystem::path& home) {
    if (!home_()) (void)open(home);
    return mirror_().value_or(std::string{});
}

namespace {
// An EventHandler that writes each event as the interface's NDJSON line.
struct Lines final : EventHandler {
    const std::function<void(std::string_view)>& onLine;
    explicit Lines(const std::function<void(std::string_view)>& f) : onLine(f) {}
    void emit_(const json& j) { if (onLine) onLine(j.dump()); }
    void on_progress(const ProgressEvent& p) override {
        emit_({{"kind", "progress"}, {"phase", p.phase}, {"percent", p.percent}, {"message", p.message}});
    }
    void on_log(const LogEvent& l) override {
        emit_({{"kind", "log"}, {"level", l.level}, {"message", l.message}, {"passing", l.passing}});
    }
    void on_data(const DataEvent& d) override {
        auto payload = json::parse(d.payloadJson, nullptr, false);
        emit_({{"kind", "data"}, {"dataKind", d.dataKind}, {"payload", payload.is_discarded() ? json(d.payloadJson) : payload}});
    }
    void on_error(const ErrorEvent& x) override {
        emit_({{"kind", "error"}, {"code", x.code}, {"message", x.message}, {"recoverable", x.recoverable}, {"hint", x.hint}});
    }
    void on_result(const ResultEvent& r) override { emit_({{"kind", "result"}, {"exitCode", r.exitCode}}); }
};
}  // namespace

int call_lines(const Location& at, std::string_view capability, std::string_view argsJson,
               const std::vector<Variable>& variables,
               const std::function<void(std::string_view line)>& onLine, const std::function<bool()>& shouldStop) {
    Lines lines{onLine};
    const auto& table = operations_();
    const auto op = table.find(capability);
    if (op == table.end() || (!at.system.empty() && capability != "install_packages")) {
        lines.on_error({"E_UNSUPPORTED", std::format("the in-process provider has no operation '{}'{}", capability,
                                                     at.system.empty() ? "" : " for another system"), {}, false});
        lines.on_result({2, {}});
        return 2;
    }
    auto scope = scope_(at);
    if (!scope) {
        lines.on_error({"E_INTERNAL", scope.error(), {}, false});
        lines.on_result({1, {}});
        return 1;
    }
    auto args = json::parse(argsJson.empty() ? std::string_view("{}") : argsJson, nullptr, false);
    if (!args.is_object()) args = json::object();
    Bridge bridge{.handler = &lines, .shouldStop = shouldStop, .variables = variables};
    return (at.system.empty() ? op->second(*scope, args, bridge) : files_for_(at, *scope, args, bridge)).exitCode;
}

ProviderInfo info() {
    ProviderInfo out;
    out.version = std::string(libxlings::release());
    out.protocol = "libxlings-" + std::to_string(libxlings::api_level);
    for (const auto& [name, _] : operations_()) out.capabilities.push_back(name);
    for (const auto feature : libxlings::features) out.features.emplace_back(feature);
    out.answered = true;
    return out;
}

}  // namespace mcpp::provider::xlings::inprocess
