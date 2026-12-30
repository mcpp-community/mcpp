// mcpp.scaffold.create — project creation: exact package-shipped templates
// (resolve + fetch + instantiate) and the builtin bin/gui skeletons.

export module mcpp.scaffold.create;

import std;
import mcpp.scaffold;
import mcpp.scaffold.project_name;

namespace mcpp::scaffold {

// ── The new project's version control (design 2026-11-27 §3.8, #1038) ──────
//
// One concept, `vcs`, two values: `git` (the engine's default) and `none`.
// The command's `--vcs` is the highest tier and config.toml's `[new] vcs` the
// machine's; a project has none, for it does not exist yet. A project made
// inside another project or a version-controlled tree is that tree's: it gets
// no repository of its own unless `--vcs git` asks for one. `git init` runs
// after the scaffold is committed and is not part of it: it adds nothing and
// commits nothing, and leaves the branch name to the user's git.
export struct VcsRequest {
    std::string value = "git";
    enum class From { Engine, Machine, Command } from = From::Engine;
};

export void set_vcs_request(VcsRequest request);

// The machine's `[new] vcs` (config.toml of this home, then the system's),
// read without making a home: `mcpp new` needs none.
export std::optional<std::string> machine_vcs();

export int list_package_templates(const mcpp::scaffold::TemplateSpec& spec);

export int new_from_package_template(
    const mcpp::scaffold::PortableProjectName& project,
    const mcpp::scaffold::TemplateSpec& spec);

// The builtin skeletons of `mcpp new`: a program (bin, and the transitional
// gui alias) and a library (lib).
export enum class builtin { bin, gui, lib };

// `mcpp new --template platform` (SPEC-016 §2, §3): a platform package that
// defines one row, `<arch>-<name>`, and the provider that serves it, with the
// llvm the built-in bare-metal rows pin. `mcpp why platform` lists what it serves.
export int create_platform_project(const mcpp::scaffold::PortableProjectName& project);

export int create_builtin_project(
    const mcpp::scaffold::PortableProjectName& project, builtin kind);

} // namespace mcpp::scaffold

module :private;

import mcpp.config;
import mcpp.fetcher;
import mcpp.fetcher.progress;
import mcpp.manifest;
import mcpp.pm.dep_spec;
import mcpp.pm.dependency_selector;
import mcpp.pm.descriptor;
import mcpp.pm.package_info;   // the fetch of one package, shared with `mcpp info`
import mcpp.pm.index_route;
import mcpp.pm.index_refresh;   // a home without the index fetches it for the template
import mcpp.toolchain.platform;
import mcpp.pm.resolver;
import mcpp.ui;
import mcpplibs.cliui;
import mcpp.diag;
import mcpp.log;
import mcpp.run;
import mcpp.home;
import mcpp.libs.toml;
import mcpp.build.refusal;   // vcs-unavailable
import mcpp.build.test_protocol;   // the release of mtest the skeleton's tests use
import mcpp.toolchain.target_schema;
import mcpp.toolchain.target_rows;   // the llvm a platform skeleton pins, as the built-in rows do

namespace mcpp::scaffold {

// ─── Package-based templates (exact [ns.]name[@ver][:tname]) ─────────
//
// Resolve SPEC's package@version through the index, ensure the package
// sources are installed (same cache as dependencies), and return the
// package root (the directory containing mcpp.toml).
struct FetchedTemplatePackage {
    std::filesystem::path          root;
    mcpp::pm::DependencyCoordinate id;
    std::string                    selector;
    std::string                    version;
    std::string                    indexRoute;
    std::string                    descriptorDigest;
    std::string                    payloadDigest;
};

std::string stable_text_digest(std::string_view text) {
    std::uint64_t hash = 14695981039346656037ull;
    for (unsigned char ch : text) {
        hash ^= ch;
        hash *= 1099511628211ull;
    }
    return std::format("fnv1a:{:016x}", hash);
}

std::expected<FetchedTemplatePackage, std::string>
fetch_template_package(const mcpp::scaffold::TemplateSpec& spec) {
    auto cfg = mcpp::config::load_or_init(/*quiet=*/false,
        mcpp::fetcher::make_bootstrap_progress_callback());
    if (!cfg) return std::unexpected(cfg.error().message);
    mcpp::pm::Fetcher fetcher(*cfg);

    const auto coordinate = mcpp::pm::normalize_package_selector(spec.package);
    const auto selector = mcpp::pm::format_package_selector(coordinate);

    // `mcpp new` has no target project manifest yet, so template packages come
    // from the configured registry/mcpp-index. The lookup itself is still the
    // same exact IndexRoute identity gate used by dependencies.
    mcpp::pm::IndexRoute registryOnly{ nullptr, {}, &*cfg };
    auto direct = mcpp::pm::make_direct_dependency_selector(
        coordinate.namespace_, coordinate.shortName, selector);
    auto found = mcpp::pm::lookup_or_refresh(registryOnly, direct.candidates, *cfg, selector);
    if (!found.error.empty()) return std::unexpected(found.error);
    if (!found.hit) {
        auto namespaceHint = (!spec.package.namespace_ && spec.templateName)
            ? std::format(
                "\n  help: ':' names a template inside the package '{}'; a namespace is written '{}.{}'",
                spec.package.name, spec.package.name, *spec.templateName)
            : std::string{};
        return std::unexpected(std::format(
            "no template package '{}' in the index: ({}, {}) is not found{}{}\n"
            "  help: `mcpp index update` takes the index as it is now",
            selector, coordinate.namespace_, coordinate.shortName,
            spec.package.namespace_ ? std::string{} : std::format("\n  a name without a namespace is one of '{}'", mcpp::pm::kDefaultNamespace),
            namespaceHint));
    }
    auto lua = std::move(found.hit->lua);

    const std::string& ns = coordinate.namespace_;
    const std::string& shortName = coordinate.shortName;
    // The command line's `@` (design 2026-11-21 §3.9): a written prefix, `=` one key, or an
    // operator's requirement.
    auto resolved = spec.version
        ? mcpp::pm::resolve_cli_selection(ns, shortName, *spec.version, registryOnly,
                                          mcpp::toolchain::platform::HostPlatform::current())
        : mcpp::pm::resolve_semver(ns, shortName, "*", registryOnly,
                                   mcpp::toolchain::platform::HostPlatform::current());
    if (!resolved) return std::unexpected(resolved.error());
    std::string version = std::move(*resolved);

    std::string payloadDigest;
    bool resolvedAlias = false;
    for (auto const& entry : mcpp::manifest::list_xpkg_version_entries(
             lua, mcpp::toolchain::platform::HostPlatform::current())) {
        if (entry.version == version) {
            payloadDigest = entry.sha256;
            resolvedAlias = entry.alias;
            break;
        }
    }
    if (resolvedAlias) {
        return std::unexpected(std::format(
            "template package '{}@{}' names a moving/indirect version alias; "
            "pin the concrete version entry instead", selector, version));
    }

    auto installed = mcpp::pm::fetch_payload(fetcher, lua, ns, shortName, version);
    if (!installed) return std::unexpected(installed.error());

    // The package's root is where its descriptor says its manifest is
    // (SPEC-001 §3.5), and its templates are the directory `templates/` there.
    // A package is refused for the directory it lacks (`list_templates`),
    // which is what a template needs, and not for the form of its descriptor.
    auto stated = mcpp::pm::descriptor_manifest(
        lua, *installed, shortName, version, mcpp::toolchain::platform::HostPlatform::current());
    if (!stated) return std::unexpected(std::format(
        "template package '{}@{}': {}", selector, version, stated.error()));
    std::filesystem::path root = stated->packageRoot;
    return FetchedTemplatePackage{
        .root = std::move(root),
        .id = coordinate,
        .selector = selector,
        .version = version,
        .indexRoute = std::format("mcpp-index:{}", ns),
        .descriptorDigest = stable_text_digest(lua),
        .payloadDigest = std::move(payloadDigest),
    };
}

void print_template_listing(const FetchedTemplatePackage& pkg,
                            const std::vector<mcpp::scaffold::TemplateEntry>& entries) {
    using namespace mcpplibs::cliui;
    Rows rows{.columns = {{}, {Overflow::Wrap}, {}}};
    for (auto& t : entries)
        rows.rows.push_back({.cells = {{{t.name, Role::Plain, true}}, {{t.meta.description}},
                                       {{t.meta.isDefault ? "default" : "", Role::Muted}}}});
    show(rows, screen::Kind::Rows);
    show(Message{.next = {{std::format("mcpp new <name> --template {}@{}:<template>", pkg.selector, pkg.version),
                           "creates a package from one of them"}}}, screen::Kind::Message);
}

namespace {
VcsRequest g_vcs;

// The variables that point git at another repository. With them `git init`
// makes the repository elsewhere -- `mcpp new` run from a git hook does.
// git's own list (`git rev-parse --local-env-vars`).
const std::vector<std::string>& foreign_repository_variables() {
    static const std::vector<std::string> names{
        "GIT_ALTERNATE_OBJECT_DIRECTORIES", "GIT_CONFIG", "GIT_CONFIG_PARAMETERS", "GIT_CONFIG_COUNT",
        "GIT_OBJECT_DIRECTORY", "GIT_DIR", "GIT_WORK_TREE", "GIT_IMPLICIT_WORK_TREE", "GIT_GRAFT_FILE",
        "GIT_INDEX_FILE", "GIT_NO_REPLACE_OBJECTS", "GIT_REPLACE_REF_BASE", "GIT_PREFIX",
        "GIT_SHALLOW_FILE", "GIT_COMMON_DIR"};
    return names;
}

mcpp::run::RunResult git(std::vector<std::string> args) {
    args.insert(args.begin(), "git");
    mcpp::run::Options o;
    o.unset = foreign_repository_variables();
    o.streams = mcpp::run::Streams::output_error_kept;
    o.report_spawn_failure = false;
    return mcpp::run::execute(args, o);
}

// The tree `dir` is made inside, when it is another's: a git work tree, or a
// directory that holds an mcpp.toml (a workspace's root, or any project).
std::string enclosing_tree(const std::filesystem::path& dir) {
    const auto parent = dir.parent_path();
    if (auto r = git({"-C", parent.string(), "rev-parse", "--show-toplevel"});
        r.spawn_error == 0 && r.exit_code == 0) {
        auto top = r.output;
        while (!top.empty() && (top.back() == '\n' || top.back() == '\r')) top.pop_back();
        return std::format("the git work tree at {}", top);
    }
    std::error_code ec;
    for (auto p = parent; !p.empty(); p = p.parent_path()) {
        if (std::filesystem::is_regular_file(p / "mcpp.toml", ec))
            return std::format("the project at {}", p.string());
        if (p == p.parent_path()) break;
    }
    return {};
}
}  // namespace

void set_vcs_request(VcsRequest request) { g_vcs = std::move(request); }

std::optional<std::string> machine_vcs() {
    for (auto const& file : {mcpp::home::root() / "config.toml", mcpp::home::system_config_file()}) {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(file, ec)) continue;
        auto doc = mcpp::libs::toml::parse_file(file);
        if (!doc) continue;
        if (auto v = doc->get_string("new.vcs")) return *v;
    }
    return std::nullopt;
}

// What `init_vcs` made: the status (1 when a `--vcs git` the command stated
// could not be done; the project stays), and the branch of the repository it
// made, empty when it made none.
struct Vcs {
    int         status = 0;
    std::string branch;
};

// The branch a new repository begins on: what the user's git configuration
// states (`init.defaultBranch`), else `main`. The name is git's fact, and
// git's configuration is where it is changed; mcpp has no key of its own.
std::string initial_branch() {
    if (auto r = git({"config", "--get", "init.defaultBranch"}); r.spawn_error == 0 && r.exit_code == 0) {
        auto name = r.output;
        while (!name.empty() && (name.back() == '\n' || name.back() == '\r' || name.back() == ' ')) name.pop_back();
        if (!name.empty()) return name;
    }
    return "main";
}

// After the scaffold of `dir` is committed.
Vcs init_vcs(const std::filesystem::path& dir) {
    if (g_vcs.value == "none") return {};
    const bool stated = g_vcs.from == VcsRequest::From::Command;
    const auto inside = enclosing_tree(dir);
    if (!inside.empty() && !stated) return {};   // the enclosing tree's; nothing to say
    const auto branch = initial_branch();
    auto r = git({"init", "--quiet", std::format("--initial-branch={}", branch), dir.string()});
    // A git older than 2.28 knows no --initial-branch: the repository is made
    // as it makes one, and its unborn branch named after.
    if (r.spawn_error == 0 && r.exit_code != 0 && !std::filesystem::exists(dir / ".git")) {
        r = git({"init", "--quiet", dir.string()});
        if (r.spawn_error == 0 && r.exit_code == 0)
            (void)git({"-C", dir.string(), "symbolic-ref", "HEAD", std::format("refs/heads/{}", branch)});
    }
    if (r.spawn_error != 0 || r.exit_code != 0) {
        std::string why = r.spawn_error != 0
            ? std::format("git could not be started ({})", r.spawn_detail.empty() ? "not found on PATH" : r.spawn_detail)
            : std::format("`git init` exited {}: {}", r.exit_code, r.error_output.empty() ? r.output : r.error_output);
        while (!why.empty() && (why.back() == '\n' || why.back() == ' ')) why.pop_back();
        if (stated) {
            mcpp::build::refusal::record(mcpp::build::refusal::Code::VcsUnavailable);
            mcpp::ui::error(std::format("{} was created, but it is not a repository: {} [vcs-unavailable]",
                                        dir.string(), why));
            return {1, {}};
        }
        mcpp::diag::degraded("new/vcs-unavailable",
            std::format("{} was created without a repository: {}", dir.string(), why),
            "the directory is not a repository, and its .gitignore takes effect only once it is one",
            std::format("`git init {}`, or `mcpp new --vcs none` (config.toml [new] vcs = \"none\")",
                        dir.string()));
        return {};
    }
    if (!inside.empty())
        mcpp::diag::note("new/vcs-inside-another",
            std::format("{} is inside {}; it has a repository of its own, as --vcs git asks", dir.string(), inside));
    return {0, branch};
}

// The new project's directory as its reader typed it: `./<dir>` below the
// working directory, else the whole path.
std::string shown_path(const std::filesystem::path& dir) {
    const auto rel = dir.lexically_relative(std::filesystem::current_path());
    if (!rel.empty() && *rel.begin() != "..") return "./" + rel.generic_string();
    return dir.generic_string();
}

// THE TWO LINES `mcpp new` SAYS (design 2026-12-06 §4.4): what it made, where,
// and the repository it made; then the next command, as the closing notice.
int report_created(std::string_view what, const std::filesystem::path& dir, std::string_view next) {
    const auto vcs = init_vcs(dir);
    if (vcs.status != 0) return vcs.status;
    mcpp::ui::done(std::format("Created {} in {}", what, shown_path(dir)),
                   vcs.branch.empty() ? std::string{} : std::format("git repository, branch {}", vcs.branch));
    if (!next.empty()) mcpp::diag::closing("new", next);
    return 0;
}

int list_package_templates(const mcpp::scaffold::TemplateSpec& spec) {
    auto pkg = fetch_template_package(spec);
    if (!pkg) { mcpp::ui::error(pkg.error()); return 1; }
    auto entries = mcpp::scaffold::list_templates(pkg->root);
    if (!entries) { mcpp::ui::error(entries.error()); return 1; }
    print_template_listing(*pkg, *entries);
    return 0;
}

int new_from_package_template(
    const mcpp::scaffold::PortableProjectName& project,
    const mcpp::scaffold::TemplateSpec& spec) {
    const auto parent = std::filesystem::current_path();
    const auto finalPath = parent / project.directoryName;
    std::error_code existenceError;
    if (std::filesystem::exists(finalPath, existenceError)
        || existenceError) {
        mcpp::ui::error(existenceError
            ? std::format("cannot inspect '{}': {}", finalPath.string(),
                          existenceError.message())
            : std::format("'{}' already exists", finalPath.string()));
        return 1;
    }

    auto pkg = fetch_template_package(spec);
    if (!pkg) { mcpp::ui::error(pkg.error()); return 1; }
    auto entries = mcpp::scaffold::list_templates(pkg->root);
    if (!entries) { mcpp::ui::error(entries.error()); return 1; }

    auto chosenResult = mcpp::scaffold::select_template(
        *entries,
        spec.templateName
            ? std::optional<std::string_view>{*spec.templateName}
            : std::nullopt);
    if (!chosenResult) {
        mcpp::ui::error(std::format(
            "template package '{}@{}': {}",
            pkg->selector, pkg->version, chosenResult.error()));
        print_template_listing(*pkg, *entries);
        return 1;
    }
    const auto* chosen = *chosenResult;

    auto transaction = mcpp::scaffold::ScaffoldTransaction::begin(
        parent, project.directoryName);
    if (!transaction) {
        mcpp::ui::error(transaction.error());
        return 1;
    }
    auto tx = std::move(*transaction);
    const auto& root = tx.staging_path();

    // Keep both identities fully typed through rendering and dependency
    // injection; a same-short-name package in another namespace is distinct.
    mcpp::scaffold::RenderVars vars{
        .projectName = project.name,
        .projectNamespace = project.namespace_,
        .projectQualifiedName = project.qualifiedName,
        .templatePackageNamespace = pkg->id.namespace_,
        .templatePackageName = pkg->id.shortName,
        .templatePackageSelector = pkg->selector,
        .templatePackageVersion = pkg->version,
        .templateName = chosen->name,
    };
    auto instantiated = mcpp::scaffold::instantiate(
        pkg->root / "templates" / chosen->name, root, vars);
    if (!instantiated) {
        mcpp::ui::error(instantiated.error());
        return 1;
    }
    // A template may decline the self-dependency — see TemplateMeta::injectSelf
    // for the case that requires it.
    if (chosen->meta.injectSelf) {
        auto injected = mcpp::scaffold::inject_self_dependency(
            root / "mcpp.toml", vars, chosen->meta.injectSelfFeatures);
        if (!injected) {
            mcpp::ui::error(injected.error());
            return 1;
        }
    }

    // Parsing the completed manifest is the final semantic gate. Nothing is
    // user-visible until the same-filesystem rename below succeeds.
    auto generated = mcpp::manifest::load(root / "mcpp.toml");
    if (!generated) {
        mcpp::ui::error(std::format(
            "generated manifest validation failed: {}",
            generated.error().format()));
        return 1;
    }
    if (auto committed = tx.commit(); !committed) {
        mcpp::ui::error(committed.error());
        return 1;
    }

    if (const int rc = report_created(std::format("{} from {}@{}:{}", project.qualifiedName, pkg->selector,
                                                  pkg->version, chosen->name),
                                      tx.final_path(), std::format("`cd {} && mcpp build` builds it", project.directoryName));
        rc != 0)
        return rc;
    // Where the template came from, for a reader who asks (`-v`): the route
    // and the digests of what was read.
    mcpp::log::verbose("new", std::format(
        "template package: namespace={} name={} route={} descriptor={} payload={}",
        pkg->id.namespace_, pkg->id.shortName, pkg->indexRoute,
        pkg->descriptorDigest,
        pkg->payloadDigest.empty() ? "unavailable" : pkg->payloadDigest));
    if (!chosen->meta.postMessage.empty() && !mcpp::ui::is_quiet())
        mcpplibs::cliui::screen::write(mcpplibs::cliui::screen::Stream::Err, mcpplibs::cliui::screen::Kind::Detail,
                                       mcpplibs::cliui::draw_lines(mcpplibs::cliui::Mark::None, chosen->meta.postMessage,
                                                                   mcpplibs::cliui::screen::room(mcpplibs::cliui::screen::Stream::Err)));
    return 0;
}

// What a project's library is named in C++: its module, the qualified name
// with `-` written `_` (`acme.my-lib` -> `acme.my_lib`), and its namespace
// (`acme::my_lib`). Empty when a component does not begin with a letter or
// `_`, which no module name may.
struct cxx_names {
    std::string module;
    std::string space;
};

std::optional<cxx_names> cxx_names_of(std::string_view qualified) {
    cxx_names out;
    for (auto part : std::views::split(qualified, '.')) {
        std::string component(part.begin(), part.end());
        std::ranges::replace(component, '-', '_');
        if (component.empty() || !(std::isalpha(static_cast<unsigned char>(component.front()))
                                   || component.front() == '_'))
            return std::nullopt;
        out.module += (out.module.empty() ? "" : ".") + component;
        out.space += (out.space.empty() ? "" : "::") + component;
    }
    return out;
}

// The test framework a skeleton's tests use (docs/08): mtest, whose entry
// begins a test file that defines no `main`.
std::string test_dependency() {
    return std::format("\n[dev-dependencies]\nmcpplibs.mtest = \"{}\"\n",
                       mcpp::build::test_protocol::kMtestRelease);
}

int create_builtin_project(
    const mcpp::scaffold::PortableProjectName& project, builtin kind) {
    const bool gui = kind == builtin::gui;
    const bool lib = kind == builtin::lib;
    std::optional<cxx_names> names;
    if (lib) {
        names = cxx_names_of(project.qualifiedName);
        if (!names) {
            mcpp::ui::error(std::format(
                "a library's module is named after the package, and '{}' has a part that does not "
                "begin with a letter or '_'", project.qualifiedName));
            return 2;
        }
    }
    auto transaction = mcpp::scaffold::ScaffoldTransaction::begin(
        std::filesystem::current_path(), project.directoryName);
    if (!transaction) {
        mcpp::ui::error(transaction.error());
        return 1;
    }
    auto tx = std::move(*transaction);
    const auto& root = tx.staging_path();

    std::error_code ec;
    std::filesystem::create_directories(root / "src", ec);
    if (ec) {
        mcpp::ui::error(std::format(
            "cannot create scaffold source directory: {}", ec.message()));
        return 1;
    }

    // mcpp.toml
    {
        std::string manifest = mcpp::manifest::default_template(
            project.qualifiedName);
        if (gui) {
            // The GUI template depends on the imgui module package. It does not
            // pin a toolchain — mcpp resolves the environment/default toolchain
            // and the GL runtime is closed by the ecosystem (compat.glx-runtime).
            manifest += "\n[dependencies]\nimgui = \"0.0.5\"\n";
        }
        manifest += test_dependency();
        if (auto written = mcpp::scaffold::write_text_file(
                root / "mcpp.toml", manifest); !written) {
            mcpp::ui::error(written.error());
            return 1;
        }
    }
    // src/main.cpp — rendered once; values are never rescanned as template
    // source.
    if (!lib) {
        std::string_view source = gui ? R"GUI(// {{project.name}} — generated by `mcpp new --template gui`
// Tier-0 zero-boilerplate window via the imgui.app facade. No #include.
import imgui.core;
import imgui.app;

int main() {
    return ImGui::App::run([] {
        ImGui::Begin("{{project.name}}");
        ImGui::TextUnformatted("Hello from mcpp + imgui (imgui.app facade)");
        ImGui::End();
    });
}
)GUI" : R"(// {{project.name}} — generated by `mcpp new`
import std;

int main(int argc, char* argv[]) {
    std::println("Hello from {{project.name}}!");
    std::println("Built with import std + std::println on modular C++23.");
    if (argc > 1) {
        for (int i = 1; i < argc; ++i) std::println("  arg[{}] = {}", i, argv[i]);
    }
    return 0;
}
)";
        mcpp::scaffold::RenderVars vars{
            .projectName = project.name,
            .projectNamespace = project.namespace_,
            .projectQualifiedName = project.qualifiedName,
            .templateName = gui ? "gui" : "bin",
            .projectModule = {},
            .projectCxxNamespace = {},
        };
        auto body = mcpp::scaffold::render_tokens(source, vars);
        if (!body) {
            mcpp::ui::error(body.error().message);
            return 1;
        }
        if (auto written = mcpp::scaffold::write_text_file(
                root / "src" / "main.cpp", *body); !written) {
            mcpp::ui::error(written.error());
            return 1;
        }
    }
    // A library: its module, a partition it exports and the partition's
    // implementation, each rendered once.
    if (lib) {
        constexpr std::array<std::pair<std::string_view, std::string_view>, 3> files {{
            {"{{project.name}}.cppm", R"(// The module {{project.module}}: what a consumer imports (`import {{project.module}};`).
export module {{project.module}};

export import :hello;
)"},
            {"hello.cppm", R"(// The partition {{project.module}}:hello, which the module exports.
export module {{project.module}}:hello;

import std;

export namespace {{project.cxxNamespace}} {

// A greeting for `name`.
std::string hello(std::string_view name);

}  // namespace {{project.cxxNamespace}}
)"},
            {"hello.cpp", R"(// The implementation of hello, a unit of the module {{project.module}}.
module {{project.module}};

import std;

namespace {{project.cxxNamespace}} {

std::string hello(std::string_view name) {
    return std::format("Hello, {}!", name);
}

}  // namespace {{project.cxxNamespace}}
)"},
        }};
        mcpp::scaffold::RenderVars vars{
            .projectName = project.name,
            .projectNamespace = project.namespace_,
            .projectQualifiedName = project.qualifiedName,
            .templateName = "lib",
            .projectModule = names->module,
            .projectCxxNamespace = names->space,
        };
        for (const auto& [name, text] : files) {
            auto fileName = mcpp::scaffold::render_tokens(name, vars);
            auto body = mcpp::scaffold::render_tokens(text, vars);
            if (!fileName || !body) {
                mcpp::ui::error(!fileName ? fileName.error().message : body.error().message);
                return 1;
            }
            if (auto written = mcpp::scaffold::write_text_file(root / "src" / *fileName, *body); !written) {
                mcpp::ui::error(written.error());
                return 1;
            }
        }
        // README.md: what `mcpp info <package> --agent-skill-doc` prints of a
        // library that states no sheet (design 2026-12-06 §4.6.1), so a new
        // library has a usage to read from its first commit.
        constexpr std::string_view readme = R"(# {{project.qualifiedName}}

A C++23 module library: `import {{project.module}};`.

```toml
[dependencies]
{{project.qualifiedName}} = "0.1.0"
```

```cpp
import std;
import {{project.module}};

int main() {
    std::println("{}", {{project.cxxNamespace}}::hello("mcpp"));
}
```

`mcpp test` runs its tests.
)";
        auto body = mcpp::scaffold::render_tokens(readme, vars);
        if (!body) {
            mcpp::ui::error(body.error().message);
            return 1;
        }
        if (auto written = mcpp::scaffold::write_text_file(root / "README.md", *body); !written) {
            mcpp::ui::error(written.error());
            return 1;
        }
    }
    // tests/ — the skeleton's test, a file of mtest's cases with no `main`:
    // `mcpp test` lists, selects and reports each case (docs/08).
    {
        std::filesystem::create_directories(root / "tests", ec);
        if (ec) {
            mcpp::ui::error(std::format(
                "cannot create scaffold test directory: {}", ec.message()));
            return 1;
        }
        constexpr std::string_view smoke = R"(// A test of {{project.name}}: each object is a case `mcpp test` lists, selects and reports.
// More tests are more objects, or more files under tests/; a file defines no `main`.
import mcpplibs.mtest;

using namespace mcpplibs::mtest;

UTest smoke{"the project builds and its test runs", [] { expect(eq(1 + 1, 2)); }};
)";
        constexpr std::string_view greeting = R"(// The cases of {{project.module}}: each object is one `mcpp test` lists, selects and reports.
// More tests are more objects, or more files under tests/; a file defines no `main`.
import std;
import mcpplibs.mtest;
import {{project.module}};

using namespace mcpplibs::mtest;

UTest greeting{"hello greets by name", [] {
    expect(eq({{project.cxxNamespace}}::hello("mcpp"), std::string("Hello, mcpp!")));
}};
)";
        mcpp::scaffold::RenderVars vars{
            .projectName = project.name,
            .projectNamespace = project.namespace_,
            .projectQualifiedName = project.qualifiedName,
            .templateName = lib ? "lib" : gui ? "gui" : "bin",
            .projectModule = names ? names->module : std::string{},
            .projectCxxNamespace = names ? names->space : std::string{},
        };
        auto body = mcpp::scaffold::render_tokens(lib ? greeting : smoke, vars);
        if (!body) {
            mcpp::ui::error(body.error().message);
            return 1;
        }
        if (auto written = mcpp::scaffold::write_text_file(
                root / "tests" / (lib ? "hello.cpp" : "test_smoke.cpp"), *body); !written) {
            mcpp::ui::error(written.error());
            return 1;
        }
    }
    // .gitignore
    {
        // `.mcpp/` is the per-project xlings sandbox (and, when no MCPP_HOME
        // can be resolved, the local BMI cache) — build state, never sources.
        // `compile_commands.json` at the root names absolute paths of one
        // machine's build (design 2026-09-26 §3.2): it is a copy of the
        // current configuration's own database under `target/`, replaced
        // whole on the next build, so a checkout gains nothing from shipping
        // it and loses a warning the first time another machine's copy
        // disagrees with this one.
        if (auto written = mcpp::scaffold::write_text_file(
                root / ".gitignore", "target/\n.mcpp/\ncompile_commands.json\n.DS_Store\n"); !written) {
            mcpp::ui::error(written.error());
            return 1;
        }
    }

    auto generated = mcpp::manifest::load(root / "mcpp.toml");
    if (!generated) {
        mcpp::ui::error(std::format(
            "generated manifest validation failed: {}",
            generated.error().format()));
        return 1;
    }
    if (auto committed = tx.commit(); !committed) {
        mcpp::ui::error(committed.error());
        return 1;
    }

    return report_created(std::format("{} package {}", lib ? "lib" : gui ? "gui" : "bin", project.qualifiedName),
                          tx.final_path(),
                          std::format("`cd {} && mcpp {}` builds and {} it", project.directoryName, lib ? "test" : "run", lib ? "tests" : "runs"));
}

int create_platform_project(const mcpp::scaffold::PortableProjectName& project) {
    // The system's word: the package's name, letters and digits.
    std::string os;
    for (char c : project.name)
        if (std::isalnum(static_cast<unsigned char>(c))) os += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (os.empty() || !std::isalpha(static_cast<unsigned char>(os.front()))) os = "example";
    std::string llvm;
    for (auto const* p : mcpp::toolchain::target::providers())
        if (p->toolchain.starts_with("llvm@")) { llvm = std::string(p->toolchain); break; }
    const std::string arch(mcpp::toolchain::platform::host_arch);
    const std::string triple = std::format("{}-{}", arch, os);

    auto transaction = mcpp::scaffold::ScaffoldTransaction::begin(
        std::filesystem::current_path(), project.directoryName);
    if (!transaction) {
        mcpp::ui::error(transaction.error());
        return 1;
    }
    auto tx = std::move(*transaction);
    const auto& root = tx.staging_path();
    const std::string manifest = std::format(R"(# A platform (SPEC-016): the rows it defines and the provider that serves them.
# A project selects it for a target with [target.<triple>] platform = {{ path = "..." }}.
[package]
name    = "{0}"
version = "0.1.0"
description = "The platform of {1}"

[platform]
toolchain = "{2}"

# The row: the system's triple, what the compiler is told, the object format,
# and the system its programs run on.
[[platform.define]]
triple        = "{1}"
clang-triple  = "{3}-unknown-none-elf"
object-format = "elf"
execution     = "{4}"

[[platform.provider]]
serves = ["{1}"]

[platform.build]
cflags = ["-ffreestanding"]

[platform.link]
driver = "compiler"

# What the platform provides for the target side; `false`: nothing yet.
[platform.layers]
"kernel-abi"       = false
"c-abi"            = false
"c++-abi"          = false
"compiler-runtime" = false
)", project.qualifiedName, triple, llvm, arch, os);
    if (auto written = mcpp::scaffold::write_text_file(root / "mcpp.toml", manifest); !written) {
        mcpp::ui::error(written.error());
        return 1;
    }
    if (auto written = mcpp::scaffold::write_text_file(root / ".gitignore", "target/\n.mcpp/\n"); !written) {
        mcpp::ui::error(written.error());
        return 1;
    }
    auto generated = mcpp::manifest::load(root / "mcpp.toml");
    if (!generated) {
        mcpp::ui::error(std::format("generated manifest validation failed: {}", generated.error().format()));
        return 1;
    }
    if (auto committed = tx.commit(); !committed) {
        mcpp::ui::error(committed.error());
        return 1;
    }
    return report_created(std::format("platform package {}, defining {},", project.qualifiedName, triple),
                          tx.final_path(), std::format("`cd {} && mcpp why platform` shows what it defines", project.directoryName));
}

} // namespace mcpp::scaffold
