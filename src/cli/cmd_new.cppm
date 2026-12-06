// mcpp.cli.cmd_new — CLI parsing + routing for `mcpp new`.
// Implementation lives in mcpp.scaffold.create.

export module mcpp.cli.cmd_new;

import std;
import mcpplibs.cmdline;

namespace mcpp::cli {

export int cmd_new(const mcpplibs::cmdline::ParsedArgs& parsed);

} // namespace mcpp::cli

module :private;

import mcpplibs.mwrap.libc;
import mcpp.scaffold;
import mcpp.scaffold.create;
import mcpp.scaffold.project_name;
import mcpp.ui;
import mcpp.diag;

namespace libc = mcpplibs::mwrap::libc::macros;

namespace mcpp::cli {

int cmd_new(const mcpplibs::cmdline::ParsedArgs& parsed) {
    // Discovery mode: `mcpp new --list-templates <pkg>[@ver]` — no project.
    if (auto lt = parsed.value("list-templates")) {
        auto spec = mcpp::scaffold::parse_template_spec(*lt);
        if (!spec) {
            mcpp::ui::error(spec.error().message);
            return 2;
        }
        if (spec->templateName) {
            mcpp::ui::error(
                "--list-templates expects only [ns.]name[@version], without :tname");
            return 2;
        }
        if (spec->legacyList) {
            mcpp::diag::warning("new", std::format(
                "trailing ':' list syntax is deprecated; use "
                "`mcpp new --list-templates {}`",
                lt->substr(0, lt->size() - 1)));
        }
        return mcpp::scaffold::list_package_templates(*spec);
    }

    std::string name = parsed.positional(0);
    if (name.empty()) {
        std::println(libc::stderr(), "error: `mcpp new` requires a package name (e.g. `mcpp new hello`)");
        return 2;
    }

    // Validate before parsing configuration, consulting an index, starting a
    // download, or creating even a staging directory.  A project name is both
    // a package identity and one portable directory component.
    auto project = mcpp::scaffold::validate_project_name(name);
    if (!project) {
        mcpp::ui::error(project.error().message);
        return 2;
    }

    // The version control of the new project: `--vcs`, else config.toml's
    // `[new] vcs`, else git (design 2026-11-27 §3.8).
    {
        mcpp::scaffold::VcsRequest vcs;
        auto valid = [](std::string_view v) { return v == "git" || v == "none"; };
        if (auto v = parsed.value("vcs")) {
            if (!valid(*v)) {
                mcpp::ui::error(std::format("--vcs '{}': expected git or none", *v));
                return 2;
            }
            vcs = {*v, mcpp::scaffold::VcsRequest::From::Command};
        } else if (auto m = mcpp::scaffold::machine_vcs()) {
            if (valid(*m)) vcs = {*m, mcpp::scaffold::VcsRequest::From::Machine};
            else mcpp::diag::warning("config", std::format(
                "ignoring [new] vcs = \"{}\" of config.toml: expected \"git\" or \"none\"", *m));
        }
        mcpp::scaffold::set_vcs_request(std::move(vcs));
    }

    // `--template` exact package SPEC:
    //   builtin registry (bin, lib; gui = transitional alias), else a
    //   package template: [ns.]pkg | [ns.]pkg:tmpl | [ns.]pkg@ver:tmpl.
    std::string tmpl = "bin";
    if (auto t = parsed.value("template")) tmpl = *t;
    if (tmpl == "gui") {
        mcpp::diag::warning("new", 
            "--template gui is deprecated; use `--template imgui` "
            "(the template then ships with — and version-tracks — the library)");
    }
    if (tmpl == "platform") return mcpp::scaffold::create_platform_project(*project);
    if (tmpl != "bin" && tmpl != "gui" && tmpl != "lib") {
        auto spec = mcpp::scaffold::parse_template_spec(tmpl);
        if (!spec) {
            mcpp::ui::error(spec.error().message);
            return 2;
        }
        if (spec->legacyList) {
            mcpp::diag::warning("new", std::format(
                "trailing ':' list syntax is deprecated; use "
                "`mcpp new --list-templates {}`",
                tmpl.substr(0, tmpl.size() - 1)));
            return mcpp::scaffold::list_package_templates(*spec);
        }
        return mcpp::scaffold::new_from_package_template(*project, *spec);
    }
    return mcpp::scaffold::create_builtin_project(
        *project, tmpl == "lib" ? mcpp::scaffold::builtin::lib
                  : tmpl == "gui" ? mcpp::scaffold::builtin::gui : mcpp::scaffold::builtin::bin);
}

} // namespace mcpp::cli

