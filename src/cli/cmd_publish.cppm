// mcpp.cli.cmd_publish — CLI parsing + routing for publish / pack /
// emit xpkg. Implementations live in mcpp.publish.pipeline and mcpp.pack.pipeline.

export module mcpp.cli.cmd_publish;

import std;
import mcpplibs.cmdline;

namespace mcpp::cli {

// `mcpp emit xpkg ...` — only one subcommand defined, so the action sits
// directly on the `emit xpkg` nested subcommand and receives its ParsedArgs.
export int cmd_emit_xpkg(const mcpplibs::cmdline::ParsedArgs& parsed);

export int cmd_publish(const mcpplibs::cmdline::ParsedArgs& parsed);

// `mcpp place-dlls --output <stamp> --depfile <d> <program> <dir>...`
// -- the edge that follows a Windows program's link when its plan has runtime
// search directories (mcpp.pack's `place_runtime_dlls`, SPEC-007 R4.3).
// Internal: only a generated build.ninja names it, and it runs on whatever
// host builds, because it reads the program's import table rather than asking
// a loader.
//
// The command line names no DLL. Which DLLs beside the program belong to
// another writer (a declared deploy, the toolchain's staged runtime) is
// decided below, from the program's directory, the stamp and the search
// directories, so that the command does not change when the plan's deploy set
// does (SPEC-007 R4.2/R4.3).
//
// The depfile names every DLL placed, so ninja runs the edge again when one of
// them changes in its directory; the stamp is the edge's only declared output,
// because the DLL names are not known when the graph is written, and it holds
// the names placed, one per line, for the next run.
export int cmd_place_dlls(const mcpplibs::cmdline::ParsedArgs& parsed);

export int cmd_pack(const mcpplibs::cmdline::ParsedArgs& parsed);

} // namespace mcpp::cli

module :private;

import mcpplibs.mwrap.libc;
import mcpp.build.advice;
import mcpp.build.prepare;   // profile_override_from_flags
import mcpp.build.progress;  // the build's report (build progress design 2026-09-29)
import mcpp.cli.selection;    // which members `pack` acts on, as `build` plans them
import mcpp.invocation;
import mcpp.log;
import nlohmann.json;
import mcpp.pack;
import mcpp.pack.library_pipeline;
import mcpp.pack.manifest_emit;     // packed_by: a directory `mcpp pack` wrote
import mcpp.pack.pipeline;
import mcpp.pack.route;
import mcpp.pack.subject;
import mcpp.ui.terminal;
import mcpp.project;          // resolve_member_dir, for `pack -p` (#734 E3)
import mcpp.manifest;
import mcpp.publish.pipeline;
import mcpp.pm.publisher;        // archived_files: what the archive carries
import mcpp.build.refusal;       // the reason token of a refusal
import mcpp.ui;
import mcpp.diag;
import mcpp.wire;
import mcpp.bmi_cache.maintenance;  // plan_work_dir: --list-formats and the pin check plan outside the project
import mcpp.pack.stage_tree;       // the built-in formats
import mcpp.toolchain.fingerprint;  // hash_string
import mcpp.toolchain.platform;     // host_arch: the static row of `--linkage static`
import mcpp.pack.compress;          // --compress
import mcpp.toolchain.triple;       // which --target values are images' rows
import mcpp.pack.distribution;      // --merge
import mcpplibs.os.platform;

namespace libc = mcpplibs::mwrap::libc::macros;

namespace mcpp::cli {

namespace {

// A refusal of `emit xpkg`: its reason recorded, its message said.
int refuse_emit(mcpp::build::refusal::Code code, const std::string& message) {
    mcpp::build::refusal::record(code);
    mcpp::ui::error(std::format("[{}] {}", mcpp::build::refusal::name(code), message));
    return 2;
}

// Whether an index takes `name` as a `package.name`: `<namespace>:<name>@<version>` names a package, so a
// name is letters, digits, `.`, `_`, `+` and `-`, beginning with a letter or a digit.
bool index_package_name(std::string_view name) {
    auto word = [](unsigned char c) { return std::isalnum(c) || c == '.' || c == '_' || c == '+' || c == '-'; };
    return !name.empty() && std::isalnum(static_cast<unsigned char>(name.front())) && std::ranges::all_of(name, word);
}

} // namespace

int cmd_emit_xpkg(const mcpplibs::cmdline::ParsedArgs& parsed) {
    // Each archive is its own `--package`: a word past one (a shell glob's
    // second file) would otherwise go undescribed.
    if (parsed.positional_count() > 0) {
        mcpp::ui::error(std::format("emit xpkg takes no argument '{}'; each archive is its own --package "
                                    "(--package a.zip --package b.zip)", parsed.positional(0)));
        return 2;
    }
    const auto name = std::string(parsed.option_or_empty("name").value());
    if (parsed.value("name") && !index_package_name(name)) {
        return refuse_emit(mcpp::build::refusal::Code::PackageNameForm,
                           std::format("--name '{}' is not a package name: letters, digits, '.', '_', '+' and '-', "
                                       "beginning with a letter or a digit", name));
    }
    // `--package`: the distribution description of packages `mcpp pack` wrote
    // (SPEC-014 §8), read from their mcpp-package.json.
    if (parsed.option("package")) {
        namespace d = mcpp::pack::distribution;
        std::vector<d::Asset> assets;
        std::error_code ec;
        auto made = d::work_directory("emit");
        if (!made) { mcpp::ui::error(made.error()); return 1; }
        const auto work = *made;
        for (auto const& p : parsed.option("package")->get().values) {
            const std::filesystem::path file{p};
            // An entry names a published file, which a directory is not.
            if (std::filesystem::is_directory(file, ec)) {
                mcpp::ui::error(std::format("--package {} is a directory; an index entry names the "
                                            "archive that is published (--pkg-format zip | tar)", p));
                std::filesystem::remove_all(work, ec);
                return 2;
            }
            auto root = d::unpack(file, work / std::to_string(assets.size()));
            if (!root) { mcpp::ui::error(root.error()); std::filesystem::remove_all(work, ec); return 2; }
            auto pkg = d::read(*root);
            if (!pkg) {
                // Named by the file the user gave, not the directory it was
                // unpacked into (design 2026-11-27 §10, G5).
                const bool described = std::filesystem::exists(*root / d::kFileName, ec);
                const auto writer = described ? std::nullopt : mcpp::pack::packed_by(*root / "mcpp.toml");
                std::filesystem::remove_all(work, ec);
                if (described) { mcpp::ui::error(pkg.error()); return 2; }
                if (writer)
                    return refuse_emit(mcpp::build::refusal::Code::PackageWithoutDescription, std::format(
                        "{} is a library package mcpp {} wrote, before a library package carried its "
                        "description (mcpp-package.json)\n  help: pack it again with this mcpp: "
                        "mcpp pack <target> --pkg-format tar", p, *writer));
                return refuse_emit(mcpp::build::refusal::Code::NotAPackageOfMcppPack, std::format(
                    "{} holds no mcpp-package.json: it is not a package `mcpp pack` wrote\n  help: "
                    "mcpp pack <target> --pkg-format tar writes one", p));
            }
            if (pkg->kind == "library" && !pkg->builtWithTree.empty()) {
                std::filesystem::remove_all(work, ec);
                return refuse_emit(mcpp::build::refusal::Code::PackageBuiltOutsideTheEcosystem, std::format(
                    "{} was built with the toolchain at {}: an index entry would promise an environment "
                    "its consumers cannot install\n  help: deliver it by `path` or `git`, or pack it "
                    "with a managed toolchain", p, pkg->builtWithTree));
            }
            assets.push_back({ file, std::move(*pkg), d::sha256_file(file), root->filename().string() });
        }
        std::filesystem::remove_all(work, ec);
        auto lua = d::xpkg_descriptor(assets, parsed.value("url").value_or(""), name);
        if (!lua) { mcpp::ui::error(lua.error()); return 2; }
        if (auto out = parsed.value("output")) {
            std::ofstream os(*out, std::ios::binary | std::ios::trunc);
            os << *lua;
            if (!os) { mcpp::ui::error(std::format("cannot write '{}'", *out)); return 1; }
            return 0;
        }
        mcpp::ui::document(*lua);
        return 0;
    }
    // A LIBRARY PACKAGE IS NOT A SOURCE TREE: its entry is written from its
    // archive (design 2026-11-27 §3.3.2).
    if (auto writer = mcpp::pack::packed_by(std::filesystem::current_path() / "mcpp.toml"))
        return refuse_emit(mcpp::build::refusal::Code::EmitInsideAPackage, std::format(
            "this directory is a library package written by mcpp pack (mcpp {}), not a source tree\n  help: "
            "mcpp emit xpkg --package <its archive> --url <where it is published>", *writer));
    return mcpp::publish::emit_xpkg_to(
        parsed.option_or_empty("version").value(),
        std::filesystem::path{parsed.option_or_empty("output").value()},
        parsed.option_or_empty("namespace").value(), name);
}

// WHAT A PACKAGE'S PLAN DECIDES ABOUT PUBLISHING IT. The package's graph is
// planned (nothing is built; its build program runs, as any plan's does) and
// two things a consumer would inherit are refused.
//
// A LIBRARY DOES NOT CHOOSE A SHARED PACKAGE'S RELEASE FOR ITS USERS (design
// 2026-11-10 supplement, T3). A library that pins one release of a package
// every consumer shares -- one that provides a target-side layer or a kernel
// ABI -- holds every project that uses it to that release.
//
// A BUILD PROGRAM READS ONLY WHAT THE ARCHIVE CARRIES (design 2026-11-21,
// build programs' inputs §3.4). A file its compile read outside the package's
// directory, or one HEAD does not track, is absent from the archive, and the
// consumer's copy of `build.mcpp` does not compile.
//
// A plan that cannot be made here leaves both to the consumers' builds, and
// says so.
// THE SHEET A PACKAGE STATES IS IN ITS ARCHIVE (design 2026-12-06 §4.6.1):
// `mcpp info <package> --agent-skill-doc` reads it from the payload a
// consumer fetches, so a stated file the archive does not carry would answer
// nothing there. A long one is said: an agent pays for every line it reads.
static int refuse_unpublished_sheet(const std::filesystem::path& root, const mcpp::manifest::Manifest& m) {
    const auto& stated = m.package.agentSkillDoc;
    if (stated.empty()) return 0;
    std::error_code ec;
    const auto file = root / std::filesystem::path(stated);
    if (!std::filesystem::is_regular_file(file, ec)) {
        mcpp::build::refusal::record(mcpp::build::refusal::Code::AgentSkillDocUnpublished);
        mcpp::ui::error(std::format(
            "[package] agent_skill_doc names '{}', and the package has no such file\n"
            "  help: write the sheet there, or state the file that is", stated));
        return 2;
    }
    if (auto archived = mcpp::pm::archived_files(root); archived && !archived->contains(
            std::filesystem::path(stated).lexically_normal().generic_string())) {
        mcpp::build::refusal::record(mcpp::build::refusal::Code::AgentSkillDocUnpublished);
        mcpp::ui::error(std::format(
            "[package] agent_skill_doc names '{}', which HEAD does not track, so the archive does not carry it\n"
            "  help: commit it", stated));
        return 2;
    }
    std::ifstream in(file, std::ios::binary);
    std::size_t lines = 0;
    for (std::string line; std::getline(in, line);) ++lines;
    if (lines > 300 && !m.package.agentSkillDocLines)
        mcpp::diag::warning("publish", std::format(
            "agent_skill_doc '{}' has {} lines, and an agent reads all of them; a sheet of at most 300 "
            "lines, or `agent_skill_doc = {{ path = \"{}\", lines = <n> }}`, costs less", stated, lines, stated));
    return 0;
}

static int refuse_before_publish(const std::filesystem::path& root) {
    auto m = mcpp::manifest::load(root / "mcpp.toml");
    if (!m) return 0;   // publish_one reports the manifest
    if (int rc = refuse_unpublished_sheet(root, *m); rc != 0) return rc;
    const bool library = m->targets.empty()
        ? !std::filesystem::exists(root / "src" / "main.cpp")
        : std::ranges::any_of(m->targets, [](auto const& t) {
              return t.kind == mcpp::manifest::Target::Library || t.kind == mcpp::manifest::Target::SharedLibrary;
          });
    const bool pins = library && !m->dependencies.empty();
    const bool program = std::filesystem::exists(root / "build.mcpp");
    if (!pins && !program) return 0;
    mcpp::build::BuildOverrides ov;
    ov.intent = mcpp::build::PrepareIntent::Describe;
    ov.project_root = root;
    ov.work_dir = mcpp::bmi_cache::plan_work_dir(
        mcpp::bmi_cache::PlanArea::PublishPlan,
        mcpp::toolchain::hash_string(root.lexically_normal().generic_string()), root);
    std::expected<mcpp::build::BuildContext, std::string> ctx = std::unexpected(std::string{});
    {
        mcpp::ui::terminal::StdoutToStderr narration;
        ctx = mcpp::build::prepare_build(/*print_fingerprint=*/false, /*includeDevDeps=*/false, {}, ov);
    }
    if (!ctx) {
        mcpp::diag::note("publish", std::format(
            "{} were not checked: its graph could not be planned here ({})",
            pins && program ? "the library's pins of shared packages and the files its build program reads"
                            : pins ? "the library's pins of shared packages" : "the files its build program reads",
            ctx.error().substr(0, ctx.error().find('\n'))));
        return 0;
    }
    if (pins && !ctx->sharedExactPins.empty()) {
        std::string lines;
        for (auto const& l : ctx->sharedExactPins) lines += "\n         " + l;
        mcpp::ui::error(std::format(
            "{} pins one release of a package every consumer shares:{}\n"
            "       A library that pins it holds every project that uses the library to that release.\n"
            "       State a range; a project that needs one release chooses it with `override = true`.",
            m->package.name, lines));
        return 2;
    }
    if (ctx->rootProgramReads.empty()) return 0;
    auto archived = mcpp::pm::archived_files(root);
    if (!archived) {
        mcpp::diag::note("publish", std::format("the files the build program reads were not compared with "
                                                "the archive: {}", archived.error()));
        return 0;
    }
    std::vector<std::string> outside, untracked;
    for (auto const& f : ctx->rootProgramReads) {
        const auto rel = f.lexically_normal().lexically_relative(root.lexically_normal());
        if (rel.empty() || *rel.begin() == "..") outside.push_back(f.generic_string());
        else if (!archived->contains(rel.generic_string())) untracked.push_back(rel.generic_string());
    }
    if (outside.empty() && untracked.empty()) return 0;
    std::string lines;
    for (auto const& f : outside) lines += std::format("\n         {} (outside the package)", f);
    for (auto const& f : untracked) lines += std::format("\n         {} (not tracked by HEAD)", f);
    mcpp::build::refusal::record(mcpp::build::refusal::Code::BuildProgramUnpublishedInput);
    mcpp::ui::error(std::format(
        "build.mcpp of {} reads files the package's archive does not carry:{}\n"
        "       A consumer's copy of build.mcpp would not compile. Move each file into the package and\n"
        "       commit it, or into a path package listed in [build-dependencies].",
        m->package.name, lines));
    return 2;
}

int cmd_publish(const mcpplibs::cmdline::ParsedArgs& parsed) {
    mcpp::publish::PublishRequest req;
    req.dryRun = parsed.is_flag_set("dry-run");
    req.allowDirty = parsed.is_flag_set("allow-dirty");
    req.tag = parsed.value("tag").value_or("");
    // The members `-p` and `--workspace` name, read as every command reads
    // them (mcpp#947): each is published as the package it is, into the
    // workspace's `target/dist`.
    const auto asked = mcpp::cli::member_request(parsed);
    if (asked.all || !asked.packages.empty() || !asked.excludes.empty()) {
        auto sel = mcpp::cli::select_members(asked);
        if (!sel) { mcpp::ui::error(sel.error()); return 2; }
        if (!*sel) { mcpp::ui::error("-p and --workspace name members of a workspace, and this directory is not in one"); return 2; }
        req.workspaceRoot = (*sel)->root;
        req.members = (*sel)->members;
        for (auto const& member : req.members)
            if (int rc = refuse_before_publish(req.workspaceRoot / member); rc != 0) return rc;
    } else if (auto root = mcpp::project::find_manifest_root(std::filesystem::current_path())) {
        if (int rc = refuse_before_publish(*root); rc != 0) return rc;
    }
    return mcpp::publish::publish_package(req);
}

int cmd_place_dlls(const mcpplibs::cmdline::ParsedArgs& parsed) {
    const std::filesystem::path stamp{parsed.option_or_empty("output").value()};
    const std::filesystem::path depfile{parsed.option_or_empty("depfile").value()};
    if (stamp.empty() || depfile.empty() || parsed.positional_count() < 1) {
        std::println(libc::stderr(),
            "error: place-dlls requires --output, --depfile and a program");
        return 2;
    }
    const std::filesystem::path program{parsed.positional(0)};
    std::vector<std::filesystem::path> dirs;
    for (std::size_t i = 1; i < parsed.positional_count(); ++i)
        dirs.emplace_back(parsed.positional(i));

    // What the previous run placed, recorded in the stamp itself: those copies
    // are this edge's, not the program's, and resolve again from their
    // directories (see `place_runtime_dlls`).
    std::vector<std::string> placedBefore;
    {
        std::ifstream prev(stamp);
        for (std::string line; std::getline(prev, line);)
            if (!line.empty()) placedBefore.push_back(line);
    }
    // ONE DESTINATION, ONE WRITER (SPEC-007 R4.3, #723). A DLL already beside
    // the program that this edge did not place, and that a runtime search
    // directory also offers, is another writer's: a declared deploy or the
    // toolchain's staged runtime, both completed before the link this edge
    // follows. It is never overwritten; `place_runtime_dlls` compares it with
    // the directory's copy and warns on a difference. A DLL only the
    // program's directory holds (a library the project built there) is not
    // one this edge could write, and stays an ordinary member of the closure.
    // Decided here, from the directories, so the edge's command does not
    // change when the plan's deploy set does.
    std::vector<std::string> placedByOthers;
    {
        std::error_code dirEc;
        const auto here = program.has_parent_path() ? program.parent_path()
                                                    : std::filesystem::path(".");
        for (auto const& e : std::filesystem::directory_iterator(here, dirEc)) {
            if (!e.is_regular_file(dirEc)) continue;
            auto ext = e.path().extension().string();
            std::ranges::transform(ext, ext.begin(),
                [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (ext != ".dll") continue;
            const auto name = e.path().filename().string();
            if (std::ranges::find(placedBefore, name) != placedBefore.end()) continue;
            const bool offered = std::ranges::any_of(dirs, [&](auto const& d) {
                std::error_code fe;
                return std::filesystem::is_regular_file(d / name, fe);
            });
            if (offered) placedByOthers.push_back(name);
        }
    }
    // The rule the plan's resolver applied to the MSVC C++ runtime's names
    // (mcpp.build.runtime_placement), and the toolset's runtime directory. A
    // graph written before these options existed passes neither, and gets
    // the search-order placement it was written for.
    mcpp::pack::RuntimeCrtRule crtRule;
    if (auto v = parsed.option_or_empty("crt").value(); !v.empty()) crtRule.policy = v;
    if (auto v = parsed.option_or_empty("toolset-crt").value(); !v.empty())
        crtRule.toolsetCrtDir = std::filesystem::path{v};
    auto placed = mcpp::pack::place_runtime_dlls(program, dirs, placedBefore, placedByOthers,
                                                 crtRule);
    if (!placed) {
        std::println(libc::stderr(), "error: {}", placed.error().message);
        return 1;
    }
    // What the placement has to say on success goes to the edge-advice
    // channel (mcpp.build.advice), which mcpp reports after a successful
    // build without `-v`; printed here, it reached nobody (WS3).
    {
        std::vector<mcpp::build::advice::Line> lines;
        for (auto const& n : placed->notes)
            lines.push_back({mcpp::build::advice::Kind::Note, n});
        for (auto const& w : placed->warnings)
            lines.push_back({mcpp::build::advice::Kind::Warning, w});
        mcpp::build::advice::write(stamp, lines);
    }

    // The depfile syntax ninja reads (`deps = gcc`): a space and `#` are
    // escaped with a backslash, and `$` is doubled.
    auto dep_word = [](const std::filesystem::path& p) {
        std::string out;
        for (char c : p.generic_string()) {
            if (c == ' ' || c == '#') out.push_back('\\');
            if (c == '$') out.push_back('$');
            out.push_back(c);
        }
        return out;
    };
    std::error_code ec;
    if (depfile.has_parent_path())
        std::filesystem::create_directories(depfile.parent_path(), ec);
    {
        std::ofstream d(depfile, std::ios::trunc);
        d << dep_word(stamp) << ':';
        for (auto const& src : placed->sources) d << " \\\n  " << dep_word(src);
        d << '\n';
        if (!d) {
            std::println(libc::stderr(), "error: cannot write '{}'", depfile.string());
            return 1;
        }
    }
    std::ofstream st(stamp, std::ios::trunc);
    for (auto const& n : placed->names) st << n << '\n';
    if (!st) {
        std::println(libc::stderr(), "error: cannot write '{}'", stamp.string());
        return 1;
    }
    return 0;
}

namespace {

// THE PACKAGE FORMAT IS `--pkg-format`. `--format` names the output encoding
// of a reporting command everywhere else in mcpp (`self env --format json`),
// and `mcpp pack`'s machine output is `--message-format`; pack's own
// `--format` is accepted as the earlier spelling and says so.
// The words of a comma-separated value (`tar,okb`, `linux,macos-aarch64`),
// empty words dropped.
std::vector<std::string> split_list(std::string_view v) {
    std::vector<std::string> out;
    std::size_t at = 0;
    while (at <= v.size()) {
        auto comma = v.find(',', at);
        if (comma == std::string_view::npos) comma = v.size();
        if (comma > at) out.emplace_back(v.substr(at, comma - at));
        at = comma + 1;
    }
    return out;
}

// Where a pack of several packages runs: where any of them does.
void unite_runs_on(mcpp::pack::PackOutcome& into, const mcpp::pack::PackOutcome& from) {
    auto add = [](std::vector<std::string>& to, std::vector<std::string> const& pairs) {
        for (auto const& p : pairs)
            if (std::ranges::find(to, p) == to.end()) to.push_back(p);
    };
    add(into.runsOnSelf, from.runsOnSelf);
    for (auto const& [runner, pairs] : from.runsOnWith) add(into.runsOnWith[runner], pairs);
}

std::optional<std::string> pack_format_option(const mcpplibs::cmdline::ParsedArgs& parsed) {
    auto pkg = parsed.value("pkg-format");
    auto old = parsed.value("format");
    // Said once per command, however often the value is read.
    static bool warned = false;
    if (old && !std::exchange(warned, true)) {
        if (pkg && *pkg != *old) {
            mcpp::diag::warning("publish", std::format(
                "--format '{}' and --pkg-format '{}' disagree; --pkg-format is used", *old, *pkg));
        } else if (!pkg) {
            mcpp::diag::warning("publish", "`mcpp pack --format` is the earlier spelling of --pkg-format, "
                              "the package format; --format names an output encoding elsewhere");
        }
    }
    return pkg ? pkg : old;
}

int cmd_pack_body(const mcpplibs::cmdline::ParsedArgs& parsed,
                  mcpp::pack::PackOutcome* report,
                  mcpp::pack::LibraryPackReport* libraryReport,
                  bool* libraryRoute);

} // namespace

// `mcpp pack --message-format json` (#649 E9).
//
// ONE ENVELOPE ON STDOUT, AND EVERYTHING ELSE ON STDERR. `--format` names the
// PACKAGE format on this command, so machine output is asked for the way
// `mcpp test` asks for it, and the document is printed after the command has
// finished, alone: planning, building and packing narrate, and so do the
// programs they start, which is why the whole run is under `StdoutToStderr`,
// as `emit build-database`'s planning is.
//
// `data.artifacts` holds what the human `Packed` lines name, as absolute paths:
// the archive or tree of a built-in format, the terminal outputs of a
// dispatched one, or the library package. A leg is a `targets` entry of the
// artifact it went into, not an artifact of its own.
// `mcpp pack --list-formats` (design 2026-10-26 §5.6): the formats `--format`
// accepts here -- the engine's own (`tar`, `dir`) and each one a package of
// the resolved graph declares with `mcpp::provides_pack_format`, with the
// packages that provide it -- as the `mcpp.pack.formats` envelope. A plan
// that describes (PrepareIntent::Describe) in a directory of the mcpp home, as `emit
// build-database` plans: the build programs run, because they are what
// declares a format, and nothing is written into the project. The plan is
// the target's the pack would build (`--target`, the last when repeated, as
// the pack takes it): a platform's plugin declares its formats for its own
// targets (`okb` of `<arch>-openkal`), and the host's plan lists none of them.
int cmd_pack_list_formats(const mcpplibs::cmdline::ParsedArgs& parsed) {
    auto root = mcpp::project::find_manifest_root(std::filesystem::current_path());
    if (!root) {
        mcpp::ui::error(mcpp::project::no_project_message());
        return 2;
    }
    mcpp::build::BuildOverrides ov;
    ov.profile = mcpp::build::profile_override_from_flags(
        parsed.value("profile").value_or(""),
        parsed.is_flag_set("release"), parsed.is_flag_set("dev"));
    if (auto v = parsed.value("features")) ov.features = *v;
    if (auto o = parsed.option("target"); o && !o->get().values.empty())
        ov.target_triple = o->get().values.back();
    ov.intent = mcpp::build::PrepareIntent::Describe;
    ov.work_dir = mcpp::bmi_cache::plan_work_dir(
        mcpp::bmi_cache::PlanArea::PackFormats,
        mcpp::toolchain::hash_string(root->lexically_normal().generic_string()), *root);
    if (auto v = parsed.value("from")) {
        auto subject = mcpp::pack::resolve_pack_subject(*v, ov.target_triple);
        if (!subject) {
            mcpp::ui::error(subject.error());
            return 2;
        }
        if (auto r = mcpp::pack::apply_subject(*subject, ov); !r) { mcpp::ui::error(r.error()); return 2; }
    }
    std::expected<mcpp::build::BuildContext, std::string> ctx = std::unexpected(std::string{});
    {
        mcpp::ui::terminal::StdoutToStderr narration;
        ctx = mcpp::build::prepare_build(/*print_fingerprint=*/false, /*includeDevDeps=*/false,
                                         {}, ov);
    }
    using mcpp::wire::Effect;
    mcpp::wire::Envelope env{.kind = "mcpp.pack.formats",
                             .effects = {Effect::InitMcppHome, Effect::ReadProject,
                                         Effect::WriteGlobalCache, Effect::ExecBuildScript}};
    if (!ctx) {
        env.data = nullptr;
        env.diagnostics.push_back({"MCPP_PACK_FORMATS_PLAN_FAILED", mcpp::wire::Severity::Error,
                                   ctx.error()});
        mcpp::wire::emit(env);
        return 1;
    }
    nlohmann::json formats = nlohmann::json::array();
    for (auto b : mcpp::pack::kBuiltinPackFormats)
        formats.push_back({{"name", std::string(b)}, {"builtin", true},
                           {"providers", nlohmann::json::array()}});
    for (auto const& f : ctx->plan.providedPackFormats) {
        if (mcpp::pack::is_builtin_pack_format(f)) continue;
        nlohmann::json providers = nlohmann::json::array();
        if (auto it = ctx->packFormatProviders.find(f); it != ctx->packFormatProviders.end())
            for (auto const& p : it->second) providers.push_back(p);
        formats.push_back({{"name", f}, {"builtin", false}, {"providers", std::move(providers)}});
    }
    env.data = {{"formats", std::move(formats)}};
    mcpp::wire::emit(env);
    return 0;
}

int cmd_pack(const mcpplibs::cmdline::ParsedArgs& parsed) {
    if (parsed.is_flag_set("list-formats")) return cmd_pack_list_formats(parsed);
    std::string messageFormat = "human";
    if (auto mf = parsed.value("message-format")) messageFormat = *mf;
    if (messageFormat != "human" && messageFormat != "json") {
        mcpp::ui::error(std::format("unknown --message-format '{}' (human|json)",
                                    messageFormat));
        return 2;
    }
    if (messageFormat == "human") {
        // The build is reported as `mcpp build` reports it; `Finished` closes
        // the report before the pack's own lines.
        mcpp::build::progress::open(mcpp::log::is_verbose());
        return cmd_pack_body(parsed, nullptr, nullptr, nullptr);
    }

    mcpp::pack::PackOutcome outcome;
    mcpp::pack::LibraryPackReport library;
    bool libraryRoute = false;
    // mcpp's own errors are the envelope's diagnostics, each located where
    // its message says (design 2026-10-26 §5.6).
    std::vector<std::string> errors;
    mcpp::ui::set_error_observer([&errors](std::string_view m) { errors.emplace_back(m); });
    int rc = 0;
    {
        mcpp::ui::terminal::StdoutToStderr narration;
        rc = cmd_pack_body(parsed, &outcome, &library, &libraryRoute);
    }
    mcpp::ui::set_error_observer({});

    using mcpp::wire::Effect;
    std::vector<Effect> effects{Effect::ReadProject, Effect::WriteProject,
                                Effect::WriteGlobalCache};
    if (outcome.ranBuildPrograms) effects.push_back(Effect::ExecBuildScript);
    mcpp::wire::Envelope env{ .kind = "mcpp.pack", .effects = std::move(effects) };
    if (rc != 0) {
        env.data = nullptr;
        env.diagnostics.push_back({"MCPP_PACK_FAILED", mcpp::wire::Severity::Error,
            "mcpp pack did not produce a package; the reason is on standard error"});
        for (auto& e : errors)
            env.diagnostics.push_back({"MCPP_PACK_FAILED", mcpp::wire::Severity::Error, std::move(e)});
        // A pack of several members names each member that failed, which the
        // code above cannot: the others may have been packed.
        if (outcome.members.size() > 1)
            for (auto const& m : outcome.members)
                if (m.rc != 0)
                    env.diagnostics.push_back({"MCPP_PACK_FAILED", mcpp::wire::Severity::Error,
                        std::format("mcpp pack did not produce a package for member '{}'; "
                                    "the reason is on standard error", m.name)});
        mcpp::wire::emit(env);
        return rc;
    }

    auto artifact_json = [](const std::filesystem::path& p, std::string const& format,
                            std::vector<std::string> const& targets) {
        std::error_code ec;
        nlohmann::json t = nlohmann::json::array();
        for (auto const& x : targets) t.push_back(x);
        const bool dir = std::filesystem::is_directory(p, ec);
        return nlohmann::json{
            {"path", std::filesystem::absolute(p, ec).lexically_normal().string()},
            {"type", dir ? "directory" : "file"},
            {"format", format},
            {"targets", std::move(t)},
            // SPEC-014 §9: the digest of a file, which a release publishes.
            {"sha256", dir ? nlohmann::json(nullptr)
                           : nlohmann::json(mcpp::pack::distribution::sha256_file(p))},
        };
    };
    nlohmann::json artifacts = nlohmann::json::array();
    nlohmann::json stage = nullptr;
    nlohmann::json stages = nullptr;
    if (libraryRoute) {
        // The report carries the format the pass resolved: `--pkg-format` /
        // `[pack] format`, or the built-in default. Never re-read from flags.
        const auto fmt = library.format.empty() ? std::string("tar") : library.format;
        if (library.artifacts.empty() && !library.artifact.empty())
            library.artifacts.push_back(library.artifact);
        for (auto const& a : library.artifacts)
            artifacts.push_back(artifact_json(a, fmt, library.targets));
    } else if (outcome.members.size() > 1) {
        // Several members (member selection design 2026-09-30, K1). Fields are
        // added and none is redefined (docs/50 §7): every member's artifacts
        // are listed, each naming its member, and `stage`, which names one
        // tree, stays null while `stages` names one per member.
        stages = nlohmann::json::array();
        for (auto const& m : outcome.members) {
            for (auto const& a : m.artifacts) {
                auto j = artifact_json(a, m.format, m.targets);
                j["member"] = m.name;
                artifacts.push_back(std::move(j));
            }
            if (!m.stageDir.empty())
                stages.push_back(nlohmann::json{
                    {"member", m.name},
                    {"dir", m.stageDir.lexically_normal().string()},
                    {"manifest", m.stageManifest.lexically_normal().string()},
                    {"closure", m.closure},
                });
        }
    } else {
        for (std::size_t i = 0; i < outcome.artifacts.size(); ++i)
            artifacts.push_back(artifact_json(outcome.artifacts[i], outcome.format,
                i < outcome.artifactTargets.size() ? outcome.artifactTargets[i] : outcome.targets));
        if (!outcome.stageDir.empty())
            stage = nlohmann::json{
                {"dir", outcome.stageDir.lexically_normal().string()},
                {"manifest", outcome.stageManifest.lexically_normal().string()},
                {"closure", outcome.closure},
            };
    }
    env.data = nlohmann::json{{"artifacts", std::move(artifacts)}, {"stage", std::move(stage)}};
    if (!stages.is_null()) env.data["stages"] = std::move(stages);
    // The three axes and the legs the package was made with (SPEC-014 §9).
    if (!libraryRoute) {
        auto const& first = outcome.members.empty() ? mcpp::pack::PackOutcome::Member{}
                                                    : outcome.members.front();
        env.data["linkage"]   = outcome.linkage.empty() ? first.linkage : outcome.linkage;
        env.data["mode"]      = outcome.mode.empty() ? first.mode : outcome.mode;
        env.data["pkgFormat"] = outcome.format;
        env.data["legs"]      = outcome.targets;
        env.data["systems"]   = outcome.systems;
        // Every container, the first being `pkgFormat`, and where the package
        // runs (design 2026-10-29 §3.5, §4.4): added fields, none redefined.
        env.data["pkgFormats"] = outcome.formats.empty() ? std::vector<std::string>{ outcome.format }
                                                         : outcome.formats;
        nlohmann::json with = nlohmann::json::object();
        for (auto const& [runner, pairs] : outcome.runsOnWith) with[runner] = pairs;
        env.data["runsOn"] = nlohmann::json{{"self", outcome.runsOnSelf}, {"with", std::move(with)}};
    }
    mcpp::wire::emit(env);
    return 0;
}

namespace {

// The members `mcpp pack` packs, from the selectors of its command line (member
// selection design 2026-09-30, K1).
//
// A command without a selector acts on the package of its directory, as it
// always has, and so does a selection of one member: `-p X` packs X as if the
// command ran in X's directory, which is what the command does. Several members
// are planned and built once, each in its own stage. For `pack`, "every member"
// means every member with a program target to pack: `--workspace` skips a member
// that has none, and `-p` names a member that has none in a refusal.
struct PackMembers {
    // Set when several members are packed; null for one, which is the package of
    // the directory the command runs in, entered when `-p` named it.
    std::optional<mcpp::pack::MemberPack> several;
    int                                   rc = 0;   // non-zero: refused, and reported
};

PackMembers pack_members(const mcpplibs::cmdline::ParsedArgs& parsed) {
    PackMembers out;
    const auto request = mcpp::cli::member_request(parsed);
    auto selection = mcpp::cli::select_members(request);
    if (!selection) {
        mcpp::ui::error(selection.error());
        out.rc = 2;
        return out;
    }
    if (!*selection) {
        // Outside a workspace there is nothing for `-p` to name.
        if (!request.packages.empty()) {
            auto root = mcpp::project::find_manifest_root(std::filesystem::current_path());
            if (!root) {
                mcpp::ui::error("-p needs a workspace; no mcpp.toml was found here or above");
            } else if (auto rm = mcpp::manifest::load(*root / "mcpp.toml"); !rm) {
                mcpp::ui::error(rm.error().format());
            } else {
                mcpp::ui::error(std::format("-p {}: {} is not a workspace",
                                            request.packages.front(), root->string()));
            }
            out.rc = 2;
        }
        return out;
    }
    const auto& sel = **selection;
    const bool selected = request.all || !request.packages.empty() || !request.excludes.empty();
    if (!selected) return out;

    // The members with a program to pack.
    auto ws = mcpp::manifest::load(sel.root / "mcpp.toml");
    if (!ws) {
        mcpp::ui::error(ws.error().format());
        out.rc = 2;
        return out;
    }
    std::vector<std::string> packable;
    for (auto const& mp : sel.members) {
        auto mm = mcpp::project::load_member_manifest(*ws, sel.root, mp);
        if (!mm) {
            mcpp::ui::error(mm.error());
            out.rc = 2;
            return out;
        }
        if (std::ranges::any_of(mm->targets, [](auto const& t) { return t.is_program(); })) {
            packable.push_back(mp);
            continue;
        }
        // One member named is packed as it always was, a library package
        // included; with several, a member that has no program is skipped when
        // the selection is every member, and refused by name when `-p` named it.
        if (sel.members.size() == 1) packable.push_back(mp);
        else if (sel.whole)
            mcpp::ui::info("Skipping", std::format(
                "{}: no program target to pack", mm->package.name));
        else {
            mcpp::ui::error(std::format(
                "member '{}' has no program target to pack: `mcpp pack` over several members "
                "packs programs.\n  Pack it alone with `-p {}`, or leave it out.",
                mm->package.name, mp));
            out.rc = 2;
            return out;
        }
    }
    if (packable.empty()) {
        mcpp::ui::error("no workspace member has a program target to pack");
        out.rc = 2;
        return out;
    }

    if (packable.size() == 1) {
        // One member: the package of its directory, as if the command ran there.
        // A relative `--output` keeps meaning the directory the user typed it in
        // (the caller resolves it before this changes the directory).
        std::error_code ec;
        std::filesystem::current_path(sel.root / packable.front(), ec);
        if (ec) {
            mcpp::ui::error(std::format("-p {}: cannot enter {}: {}", packable.front(),
                                        (sel.root / packable.front()).string(), ec.message()));
            out.rc = 2;
        }
        return out;
    }
    auto groups = mcpp::cli::workspace_groups(sel.root, packable, {});
    if (!groups) {
        mcpp::ui::error(groups.error());
        out.rc = 2;
        return out;
    }
    out.several = mcpp::pack::MemberPack{sel.root, std::move(*groups), {}, packable};
    return out;
}

int cmd_pack_body(const mcpplibs::cmdline::ParsedArgs& parsed,
                  mcpp::pack::PackOutcome* report,
                  mcpp::pack::LibraryPackReport* libraryReport,
                  bool* libraryRoute) {
    // `-p <member>` (#734 E3): the member is resolved by the resolver every
    // other `-p` uses, and the pack then runs in its directory, so the result
    // is by construction the one `mcpp pack` in that directory produces. A
    // relative `--output` keeps meaning the directory the user typed it in.
    std::optional<std::filesystem::path> typedOutput;
    if (auto v = parsed.value("output")) typedOutput = std::filesystem::absolute(*v);
    const auto startedIn = std::filesystem::current_path();
    // `--from <package>@<version>` (SPEC-014 §4.9): a library of an index,
    // resolved as a consumer resolves it, in place of the project's package.
    std::optional<mcpp::pack::PackSubject> subject;
    if (auto v = parsed.value("from")) {
        for (std::string_view other : {"package", "workspace", "exclude", "merge"})
            if (parsed.option(other) || parsed.is_flag_set(other)) {
                mcpp::ui::error(std::format("--from packs a library of an index, and --{} names the project's "
                                            "packages.\n  use: mcpp pack --from <package>@<version>", other));
                return 2;
            }
        if (v->find('@') == std::string::npos) {
            mcpp::ui::error(std::format("--from takes <package>@<version>, and '{0}' states no version\n"
                                        "  use: --from {0}@<version>", *v));
            return 2;
        }
        // For the first target asked for: a package need not exist for this machine's system.
        std::string target;
        if (auto o = parsed.option("target"); o && !o->get().values.empty()
            && mcpp::toolchain::triple::parse(o->get().values.front()))
            target = o->get().values.front();
        auto resolved = mcpp::pack::resolve_pack_subject(*v, target);
        if (!resolved) {
            mcpp::ui::error(resolved.error());
            return 1;
        }
        subject = std::move(*resolved);
    }
    auto members = subject ? PackMembers{} : pack_members(parsed);
    if (members.rc != 0) return members.rc;
    std::optional<std::filesystem::path> outputFromUser;
    if (typedOutput && std::filesystem::current_path() != startedIn)
        outputFromUser = typedOutput;
    // ─── Resolve mode ────────────────────────────────────────────────
    mcpp::pack::Options opts;
    bool modeFromUser = false;
    if (auto v = parsed.value("mode")) {
        auto m = mcpp::pack::parse_mode(*v);
        if (!m) {
            mcpp::ui::error(std::format(
                "invalid --mode '{}'; expected: system | vendored | self-contained | static "
                "(aliases: bundle-project=vendored, bundle-all=self-contained)", *v));
            return 2;
        }
        opts.mode = *m;
        modeFromUser = true;
    }
    // THE VALUE IS NOT VALIDATED HERE, AND THAT IS THE CHANGE.
    //
    // `tar` and `dir` are the archive shapes the engine owns. Everything else
    // is a name a package provides, and which names those are is a property of
    // the RESOLVED GRAPH -- so a refusal written here could only compare
    // against a constant, which is exactly the coupling this whole mechanism
    // exists to remove. The refusal moves to `build_and_pack`, after build
    // programs have declared what they provide and before anything is
    // compiled, where it can name what IS available instead of a fixed list.
    // THE PROJECT'S DEFAULTS OF THE THREE AXES (`[pack]`, SPEC-014 §1), read
    // from the package this command packs; a flag states over each.
    mcpp::manifest::PackConfig packCfg;
    std::string projectTarget;   // `[build] target`: the project's own default triple
    if (subject) {
        packCfg = subject->manifest->packConfig;
        projectTarget = subject->manifest->buildConfig.target;
    } else if (auto root = mcpp::project::find_manifest_root(std::filesystem::current_path())) {
        if (auto eff = mcpp::project::load_effective_manifest(*root)) {
            packCfg = eff->manifest.packConfig;
            projectTarget = eff->manifest.buildConfig.target;
        }
    }
    if (parsed.option("merge")) {
        std::vector<std::string> inputs;
        for (auto const& v : parsed.option("merge")->get().values) {
            std::size_t at = 0;
            while (at <= v.size()) {
                auto comma = v.find(',', at);
                if (comma == std::string::npos) comma = v.size();
                if (comma > at) inputs.push_back(v.substr(at, comma - at));
                at = comma + 1;
            }
        }
        mcpp::pack::distribution::MergeRequest req;
        for (auto const& i : inputs) req.inputs.emplace_back(i);
        if (auto v = parsed.value("output")) req.output = *v;
        if (auto f = pack_format_option(parsed)) req.format = *f;
        else if (!packCfg.format.empty()) req.format = packCfg.format.front();
        // Only the flag's compression is the command's (a project's `[pack]
        // compress` describes that project's packs, not a merge of packages);
        // `merge` decides the container and refuses a compression that does
        // not fit it.
        if (auto text = parsed.value("compress")) {
            auto c = mcpp::pack::compress::parse(*text);
            if (!c) { mcpp::ui::error(std::format("--compress: {}", c.error())); return 2; }
            req.compression = *c;
        }
        auto merged = mcpp::pack::distribution::merge(req);
        if (!merged) { mcpp::ui::error(merged.error()); return 1; }
        mcpp::ui::status("Packed", merged->string());
        if (report) {
            report->rc = 0;
            report->artifacts.push_back(*merged);
            std::error_code mec;
            const auto name = merged->filename().string();
            report->format = std::filesystem::is_directory(*merged, mec) ? std::string("dir")
                           : name.ends_with(".zip") ? std::string("zip") : std::string("tar");
            // What the merged package says of itself.
            if (auto work = mcpp::pack::distribution::work_directory("merged")) {
                if (auto root = mcpp::pack::distribution::unpack(*merged, *work / "tree"))
                    if (auto pkg = mcpp::pack::distribution::read(*root)) {
                        report->targets = pkg->legs;
                        report->systems = pkg->systems;
                        report->linkage = pkg->linkage;
                        report->mode    = pkg->mode;
                    }
                std::filesystem::remove_all(*work, mec);
            }
        }
        return 0;
    }

    // `--pkg-format` OR `[pack] format`: one format, or a list of the
    // containers of one staged tree (design 2026-10-29 §4.6) -- `tar`, `zip`
    // and a provider's format -- each written from the one build.
    std::vector<std::string> formatList;
    bool formatFromFlag = false;
    if (auto v = pack_format_option(parsed)) {
        formatFromFlag = true;
        if (v->empty()) {
            mcpp::ui::error("--pkg-format needs a value: tar | zip | dir | single-file | polyglot | a "
                            "format the resolved graph provides, or a list of containers (tar,okb)");
            return 2;
        }
        formatList = split_list(*v);
    } else {
        for (auto const& f : packCfg.format)
            for (auto& w : split_list(f)) formatList.push_back(std::move(w));
    }
    {
        std::vector<std::string> once;
        for (auto& f : formatList)
            if (std::ranges::find(once, f) == once.end()) once.push_back(std::move(f));
        formatList = std::move(once);
    }
    if (formatList.size() > 1) {
        for (auto const& f : formatList)
            if (f == "dir" || f == "single-file" || f == "polyglot") {
                mcpp::ui::error(std::format(
                    "--pkg-format lists the containers of one staged tree (tar, zip, a provider's "
                    "format), and {} is not one: {}.\n  use: --pkg-format {} alone",
                    f, f == "dir" ? "it is the staged tree itself"
                       : f == "polyglot" ? "it carries the programs of several systems in one file"
                       : "it carries the tree in a program",
                    f));
                return 2;
            }
        if (auto o = parsed.value("output"); o && !mcpp::pack::output_names_directory(*o)) {
            mcpp::ui::error(std::format(
                "--pkg-format names {} containers, and --output names one file.\n"
                "  use: -o <directory>/ (each container under its own name)", formatList.size()));
            return 2;
        }
        opts.formats = formatList;
    }
    std::string formatText = formatList.empty() ? std::string() : formatList.front();
    if (!formatText.empty()) {
        opts.formatStated = true;
        if (formatText == "tar")              opts.format = mcpp::pack::Format::Tar;
        else if (formatText == "dir")         opts.format = mcpp::pack::Format::Dir;
        else if (formatText == "zip")         opts.format = mcpp::pack::Format::Zip;
        else if (formatText == "single-file") opts.format = mcpp::pack::Format::SingleFile;
        else if (formatText == "polyglot") {
            // The single files of an image's legs and systems, in one file
            // (SPEC-014 §5.3): every system unless `--systems` says which.
            opts.format   = mcpp::pack::Format::SingleFile;
            opts.polyglot = true;
        } else {
            opts.format     = mcpp::pack::Format::Dispatched;
            opts.formatName = formatText;
        }
    }
    if (auto v = parsed.value("output")) opts.output = outputFromUser ? outputFromUser->string() : *v;
    // WHERE NOTHING STATES THE CONTAINER, THE NAME GIVEN TO THE ARCHIVE DOES (SPEC-014 §1.3): it is unpacked by what
    // its name says. A library's leg of Windows, written under `-o lib.tar.gz`, was a zip that nothing unpacked.
    const auto named = opts.output.filename().string();
    const auto namedTar = mcpp::pack::compress::tar_algorithm(named);
    if (formatText.empty() && (namedTar || named.ends_with(".zip"))) {
        opts.format = namedTar ? mcpp::pack::Format::Tar : mcpp::pack::Format::Zip;
        opts.formatStated = true;
    }

    // ─── Linkage, compression, universal, systems, signer ────────────
    {
        // One form, or a library's two (`static,shared`).
        std::vector<std::string> forms = packCfg.linkage;
        if (auto v = parsed.value("linkage")) forms = split_list(*v);
        for (auto const& linkage : forms) {
            if (linkage != "static" && linkage != "shared") {
                mcpp::ui::error(std::format("invalid --linkage '{}'; expected: static | shared",
                                            linkage));
                return 2;
            }
            const auto form = linkage == "static" ? mcpp::pack::Linkage::Static : mcpp::pack::Linkage::Shared;
            if (std::ranges::find(opts.libraryForms, form) == opts.libraryForms.end())
                opts.libraryForms.push_back(form);
        }
        if (opts.libraryForms.size() == 1) opts.linkage = opts.libraryForms.front();
        // `--mode static` IS `--linkage static --mode self-contained` (SPEC-014
        // §1): the program carries its libraries, and the machine provides
        // nothing.
        if (opts.mode == mcpp::pack::Mode::Static) {
            if (opts.linkage == mcpp::pack::Linkage::Shared) {
                mcpp::ui::error("--mode static is --linkage static --mode self-contained; "
                                "--linkage shared contradicts it.\n"
                                "  use: --linkage shared --mode self-contained");
                return 2;
            }
            opts.linkage = mcpp::pack::Linkage::Static;
        }
        // `--compress` states the container's compression; `[pack] compress`
        // is the project's default, which a container it does not fit (a
        // directory, a zip given zstd, a single file given xz) leaves aside.
        const auto compressFlag = parsed.value("compress");
        std::string compressText = compressFlag.value_or(packCfg.compress);
        if (!compressText.empty()) {
            auto c = mcpp::pack::compress::parse(compressText);
            if (!c) {
                mcpp::ui::error(std::format("{}: {}", compressFlag ? "--compress" : "[pack] compress",
                                            c.error()));
                return 2;
            }
            opts.compression = *c;
            opts.compressionFromFlag = compressFlag.has_value();
        } else if (namedTar && opts.format == mcpp::pack::Format::Tar) {
            opts.compression.algorithm = *namedTar;
        }
        using mcpp::pack::compress::Algorithm;
        const auto alg = opts.compression.algorithm;
        // A list's compression is its engine containers' (design 2026-10-29
        // §4.6): checked against those, the provider's formats aside.
        const bool listsEngine = std::ranges::any_of(formatList, [](std::string const& f) {
            return f == "tar" || f == "zip"; });
        const bool listsZip = std::ranges::find(formatList, "zip") != formatList.end();
        // A FORMAT A PACKAGE PROVIDES decides what its container does with the
        // compression stated, which reaches its program as MCPP_PACK_COMPRESS
        // (2026.11.3.1): openkal-platform's `okb` stores its images compressed
        // under gzip, and refuses what it cannot write.
        const bool listsProvided = std::ranges::any_of(formatList, [](std::string const& f) {
            return f != "tar" && f != "zip" && f != "dir" && f != "single-file" && f != "polyglot"; });
        const bool writesNone = opts.formats.empty()
            ? opts.format == mcpp::pack::Format::Dir
            : !listsEngine && !listsProvided;
        const bool zipped = opts.format == mcpp::pack::Format::Zip || (!opts.formats.empty() && listsZip);
        const bool fits = !writesNone
            && !(zipped && (alg == Algorithm::Zstd || alg == Algorithm::Xz))
            && !(opts.format == mcpp::pack::Format::SingleFile && (alg == Algorithm::Gzip || alg == Algorithm::Xz));
        if (opts.compression.stated && !compressFlag && !fits) opts.compression = {};
        if (opts.compression.stated) {
            if (writesNone) {
                mcpp::ui::error(std::format(
                    "--compress {} compresses a container, and --pkg-format {} writes none.\n"
                    "  use: --pkg-format tar | zip | single-file, or a format a package provides",
                    mcpp::pack::compress::name(alg),
                    opts.format == mcpp::pack::Format::Dir ? std::string("dir") : opts.formatName));
                return 2;
            }
            if (zipped && (alg == Algorithm::Zstd || alg == Algorithm::Xz)) {
                mcpp::ui::error(std::format(
                    "a zip's members are deflated (gzip) or stored (none); --compress {} is a "
                    "tar's.\n  use: --pkg-format tar --compress {}, or --compress gzip | none",
                    mcpp::pack::compress::name(alg), mcpp::pack::compress::name(alg)));
                return 2;
            }
            if (opts.format == mcpp::pack::Format::SingleFile
                && (alg == Algorithm::Gzip || alg == Algorithm::Xz)) {
                mcpp::ui::error(std::format(
                    "a single file's payload is zstd (or none): its launcher decompresses one "
                    "codec.\n  use: --compress zstd[:<level>] | none"));
                return 2;
            }
        } else if (opts.format == mcpp::pack::Format::SingleFile) {
            opts.compression.algorithm = Algorithm::Zstd;
        }
        // `--systems` OR `[pack] systems` (design 2026-10-29 §4.1): `<os>`
        // (every architecture of the legs), `<os>-<arch>`, or `all`.
        std::vector<std::string> systemWords;
        if (auto o = parsed.option("systems"))
            for (auto const& v : o->get().values)
                for (auto& w : split_list(v)) systemWords.push_back(std::move(w));
        else {
            systemWords = packCfg.systems;
            opts.systemsFromManifest = !systemWords.empty();
        }
        for (auto const& word : systemWords) {
            if (word != "all" && word != "linux" && word != "macos" && word != "windows"
                && !mcpp::manifest::platform::is_host_pair(word)) {
                mcpp::ui::error(std::format(
                    "{} names '{}'; a system is linux, macos or windows, alone (every architecture "
                    "of the legs), as <os>-<arch> (linux-aarch64), or all",
                    opts.systemsFromManifest ? "[pack] systems" : "--systems", word));
                return 2;
            }
            if (std::ranges::find(opts.systems, word) == opts.systems.end()) opts.systems.push_back(word);
        }
        if (opts.polyglot && opts.systems.empty()) opts.systems.push_back("all");
        opts.sign = packCfg.sign;
        // A single file carries what it runs: the machine provides nothing.
        if (opts.format == mcpp::pack::Format::SingleFile && opts.mode == mcpp::pack::Mode::None) {
            mcpp::ui::error(std::format("--pkg-format {} carries what the program runs, and --mode "
                            "system leaves it to the machine.\n"
                            "  use: --mode vendored | self-contained | static",
                            opts.polyglot ? "polyglot" : "single-file"));
            return 2;
        }
    }

    // `value()`, not `option_or_empty()`, for `profile` — and NOT for
    // anything whose name a positional shares. `ParsedArgs::value()` falls back
    // to a same-named positional when the option is unset, which is how
    // `mcpp run q` once became `--target=q`. `pack`'s positional is `target`,
    // so `--target` is read through `option()` above and stays unaffected;
    // `profile` and `debug-symbols` have no positional twin.
    // `--profile` > `--release` / `--dev`, the rule `build` and `run` follow.
    opts.profile = mcpp::build::profile_override_from_flags(
        parsed.value("profile").value_or(""),
        parsed.is_flag_set("release"), parsed.is_flag_set("dev"));
    if (parsed.is_flag_set("no-strip")) opts.strip = false;
    if (parsed.is_flag_set("all-programs")) opts.allPrograms = true;
    if (auto v = parsed.value("debug-symbols")) opts.debugSymbols = *v;
    if (auto v = parsed.value("features")) opts.features = *v;
    else
        for (auto const& f : packCfg.features) opts.features += (opts.features.empty() ? "" : ",") + f;
    // The toolchains of the legs: every `--toolchain`, else `[pack]
    // toolchains`, else the build's. A toolchain the environment states
    // (MCPP_TOOLCHAIN) is the command's and is above the project's.
    if (auto o = parsed.option("toolchain"); o && !o->get().values.empty()) {
        opts.toolchains = o->get().values;
        opts.toolchainsFromFlag = true;
    } else if (!mcpp::invocation::get("MCPP_TOOLCHAIN")) {
        opts.toolchains = packCfg.toolchains;
    }

    // THE LEGS (design 2026-10-29 §4.2): every `--target`, else `[pack]
    // targets`, a set (`openkal`, `linux-musl`) expanded to the target
    // table's rows of the platform its members select; else the build's
    // target. A platform is never a reason to pack more than was named.
    std::vector<std::string> requests;
    if (auto o = parsed.option("target")) requests = o->get().values;
    if (requests.empty()) requests = packCfg.targets;
    std::vector<std::string> triples;
    bool fromSet = false;
    if (!requests.empty()) {
        mcpp::build::BuildOverrides selection;
        selection.profile  = opts.profile;
        selection.features = opts.features;
        if (subject) {
            selection.project_root       = subject->root;
            selection.preloaded_manifest = subject->manifest;
        }
        auto legs = mcpp::toolchain::target_set::resolve(requests,
            [&](const mcpp::toolchain::triple::Triple& t) {
                return mcpp::build::platform_selection_for(t, selection);
            });
        if (!legs) { mcpp::ui::error(legs.error()); return 2; }
        for (auto const& l : *legs) {
            triples.push_back(l.triple);
            fromSet = fromSet || !l.fromSet.empty();
        }
    }
    // MIGRATION (design 2026-10-29 §13.2): a pack's targets are its legs.
    // COMPAT(no-universal-flag)
    if (parsed.is_flag_set("no-universal")) {
        mcpp::pm::compat::record_use("no-universal-flag", "the command line", "--no-universal", true);
        if (fromSet) {
            mcpp::ui::error("--no-universal packs one target, and the target set names several: they "
                            "contradict.\n  use: --target <arch>-<os> for one leg, or leave "
                            "--no-universal out");
            return 2;
        }
        mcpp::diag::note("publish", std::format(
            "--no-universal is what a pack of one target does ({}); an image of a platform with a "
            "runner is packed as its tree (bin/<name>, bin/<name>.exe, lib/<arch>/), and one program "
            "carrying the image is --pkg-format single-file",
            mcpp::pm::compat::deprecation_clause(*mcpp::pm::compat::find_deprecation("no-universal-flag"))));
    }
    // COMPAT(pack-universal)
    if (packCfg.universal) {
        mcpp::pm::compat::record_use("pack-universal", "mcpp.toml", "[pack] universal", true);
        if (*packCfg.universal) {
            mcpp::ui::error("[pack] universal = true no longer decides what a pack holds: a pack's "
                            "targets are its legs.\n  use: [pack] targets = [\"openkal\"]");
            return 2;
        }
        mcpp::diag::note("publish", std::format(
            "[pack] universal = false is what a pack of one target does; it is ignored ({})",
            mcpp::pm::compat::deprecation_clause(*mcpp::pm::compat::find_deprecation("pack-universal"))));
    }
    // ─── Which target, and therefore which kind of package ───────────
    //
    // The positional is a target NAME. Its `kind` decides everything: a
    // program becomes an application bundle (the four --mode depths), a
    // library becomes a library package. Reading the answer out of the
    // manifest is the whole reason there is no --lib flag. Several members
    // pack programs.
    if (members.several) {
        if (const auto name = parsed.positional(0); !name.empty()) {
            mcpp::ui::error(std::format(
                "a target name cannot be given when several members are packed: '{}' names "
                "a target of one package.\n"
                "  use: -p <member> {}, or leave the name out to pack each member's program",
                name, name));
            return 2;
        }
    }
    std::optional<mcpp::pack::PackRoute> route;
    if (!members.several) {
        auto r = subject ? mcpp::pack::route_pack_target(*subject->manifest, parsed.positional(0), /*libraryOnly=*/true)
                         : mcpp::pack::route_pack_target(parsed.positional(0));
        if (!r) { mcpp::ui::error(r.error()); return 2; }
        route = std::move(*r);
    }
    const bool library = route && route->library;
    if (subject && !library) {
        mcpp::ui::error(std::format("--from packs a library, and {} is a program.\n  use: `mcpp pack` in its "
                                    "own project", subject->source));
        return 2;
    }
    opts.subject = subject;
    // A PROGRAM'S package is made by one toolchain with one linkage.
    if (!library) {
        if (opts.libraryForms.size() > 1) {
            if (parsed.value("linkage")) {
                mcpp::ui::error("--linkage static,shared writes a library in both forms; a program "
                                "has one linkage.\n  use: --linkage static or --linkage shared");
                return 2;
            }
            mcpp::diag::note("publish", "[pack] linkage names both forms, which a library has; this "
                                        "program is linked as the project states");
            opts.libraryForms.clear();
            opts.linkage = mcpp::pack::Linkage::Unstated;
        }
        if (opts.toolchainsFromFlag && opts.toolchains.size() > 1) {
            mcpp::ui::error("several --toolchain name the legs of a library; a program is built by one");
            return 2;
        }
        if (!opts.toolchainsFromFlag && !opts.toolchains.empty()) {
            mcpp::diag::note("publish", "[pack] toolchains names the legs of a library; this program "
                                        "is built with the build's toolchain");
            opts.toolchains.clear();
        }
    }
    // `--linkage static` OF A LINUX PROGRAM IS THE MUSL ROW (SPEC-014 §1): a
    // program with no shared library at all, the C library's included, which
    // is what `--mode static` has always built. On another system the
    // libraries of the graph are linked in and the system's stay its own.
    if (!library && opts.linkage == mcpp::pack::Linkage::Static) {
        // This machine's row only when the project names no target of its own.
        if (triples.empty() && projectTarget.empty()) {
            if (mcpplibs::os::host() == mcpplibs::os::platform::linux)
                triples.push_back(std::format("{}-linux-musl", mcpp::toolchain::platform::host_arch));
        } else {
            for (auto& t : triples)
                if (auto at = t.find("-linux-gnu"); at != std::string::npos)
                    t.replace(at, 10, "-linux-musl");
        }
    }

    if (library) {
        // A library package has one staged tree, so a single provider format
        // consumes it the way a program's does; a list of containers is a
        // program's pack shape and stays refused.
        if (!opts.formats.empty()) {
            std::string listed;
            for (auto const& f : opts.formats) listed += (listed.empty() ? "" : ",") + f;
            const std::string source = formatFromFlag ? "--pkg-format" : "[pack] format";
            mcpp::ui::error(std::format(
                "{} '{}' names several containers, and '{}' is a library target.\n"
                "  A library package is written as one format at a time.\n"
                "  use: --pkg-format tar | zip | dir, or one format a package provides",
                source, listed, route->targetName));
            return 2;
        }
        if (modeFromUser) {
            mcpp::diag::warning("publish", std::format(
                "--mode is an application-bundle depth and does not apply to the "
                "library target '{}' yet; ignoring it", route->targetName));
        }
        if (libraryRoute) *libraryRoute = true;
        if (!triples.empty()) opts.targetTriple = triples.back();
        return mcpp::pack::build_and_pack_library(route->targetName, triples, opts,
                                                  libraryReport);
    }

    // THE PACKAGES (design 2026-10-29 §4.2): the images' legs are one tree
    // (or one single file per leg and system), Android's rows one APK, and
    // every other leg a package of its own, named by its triple.
    std::vector<std::vector<std::string>> packs;
    {
        auto loaded = [](std::string const& t) {
            auto p = mcpp::toolchain::triple::parse(t);
            return p && p->loader_supplies_os();
        };
        std::vector<std::string> images;
        for (auto const& t : triples) if (loaded(t)) images.push_back(t);
        const bool apk = route && triples.size() > 1 && mcpp::pack::accepts_several_targets(*route, triples);
        if (apk) packs.push_back(triples);
        else
            for (auto const& t : triples) {
                if (!loaded(t)) packs.push_back({ t });
                else if (t == images.front()) packs.push_back(images);
            }
        if (packs.empty()) packs.push_back({});
    }
    if (packs.size() > 1 && opts.format == mcpp::pack::Format::Dir) {
        mcpp::ui::error(std::format(
            "this pack makes {} packages (one per leg), and --pkg-format dir names one tree.\n"
            "  use: --pkg-format tar | zip, or one --target", packs.size()));
        return 2;
    }
    if (packs.size() > 1 && !opts.output.empty() && !mcpp::pack::output_names_directory(opts.output)) {
        mcpp::ui::error(std::format(
            "this pack makes {} packages (one per leg), and --output names one file.\n"
            "  use: -o <directory>/ (each package under its own name)", packs.size()));
        return 2;
    }

    mcpp::pack::PackOutcome all;
    for (auto const& legs : packs) {
        auto one = opts;
        bool oneFromUser = modeFromUser;
        if (!legs.empty()) one.targetTriple = legs.front();
        // A program with no shared library is packed whole whatever the mode
        // asked: there is nothing beside it to vendor, and nothing for the
        // machine to provide.
        if (one.linkage == mcpp::pack::Linkage::Static
            && one.targetTriple.find("-linux-musl") != std::string::npos) {
            one.mode = mcpp::pack::Mode::Static;
            oneFromUser = true;
        }
        mcpp::pack::PackOutcome out;
        if (members.several) {
            // Each member's package is written below the directory --output names.
            one.output.clear();
            if (typedOutput) {
                std::error_code ec;
                if (std::filesystem::exists(*typedOutput, ec)
                    && !std::filesystem::is_directory(*typedOutput, ec)) {
                    mcpp::ui::error(std::format(
                        "--output names a file, '{}', and several members are packed.\n"
                        "  Each member's archive or tree is written below the directory --output "
                        "names, under the name\n"
                        "  it has by default. use: --output <directory>", typedOutput->string()));
                    return 2;
                }
                members.several->outputDir = *typedOutput;
            }
            if (legs.size() > 1) one.legTargets = legs;
            out = mcpp::pack::build_and_pack_members(std::move(one), oneFromUser, *members.several);
        } else if (legs.size() > 1 && mcpp::pack::accepts_several_targets(*route, legs)) {
            // #630 A9: THE ROUTE IS CHOSEN BY THE ARTIFACT'S FORM, NOT BY THE
            // TARGET'S KIND. An `app` whose resolved link form is a shared
            // object on EVERY requested row (Android): the other legs are built
            // first and staged as `lib/<abi>/` beside the primary leg's own,
            // into ONE tree, behind ONE dispatch.
            one.targetTriple = legs.back();
            auto extraLegs = mcpp::pack::build_extra_android_legs(
                route->targetName, std::span<const std::string>(legs).first(legs.size() - 1),
                one.profile, one.features);
            if (!extraLegs) return 1;   // build_extra_android_legs already printed why
            out = mcpp::pack::build_and_pack(std::move(one), oneFromUser, route->targetName,
                                             std::move(*extraLegs));
        } else {
            if (legs.size() > 1) one.legTargets = legs;
            out = mcpp::pack::build_and_pack(std::move(one), oneFromUser, route->targetName);
        }
        // Each package's artifacts with its own legs; the fields that name
        // one tree are the first package's.
        if (packs.size() > 1 && !members.several)
            for (std::size_t i = 0; i < out.artifacts.size(); ++i) all.artifactTargets.push_back(out.targets);
        if (&legs == &packs.front()) {
            auto keep = std::move(all.artifactTargets);
            all = out;
            all.artifactTargets = std::move(keep);
        } else {
            all.rc = all.rc != 0 ? all.rc : out.rc;
            all.ranBuildPrograms = all.ranBuildPrograms || out.ranBuildPrograms;
            all.artifacts.insert(all.artifacts.end(), out.artifacts.begin(), out.artifacts.end());
            all.targets.insert(all.targets.end(), out.targets.begin(), out.targets.end());
            if (members.several)
                all.members.insert(all.members.end(), out.members.begin(), out.members.end());
            unite_runs_on(all, out);
        }
        if (out.rc != 0) break;
    }
    if (report) *report = all;
    return all.rc;
}

} // namespace

} // namespace mcpp::cli
