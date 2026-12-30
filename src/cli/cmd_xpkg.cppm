// mcpp.cli.cmd_xpkg — `mcpp xpkg parse <file.lua>`: parse an xpkg
// descriptor's mcpp segment with EXACTLY the code the resolver uses at
// build time (synthesize_from_xpkg_lua + identity), so index lint and the
// user's build can never disagree on the grammar (single source of truth —
// design: .agents/docs/2026-07-08-index-version-semantics-and-descriptor-
// grammar-design.md D2).
//
// Strict by default: unknown mcpp-segment keys are an ERROR — a key this
// binary doesn't know would be silently ignored at build time, which under
// the index-floor discipline means either a typo or a descriptor that needs
// a newer floor. `--allow-unknown` downgrades them to warnings.

export module mcpp.cli.cmd_xpkg;

import std;
import mcpplibs.cmdline;

namespace mcpp::cli {

export int cmd_xpkg_parse(const mcpplibs::cmdline::ParsedArgs& parsed);

} // namespace mcpp::cli

module :private;

import mcpp.manifest;
import mcpp.pm.descriptor;
import mcpp.toolchain.platform;
import mcpp.ui;
import mcpplibs.cliui;
import mcpp.diag;
import mcpp.wire;
import nlohmann.json;
import mcpp.libs.json_fields;

namespace mcpp::cli {

namespace {

// One exit for both spellings.
//
// `--json` prints the payload exactly as it has shipped -- a bare object, no
// envelope -- because consumers already read that shape and this repository's
// own e2e asserts its keys. `--format json` wraps the SAME payload. Two
// spellings of one answer; the payload is produced once so they cannot drift.
//
// The payload is built as a string at three sites in this file, so it is
// parsed back here rather than duplicating three builders. A parse failure
// means mcpp emitted invalid JSON, which is a bug worth surfacing loudly
// rather than papering over.
void emit_xpkg(std::string_view payload, bool enveloped) {
    if (!enveloped) { mcpp::ui::document(std::string(payload) + "\n"); return; }
    auto j = nlohmann::json::parse(payload, nullptr, /*allow_exceptions=*/false);
    if (j.is_discarded()) {
        mcpp::ui::error("internal: xpkg payload is not valid JSON");
        j = nlohmann::json::object();
    }
    mcpp::wire::emit({.kind = "mcpp.xpkg", .data = std::move(j)});
}

using mcpp::libs::json_fields::escaped;

std::string json_array(const std::vector<std::string>& v) {
    std::string out = "[";
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (i) out += ",";
        out += "\"" + escaped(v[i]) + "\"";
    }
    return out + "]";
}

// The per-OS xpm version lists, in the payload shape both forms share:
// {"linux":[...],"macosx":[...],"windows":[...]}. Form A emits it too —
// the tables are computed before the form branch either way, and dropping
// them there is what made envelope consumers read Form A descriptors as
// version-less (mcpp-vscode#8).
std::string versions_json(
        const std::map<std::string, std::vector<std::string>>& versions) {
    std::string out = "{";
    bool first = true;
    for (auto& [plat, v] : versions) {
        if (!first) out += ",";
        first = false;
        out += "\"" + plat + "\":" + json_array(v);
    }
    return out + "}";
}

std::string joined(const std::vector<std::string>& v) {
    std::string joined;
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (i) joined += ", ";
        joined += v[i];
    }
    return joined;
}

using mcpplibs::cliui::Field;
Field fact(std::string label, std::string value, std::string remark = {}) {
    return {.label = std::move(label), .value = {{std::move(value)}},
            .remark = {{std::move(remark), mcpplibs::cliui::Role::Muted}}};
}

// Who the descriptor describes, and the versions each platform has.
std::vector<Field> identity_facts(const std::string& fqn, const std::string& ns,
                                  const std::map<std::string, std::vector<std::string>>& versions) {
    std::vector<Field> out{fact("package", fqn, std::format("namespace '{}'", ns))};
    for (auto& [plat, v] : versions)
        if (!v.empty()) out.push_back(fact(std::format("versions {}", plat), joined(v)));
    return out;
}

void show_facts(std::vector<Field> facts) {
    mcpplibs::cliui::show(mcpplibs::cliui::Fields{.groups = {std::move(facts)}}, mcpplibs::cliui::screen::Kind::Fields);
}

// What a platform's own block leaves out of the one it was read before.
void say_block_omissions(std::string_view file, std::string_view lua) {
    for (auto const& o : mcpp::manifest::xpkg_block_omissions(lua))
        mcpp::diag::note("xpkg/platform-block", std::format(
            "{}: the `{}` block is read in place of `{}` and does not state its {}; write what that platform "
            "needs of it, or the key with an empty value", file, o.own, o.borrowed, joined(o.keys)));
}

} // namespace

int cmd_xpkg_parse(const mcpplibs::cmdline::ParsedArgs& parsed) {
    auto file = parsed.positional(0);
    if (file.empty()) {
        mcpp::ui::error("usage: mcpp xpkg parse <file.lua> [--json] [--allow-unknown] [--all-os]");
        return 2;
    }
    std::ifstream is{std::filesystem::path{file}};
    if (!is) {
        mcpp::ui::error(std::format("cannot open '{}'", file));
        return 1;
    }
    std::string lua{std::istreambuf_iterator<char>(is), {}};

    bool enveloped = false;
    if (auto f = parsed.value("format")) {
        if (!mcpp::wire::parse_format(*f)) {
            mcpp::ui::error(mcpp::wire::unsupported_format(*f));
            return 2;
        }
        enveloped = true;
    }
    const bool asJson         = enveloped || parsed.is_flag_set("json");
    const bool allowUnknown   = parsed.is_flag_set("allow-unknown");
    const bool allOs          = parsed.is_flag_set("all-os");
    const bool allowSplitName = parsed.is_flag_set("allow-split-name");
    if (allOs && asJson) {
        mcpp::ui::error("--all-os and --json are mutually exclusive");
        return 2;
    }

    // Identity — same normalization the filename-lookup gate uses.
    auto id = mcpp::manifest::canonical_xpkg_identity_from_lua(lua);
    if (id.name.empty()) {
        mcpp::ui::error(std::format(
            "{}: no package identity (missing `package.name`)", file));
        return 1;
    }
    std::string fqn = id.ns.empty() ? id.name : id.ns + "." + id.name;

    // INV-NAME (#278) — the descriptor's `package.name` literal must BE the FQN.
    // This is the primary defense: index CI runs `mcpp xpkg parse`, so a
    // split-form descriptor is rejected in seconds instead of burning a
    // three-platform workspace job for an hour on an opaque E_NOT_FOUND.
    // The very same predicate guards the install path (prepare.cppm), so lint
    // and runtime can never drift apart.
    //
    // `--allow-split-name` exists because `package.namespace` carries a SECOND,
    // unrelated meaning in xlings-native indices (xim-pkgindex, -scode): there
    // it is an install-directory category (`config`, `scode`, `awesome`) and the
    // index is keyed by the bare `package.name`, so the split spelling is
    // correct in that world. mcpp's own indices (mcpplibs, anything carrying an
    // `index.toml` contract) use it as a package namespace, where INV-NAME
    // holds. Lints over an xlings-native tree should pass this flag.
    if (auto violation = allowSplitName
            ? std::nullopt
            : mcpp::manifest::xpkg_name_form_violation_from_lua(lua)) {
        if (asJson) {
            emit_xpkg(std::format(
                "{{\"namespace\":\"{}\",\"name\":\"{}\",\"error\":\"{}\"}}",
                escaped(id.ns), escaped(id.name),
                escaped(*violation)), enveloped);
        } else {
            mcpp::ui::error(std::format("{}: {}", file, *violation));
        }
        return 1;
    }

    // Versions per platform (xpm table).
    static constexpr std::string_view kPlatforms[] = {"linux", "macosx", "windows"};
    std::map<std::string, std::vector<std::string>> versions;
    std::string anyVersion;
    for (auto plat : kPlatforms) {
        auto v = mcpp::manifest::list_xpkg_versions(
            lua, mcpp::toolchain::platform::TargetPlatform::for_lint_of(plat));
        if (!v.empty() && anyVersion.empty()) anyVersion = v.front();
        versions.emplace(std::string(plat), std::move(v));
    }
    if (anyVersion.empty()) {
        mcpp::ui::error(std::format(
            "{}: xpm table declares no versions for any platform", file));
        return 1;
    }

    // A PLATFORM REFERENCE THAT NAMES NO PLATFORM, or a cycle of them: every
    // reader, the installer included, ends the chain there, and the referring
    // platform holds only what it declares itself.
    for (auto const& problem : mcpp::manifest::xpkg_platform_reference_problems(lua)) {
        const auto what = std::format("{}: {}; refer to a platform xpm has a table for", file, problem);
        if (asJson)
            emit_xpkg(std::format("{{\"namespace\":\"{}\",\"name\":\"{}\",\"error\":\"{}\"}}",
                                  escaped(id.ns), escaped(id.name), escaped(what)), enveloped);
        else
            mcpp::ui::error(what);
        return 1;
    }

    // A VERSION WRITTEN IN A FORM THE RESOLVER DOES NOT READ. Its revision is
    // then unknown to every mcpp that reads the entry, which judges the payload
    // by its files alone and never sees a revision change; the installer runs
    // the descriptor and does read it. Refused here so an index's lint stops
    // it, naming the form every release reads.
    for (auto plat : kPlatforms) {
        for (auto const& e : mcpp::manifest::list_xpkg_version_entries(
                 lua, mcpp::toolchain::platform::TargetPlatform::for_lint_of(plat))) {
            if (!e.unread) continue;
            const auto what = std::format(
                "{}: version '{}' of '{}' is written in a form the resolver does not read; "
                "write its value as a table in place (`[\"{}\"] = {{ url = ..., sha256 = ... }}`)",
                file, e.version, plat, e.version);
            if (asJson)
                emit_xpkg(std::format("{{\"namespace\":\"{}\",\"name\":\"{}\",\"error\":\"{}\"}}",
                                      escaped(id.ns), escaped(id.name), escaped(what)), enveloped);
            else
                mcpp::ui::error(what);
            return 1;
        }
    }

    // The pointer form (Form A; SPEC-001 §3.5) carries no table: build info
    // comes from the manifest in the payload. Nothing further to parse.
    // The xpm version tables are independent of that segment and are the
    // resolver's source of truth, so both spellings publish them here.
    if (!mcpp::pm::descriptor_is_inline(lua)) {
        if (asJson) {
            emit_xpkg(std::format(
                "{{\"namespace\":\"{}\",\"name\":\"{}\",\"versions\":{},"
                "\"form\":\"A\"}}",
                escaped(id.ns), escaped(id.name),
                versions_json(versions)), enveloped);
        } else {
            auto facts = identity_facts(fqn, id.ns, versions);
            facts.push_back(fact("form", "A", "no mcpp segment: the build is the source's mcpp.toml"));
            show_facts(std::move(facts));
            mcpp::ui::concluded("parse OK");
        }
        return 0;
    }

    say_block_omissions(file, lua);

    // --all-os: re-parse the descriptor once per OS section. The build path
    // splices only the running host's per-OS block and skip-tables the rest,
    // so a typo in e.g. the `windows` block is invisible on linux CI; this
    // is the lint-time closure over all three (design doc 2026-07-19 §4) and
    // over the block of each other platform the segment has one for.
    if (allOs) {
        int allRc = 0;
        std::vector<std::string> platforms(std::begin(kPlatforms), std::end(kPlatforms));
        for (auto& block : mcpp::manifest::xpkg_platform_blocks(lua))
            if (!std::ranges::contains(platforms, block)) platforms.push_back(std::move(block));
        for (auto const& plat : platforms) {
            // Only OSes the xpm table ships for: a linux+macosx-only package
            // legitimately has no windows section to validate.
            if (const auto at = versions.find(plat); at != versions.end() && at->second.empty()) {
                mcpp::ui::concluded(std::format("parse -- [{}]", plat), "no xpm versions declared", mcpplibs::cliui::Mark::None);
                continue;
            }
            auto pm = mcpp::manifest::synthesize_from_xpkg_lua(
                lua, fqn, anyVersion,
                mcpp::toolchain::platform::TargetPlatform::for_lint_of(plat));
            if (!pm) {
                mcpp::ui::error(std::format("{} [{}]: {}", file, plat,
                                            pm.error().format()));
                allRc = 1;
                continue;
            }
            for (auto& k : pm->xpkgUnknownKeys) {
                auto msg = std::format(
                    "{} [{}]: unknown mcpp-segment key '{}' — silently "
                    "ignored at build time by this mcpp version", file, plat, k);
                if (allowUnknown) mcpp::diag::warning("xpkg", msg);
                else              { mcpp::ui::error(msg); allRc = 1; }
            }
            mcpp::ui::concluded(std::format("parse OK [{}]", plat),
                                std::format("sources {}  includes {}  generated {}", pm->modules.sources.size(),
                                            pm->buildConfig.includeDirs.size(), pm->buildConfig.generatedFiles.size()));
        }
        return allRc;
    }

    // The parse users get at build time — same function, same grammar.
    // Host axis here: `mcpp xpkg parse` with no --all-os is inspecting what
    // THIS machine would read, which is a diagnostic question about the host.
    auto m = mcpp::manifest::synthesize_from_xpkg_lua(
        lua, fqn, anyVersion, mcpp::toolchain::platform::HostPlatform::current());
    if (!m) {
        mcpp::ui::error(std::format("{}: {}", file, m.error().format()));
        return 1;
    }

    int rc = 0;
    if (!m->xpkgUnknownKeys.empty()) {
        for (auto& k : m->xpkgUnknownKeys) {
            auto msg = std::format(
                "{}: unknown mcpp-segment key '{}' — silently ignored at "
                "build time by this mcpp version", file, k);
            if (allowUnknown) mcpp::diag::warning("xpkg", msg);
            else              mcpp::ui::error(msg);
        }
        if (!allowUnknown) rc = 1;
    }

    if (asJson) {
        std::string genFiles = "[";
        bool first = true;
        for (auto& [path, content] : m->buildConfig.generatedFiles) {
            if (!first) genFiles += ",";
            first = false;
            genFiles += std::format("{{\"path\":\"{}\",\"bytes\":{}}}",
                                    escaped(path.generic_string()), content.size());
        }
        genFiles += "]";
        std::string targets = "[";
        for (std::size_t i = 0; i < m->targets.size(); ++i) {
            if (i) targets += ",";
            targets += "\"" + escaped(m->targets[i].name) + "\"";
        }
        targets += "]";
        std::string genContents = "{";
        {
            bool f3 = true;
            for (auto& [path, content] : m->buildConfig.generatedFiles) {
                if (!f3) genContents += ",";
                f3 = false;
                genContents += "\"" + escaped(path.generic_string()) + "\":\"" +
                               escaped(content) + "\"";
            }
        }
        genContents += "}";
        emit_xpkg(std::format(
                     "{{\"namespace\":\"{}\",\"name\":\"{}\",\"versions\":{},"
                     "\"standard\":\"{}\",\"import_std\":{},\"sources\":{},"
                     "\"include_dirs\":{},\"generated_files\":{},"
                     "\"generated_contents\":{},\"targets\":{},"
                     "\"unknown_keys\":{}}}",
                     escaped(id.ns), escaped(id.name),
                     versions_json(versions),
                     escaped(mcpp::manifest::stated_standard(m->package)),
                     m->language.importStd ? "true" : "false",
                     json_array(m->modules.sources),
                     json_array([&] {
                         std::vector<std::string> dirs;
                         for (auto& d : m->buildConfig.includeDirs)
                             dirs.push_back(d.generic_string());
                         return dirs;
                     }()),
                     genFiles, genContents, targets,
                     json_array(m->xpkgUnknownKeys)), enveloped);
        return rc;
    }

    auto facts = identity_facts(fqn, id.ns, versions);
    facts.push_back(fact("standard", mcpp::manifest::stated_standard(m->package), std::format("import_std={}", m->language.importStd)));
    const auto count = [&](std::string label, std::size_t n) { if (n) facts.push_back(fact(std::move(label), std::to_string(n))); };
    count("sources", m->modules.sources.size());
    count("includes", m->buildConfig.includeDirs.size());
    for (auto& [path, content] : m->buildConfig.generatedFiles)
        facts.push_back(fact("generated", path.generic_string(), std::format("{} bytes", content.size())));
    for (auto& t : m->targets) facts.push_back(fact("target", t.name));
    count("features", m->featuresMap.size());
    show_facts(std::move(facts));
    if (rc == 0) mcpp::ui::concluded("parse OK");
    return rc;
}

} // namespace mcpp::cli

