// mcpp.build.test_targets — discovers convention-based test binaries.

export module mcpp.build.test_targets;

import std;
import mcpp.manifest;

export namespace mcpp::build {

struct TestTargetSet {
    std::filesystem::path packageRoot;
    std::vector<mcpp::manifest::Target> targets;
    // The globs discovery used, and whether the manifest wrote them. Carried
    // so that "no tests found" can name where it looked.
    std::vector<std::string> discover;
    bool discoverDeclared = false;
};

// `[test] discover` when the manifest says nothing.
inline constexpr std::string_view kDefaultTestDiscover = "tests/**/*.cpp";

// The globs of the `[target.<sel>.test]` tables whose predicate `targetTriple`
// matches (empty: the package's `[build] target`, else this machine), in
// manifest order (mcpp#942). A predicate on a target-side layer is refused:
// the tests are discovered before the graph is resolved. Defined in an
// implementation unit, which reads the predicates as prepare reads them.
std::expected<std::vector<std::string>, std::string>
conditional_test_globs(const mcpp::manifest::Manifest& m, std::string_view targetTriple);

// The run files of the package's tests (design 2026-11-16 §5.2): `[test]
// files`, then the `[target.<sel>.test] files` whose predicate `targetTriple`
// matches, read as `conditional_test_globs` reads its tables.
std::expected<std::vector<mcpp::manifest::DeployEntry>, std::string>
test_run_files(const mcpp::manifest::Manifest& m, std::string_view targetTriple);

// 损坏 manifest 时仅提供 best-effort 文件清单；严格调用方仍须走 prepare/validate。
//
// `targetTriple` is the target the tests are built for; empty: the package's
// `[build] target`, else this machine (the rule `workspace_groups` follows).
// It selects the `[target.<sel>.test]` tables whose globs join the set.
std::expected<TestTargetSet, std::string>
discover_test_targets(const std::filesystem::path& manifestRoot,
                      std::string_view packageFilter,
                      std::string_view targetTriple = {});

// The names `discover_test_targets` gives the test programs of the package at
// `packageRoot`, without what a test plan needs beside them: no file is read.
std::set<std::string> test_program_names(const std::filesystem::path& packageRoot,
                                         const mcpp::manifest::Manifest& m,
                                         std::string_view targetTriple = {});

} // namespace mcpp::build

module :private;

import mcpp.modgraph.glob;
import mcpp.modgraph.scanner;
import mcpp.project;
import mcpp.build.plan;   // source_defines_main
import mcpp.diag;
import mcpp.build.prepare_inputs;

namespace mcpp::build {

// The test files the globs find, each with the fixed directory of the glob that found it.
using FoundFiles = std::vector<std::pair<std::filesystem::path, std::filesystem::path>>;

static FoundFiles found_files(const std::filesystem::path& packageRoot, const std::vector<std::string>& discover) {
    // `[test] discover` IN THE VOCABULARY OF `[build] sources` (#634 A5):
    // every positive glob is expanded, then every `!` glob, and an excluded
    // file is excluded whichever positive glob found it. A file keeps the
    // FIRST positive glob that found it, because that glob's fixed prefix is
    // what its name is relative to -- which is how the default,
    // `tests/**/*.cpp`, names `tests/unit/test_span.cpp` `unit/test_span`, the
    // name every earlier release gave it.
    FoundFiles testFiles;
    // A DIRECTORY WITH A MANIFEST OF ITS OWN IS ANOTHER PACKAGE. Its files
    // are that package's sources, built by it and tested by it, whichever
    // glob reaches them: a suite that needs inputs from outside the build
    // is a package below `tests/` (`tests/cts/mcpp.toml`), and a fixture
    // project is one below a test's data directory.
    std::map<std::filesystem::path, bool> packageDir;
    auto in_other_package = [&](const std::filesystem::path& file) {
        const auto root = packageRoot.lexically_normal();
        for (auto dir = file.parent_path().lexically_normal();
             dir != root && dir.has_relative_path() && dir != dir.parent_path();
             dir = dir.parent_path()) {
            auto [it, fresh] = packageDir.try_emplace(dir, false);
            if (fresh) {
                std::error_code ec;
                it->second = std::filesystem::is_regular_file(dir / "mcpp.toml", ec);
            }
            if (it->second) return true;
        }
        return false;
    };
    std::set<std::filesystem::path> excluded;
    for (auto const& g : discover) {
        if (g.starts_with('!'))
            for (auto& p : mcpp::modgraph::expand_glob(packageRoot, g.substr(1)))
                excluded.insert(p);
    }
    std::set<std::filesystem::path> seenFiles;
    for (auto const& g : discover) {
        if (g.starts_with('!')) continue;
        const auto prefix = mcpp::modgraph::glob_literal_prefix(g);
        const auto base = prefix.empty() ? packageRoot : packageRoot / prefix;
        for (auto& p : mcpp::modgraph::expand_glob(packageRoot, g)) {
            if (excluded.contains(p) || in_other_package(p) || !seenFiles.insert(p).second) continue;
            testFiles.emplace_back(p, base);
        }
    }
    return testFiles;
}

// The globs a package's tests are found by: its own or the default, then those
// of the `[target.<sel>.test]` tables the target matches (mcpp#942), which add
// to the set as a conditional `[build] sources` adds to the sources; a `!` glob
// removes what it matches from the whole set.
static std::expected<std::vector<std::string>, std::string>
discover_globs(const mcpp::manifest::Manifest& m, std::string_view targetTriple) {
    auto globs = m.testDiscoverDeclared ? m.testDiscover : std::vector{std::string(kDefaultTestDiscover)};
    auto conditional = conditional_test_globs(m, targetTriple);
    if (!conditional) return std::unexpected(conditional.error());
    globs.append_range(*conditional);
    return globs;
}

// The name of the program of all the files a package discovers
// (`[test] programs = "package"`): that of the first glob's fixed directory.
static std::string package_program_name(const std::filesystem::path& packageRoot, const std::filesystem::path& base) {
    auto name = base.lexically_relative(packageRoot).generic_string();
    return name.empty() || name == "." ? packageRoot.filename().generic_string() : name;
}

std::set<std::string> test_program_names(const std::filesystem::path& packageRoot,
                                         const mcpp::manifest::Manifest& m,
                                         std::string_view targetTriple) {
    const auto globs = discover_globs(m, targetTriple);
    if (!globs) return {};
    const auto files = found_files(packageRoot, *globs);
    if (files.empty()) return {};
    if (m.testPrograms == "package") return {package_program_name(packageRoot, files.front().second)};
    std::set<std::string> names;
    for (auto const& [file, base] : files) {
        const auto dir = file.parent_path();
        const bool ofDirectory = m.testPrograms == "directory" && dir.lexically_normal() != base.lexically_normal();
        names.insert((ofDirectory ? dir : dir / file.stem()).lexically_relative(base).generic_string());
    }
    return names;
}

std::expected<TestTargetSet, std::string>
discover_test_targets(const std::filesystem::path& manifestRoot,
                      std::string_view packageFilter,
                      std::string_view targetTriple) {
    auto packageRoot = manifestRoot;
    std::optional<mcpp::manifest::Manifest> packageManifest;

    // manifest 解析失败时保留文件清单，支持 `test --list` 的 best-effort 语义。
    if (auto rootManifest = mcpp::manifest::load(manifestRoot / "mcpp.toml")) {
        auto member = mcpp::project::resolve_member_dir(
            *rootManifest, manifestRoot, packageFilter);
        if (!member) return std::unexpected(member.error());
        // workspace member root is the only root accepted by prepare_build.
        if (!member->empty()) packageRoot = *member;
        // The effective manifest: a member that omits `version` still loads
        // instead of falling back to the default discovery (#690, W4).
        if (auto manifest = mcpp::project::load_effective_manifest(packageRoot))
            packageManifest = std::move(manifest->manifest);
    }

    std::vector<mcpp::manifest::GlobFlags> globFlags;
    if (packageManifest) globFlags = packageManifest->buildConfig.globFlags;

    TestTargetSet result{packageRoot, {}, {}, false};
    if (packageManifest) {
        auto globs = discover_globs(*packageManifest, targetTriple);
        if (!globs) return std::unexpected(globs.error());
        result.discover = std::move(*globs);
        result.discoverDeclared = packageManifest->testDiscoverDeclared;
    } else {
        result.discover = { std::string(kDefaultTestDiscover) };
    }
    auto testFiles = found_files(packageRoot, result.discover);
    std::vector<std::set<std::filesystem::path>> globHits;
    globHits.reserve(globFlags.size());
    for (auto const& gf : globFlags) {
        auto hits = mcpp::modgraph::expand_glob(packageRoot, gf.glob);
        globHits.emplace_back(hits.begin(), hits.end());
    }

    // `[test] programs = "directory"`: the files of one directory below a
    // glob's fixed directory are one program, named by the directory; its
    // `main` is the file that defines one, else the first, and the others
    // are its translation units. Two files of one directory that define
    // `main` are two beginnings of one program and are refused. A file
    // directly in the fixed directory stays a program of its own.
    std::map<std::filesystem::path, std::vector<std::filesystem::path>> sourcesOf;
    // The name of a program that is more than one file, by its main file.
    std::map<std::filesystem::path, std::string> programNameOf;
    const std::string programs = packageManifest ? packageManifest->testPrograms : std::string{};
    // `[test] programs = "package"` (mcpp#927, 2026-11-12 §18 P1): every file
    // the package discovers is one program, named by the fixed directory of
    // the first glob that found one (`tests`), linked once. A test is still
    // its own process, as every case of a program is.
    if (programs == "package" && !testFiles.empty()) {
        std::vector<std::filesystem::path> mains;
        for (auto const& [file, base] : testFiles)
            if (source_defines_main(file)) mains.push_back(file);
        if (mains.size() > 1)
            return std::unexpected(std::format(
                "[test] programs = \"package\": '{}' and '{}' both define `main`, and the files the "
                "package discovers are one program with one beginning",
                mains[0].lexically_relative(packageRoot).generic_string(),
                mains[1].lexically_relative(packageRoot).generic_string()));
        const auto base = testFiles.front().second;
        const auto main = mains.empty() ? testFiles.front().first : mains.front();
        for (auto const& [file, b] : testFiles)
            if (file != main) sourcesOf[main].push_back(file);
        programNameOf[main] = package_program_name(packageRoot, base);
        testFiles = {{main, base}};
    }
    if (programs == "directory") {
        std::map<std::pair<std::filesystem::path, std::filesystem::path>, std::vector<std::filesystem::path>> groups;
        for (auto const& [file, base] : testFiles) {
            const auto dir = file.parent_path();
            if (dir.lexically_normal() == base.lexically_normal()) continue;
            groups[{dir, base}].push_back(file);
        }
        std::set<std::filesystem::path> grouped;
        std::vector<std::pair<std::filesystem::path, std::filesystem::path>> merged;
        for (auto& [key, files] : groups) {
            std::vector<std::filesystem::path> mains;
            std::ranges::copy_if(files, std::back_inserter(mains), source_defines_main);
            if (mains.size() > 1)
                return std::unexpected(std::format(
                    "[test] programs = \"directory\": '{}' and '{}' both define `main`, and the files of "
                    "'{}' are one program with one beginning",
                    mains[0].lexically_relative(packageRoot).generic_string(),
                    mains[1].lexically_relative(packageRoot).generic_string(),
                    key.first.lexically_relative(packageRoot).generic_string()));
            const auto main = mains.empty() ? files.front() : mains.front();
            for (auto const& f : files) {
                grouped.insert(f);
                if (f != main) sourcesOf[main].push_back(f);
            }
            // The directory names the program: the main file's name is replaced
            // by the directory's when the name is formed below.
            merged.emplace_back(main, key.second);
        }
        // The files the setting leaves as programs of their own, said once:
        // the reader of a suite that did not get one program per directory
        // learns which files and what does (§18 P1). A setting that changes
        // no program is a warning, which --strict refuses.
        std::map<std::filesystem::path, std::size_t> direct;
        for (auto const& [file, base] : testFiles)
            if (!grouped.contains(file)) ++direct[base];
        for (auto const& [base, n] : direct) {
            const auto where = base.lexically_relative(packageRoot).generic_string();
            if (groups.empty())
                mcpp::diag::degraded("test/programs", std::format(
                    "[test] programs = \"directory\" changes no program: the {} test file{} {} directly in {}/",
                    n, n == 1 ? "" : "s", n == 1 ? "is" : "are", where),
                    "each stays a program of its own, as without the setting",
                    "\"package\" makes the suite one program; a directory below it makes one of its files");
            else
                mcpp::diag::note("test/programs", std::format(
                    "[test] programs = \"directory\": {} file{} directly in {}/ stay{} program{} of {} own; "
                    "\"package\" makes the suite one program",
                    n, n == 1 ? "" : "s", where, n == 1 ? "s a" : "", n == 1 ? "" : "s",
                    n == 1 ? "its" : "their"));
        }
        std::erase_if(testFiles, [&](auto const& fb) { return grouped.contains(fb.first); });
        testFiles.insert(testFiles.end(), merged.begin(), merged.end());
    }

    result.targets.reserve(testFiles.size());
    // Names are compared as the file system that will hold the programs
    // compares them (plan's output_key): where it does not distinguish case,
    // `Math` and `math` are one program.
    const bool foldCase = folds_case(packageRoot);
    struct Seen { std::string name; std::filesystem::path main; };
    std::map<std::string, Seen> seenNames;
    for (auto const& [file, discoverBase] : testFiles) {
        auto lexical_relative = [&](const std::filesystem::path& base,
                                    std::string_view boundary)
            -> std::expected<std::filesystem::path, std::string> {
            auto relative = file.lexically_relative(base);
            auto first = relative.begin();
            if (relative.empty() || relative.is_absolute()
                || (first != relative.end() && *first == "..")) {
                return std::unexpected(std::format(
                    "test file '{}' escapes {} '{}'",
                    file.string(), boundary, base.string()));
            }
            return relative;
        };

        auto testRelative = lexical_relative(discoverBase, "its discover glob's directory");
        if (!testRelative) return std::unexpected(testRelative.error());
        auto mainRelative = lexical_relative(packageRoot, "package root");
        if (!mainRelative) return std::unexpected(mainRelative.error());

        const auto merged = sourcesOf.find(file);
        const bool directoryProgram = programs == "directory"
            && file.parent_path().lexically_normal() != discoverBase.lexically_normal();
        const auto named = programNameOf.find(file);
        auto name = named != programNameOf.end() ? named->second
                  : directoryProgram ? testRelative->parent_path().generic_string()
                                     : testRelative->replace_extension("").generic_string();
        if (auto [it, fresh] = seenNames.emplace(output_key(name, foldCase), Seen{name, *mainRelative}); !fresh) {
            return std::unexpected(std::format(
                "duplicate test name '{}': '{}' and '{}' map to the same name{} "
                "(a test's name is its path relative to the fixed directory of "
                "the [test] discover glob that found it)",
                name, it->second.main.generic_string(), mainRelative->generic_string(),
                it->second.name == name ? "" : " on a file system that does not distinguish case"));
        }

        mcpp::manifest::Target target;
        target.name = name;
        target.kind = mcpp::manifest::Target::TestBinary;
        target.main = mainRelative->string();
        if (merged != sourcesOf.end())
            for (auto const& f : merged->second)
                target.testSources.push_back(f.lexically_relative(packageRoot).string());
        if (packageManifest) {
            target.windowsCodePage = packageManifest->testWindowsCodePage;
            target.windowsLongPaths = packageManifest->testWindowsLongPaths;
            // `[test] main = { from }` and `[test] start` (design 2026-10-26
            // §24.4 item 6): the test file stays `main`, the translation unit
            // that is this test's own, and the beginning comes from the entry.
            target.mainFrom = packageManifest->testMainFrom;
            if (!packageManifest->testMainFrom.empty())
                target.mainDeclaredBy = "[test] main";
            target.start = packageManifest->testStart;
            if (!target.start.empty())
                target.startDeclaredBy = std::format("[test] start = \"{}\"", target.start);
        }
        for (std::size_t i = 0; i < globFlags.size(); ++i) {
            if (!globHits[i].contains(file)) continue;
            for (auto const& define : globFlags[i].defines)
                target.defines.push_back(define);
            for (auto const& flag : globFlags[i].cflags)
                target.cflags.push_back(flag);
            for (auto const& flag : globFlags[i].cxxflags)
                target.cxxflags.push_back(flag);
        }
        result.targets.push_back(std::move(target));
    }
    // A TEST'S NAME IS A PATH OF ITS PROGRAM (`bin/<name>`): one name that is
    // another's directory would make one program a directory of the other's.
    // The names are sorted: the first name below `<name>/` is the one to ask.
    for (auto it = seenNames.begin(); it != seenNames.end(); ++it) {
        auto next = seenNames.lower_bound(it->first + "/");
        if (next == seenNames.end() || !next->first.starts_with(it->first + "/")) continue;
        return std::unexpected(std::format(
            "test '{}' ({}) is a directory of test '{}' ({}): a test's name is the path of its "
            "program, and one cannot be both; move one of them",
            it->second.name, it->second.main.generic_string(), next->second.name, next->second.main.generic_string()));
    }
    return result;
}

} // namespace mcpp::build

// mcpp.build.test_targets: the predicates of `[target.<sel>.test]`, read as
// prepare reads every conditional section (mcpp#942). An implementation unit,
// so the evaluator stays out of the interface its importers read.

namespace mcpp::build {

std::expected<std::vector<std::string>, std::string>
conditional_test_globs(const mcpp::manifest::Manifest& m, std::string_view targetTriple) {
    std::vector<std::string> out;
    const auto ctx = cfgpred::context_for(targetTriple.empty() ? std::string_view(m.buildConfig.target)
                                                               : targetTriple);
    for (auto const& cc : m.conditionalConfigs) {
        if (cc.testDiscover.empty()) continue;
        // The tests are discovered before the graph is resolved, so a
        // target-side layer (`kernel-abi`, `c-abi`, ...) has no value yet; read
        // as false it would drop the tests without a word.
        if (cfgpred::uses_layer(cc.predicate))
            return std::unexpected(std::format(
                "[target.'{}'.test] names a target-side layer, which is resolved after the tests are "
                "discovered; select the tests by the target (os, arch, env, family, object-format)",
                cc.predicate));
        if (!cfgpred::matches(cc.predicate, ctx)) continue;
        out.insert(out.end(), cc.testDiscover.begin(), cc.testDiscover.end());
    }
    return out;
}

std::expected<std::vector<mcpp::manifest::DeployEntry>, std::string>
test_run_files(const mcpp::manifest::Manifest& m, std::string_view targetTriple) {
    std::vector<mcpp::manifest::DeployEntry> out = m.testFiles;
    const auto ctx = cfgpred::context_for(targetTriple.empty() ? std::string_view(m.buildConfig.target)
                                                               : targetTriple);
    for (auto const& cc : m.conditionalConfigs) {
        if (cc.testFiles.empty()) continue;
        if (cfgpred::uses_layer(cc.predicate))
            return std::unexpected(std::format(
                "[target.'{}'.test] files names a target-side layer; select the files by the target "
                "(os, arch, env, family, object-format)", cc.predicate));
        if (!cfgpred::matches(cc.predicate, ctx)) continue;
        out.insert(out.end(), cc.testFiles.begin(), cc.testFiles.end());
    }
    return out;
}

} // namespace mcpp::build
