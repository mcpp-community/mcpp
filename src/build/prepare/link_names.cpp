// mcpp.build.prepare:link_names -- the libraries a link names (SPEC-013 §9.2).
//
// A platform that links with ld.lld itself links an image that has no libraries
// of a system: a name a statement gives is the C library's, the graph's, a file
// a directory of the build holds or an action makes, or the build is refused
// before it links, naming who states it. The linker alone named a symbol, or
// `unable to find library -lX`, and not the statement that asked.

module mcpp.build.prepare;
import :state;

import std;
import mcpp.build.flags;
import mcpp.build.refusal;
import mcpp.manifest;
import mcpp.manifest.flag_words;
import mcpp.toolchain.target_rows;

namespace mcpp::build {
namespace {

// The names the build's C library answers from itself: its packages' statement
// (`[c-abi-link] names`) and the engine's data for its interface.
std::set<std::string> c_library_names(const PrepareState& state, const BuildPlan& plan) {
    std::set<std::string> out;
    auto const& cabi = plan.targetSide.cAbi;
    if (cabi.absent()) return out;
    for (auto name : mcpp::toolchain::target::c_library_link_names(cabi.interfaceName)) out.emplace(name);
    for (auto const& pkg : state.packages) out.insert_range(pkg.manifest.cAbiLinkNames);
    return out;
}

// The library targets of the graph's packages: what they define is the link's.
std::set<std::string> graph_library_names(const PrepareState& state) {
    std::set<std::string> out;
    for (std::size_t i = 1; i < state.packages.size(); ++i) {
        if (!state.compilesHere(i)) continue;
        for (auto const& t : state.packages[i].manifest.targets)
            if (t.kind == mcpp::manifest::Target::Library || t.kind == mcpp::manifest::Target::SharedLibrary)
                out.insert(t.name);
    }
    return out;
}

// Which statement names `name`: a dependency's, the platform's, or the root's.
std::string statement_of(const PrepareState& state, const BuildPlan& plan, const std::string& name) {
    const auto by_word = [&](const std::vector<std::string>& words) {
        return std::ranges::contains(named_libraries(words), name);
    };
    const auto word = std::format("`-l{}`", name);
    const auto key = std::format("`{}` of `[runtime] libraries`", name);
    for (std::size_t i = 1; i < state.packages.size(); ++i) {
        if (!state.compilesHere(i)) continue;
        auto const& m = state.packages[i].manifest;
        const auto who = std::format("{}@{}", m.package.name, m.package.version);
        if (std::ranges::contains(m.runtimeConfig.linkIntent.libraries, name))
            return std::format("{}, stated by {}", key, who);
        if (by_word(mcpp::manifest::flag_words(m.buildConfig.ldflags)))
            return std::format("{}, stated by {}", word, who);
    }
    if (by_word(plan.platform.fields.link.flags.value) || by_word(plan.platform.flags.ldflags))
        return std::format("{}, stated by the platform {}", word, plan.platform.display());
    const auto& root = plan.manifest.package;
    if (std::ranges::contains(plan.manifest.runtimeConfig.linkIntent.libraries, name))
        return std::format("{}, stated by {}@{}", key, root.name, root.version);
    return std::format("{}, stated by {}@{}", word, root.name, root.version);
}

// A word of `words` that is a compiler driver's, in a link the linker is started for: refused, naming who states it.
std::expected<void, std::string>
check_driver_words(const PrepareState& state, const BuildPlan& plan, const std::vector<std::string>& words) {
    auto word = driver_only_word(words);
    if (word.empty()) return {};
    std::string who;
    for (std::size_t i = 1; i < state.packages.size() && who.empty(); ++i) {
        if (!state.compilesHere(i)) continue;
        auto const& m = state.packages[i].manifest;
        if (auto own = driver_only_word(mcpp::manifest::flag_words(m.buildConfig.ldflags)); !own.empty()) {
            word = std::move(own);
            who = std::format("{}@{}", m.package.name, m.package.version);
        }
    }
    if (who.empty()) {
        const bool platforms = !driver_only_word(plan.platform.fields.link.flags.value).empty()
                            || !driver_only_word(plan.platform.flags.ldflags).empty();
        who = platforms ? std::format("the platform {}", plan.platform.display())
                        : std::format("{}@{}", plan.manifest.package.name, plan.manifest.package.version);
    }
    const auto t = target_of(state);
    refusal::record(refusal::Code::DriverWordInLink);
    return std::unexpected(std::format(
        "`{}`, stated by {}, is a word for a compiler driver, and the link of {} is started without one: the linker "
        "has no word for it.\n"
        "       State it only where a driver links, under [target.'cfg(not(os = \"{}\"))'.build].",
        word, who, t.str(), t.os));
}

} // namespace

std::expected<void, std::string>
check_named_libraries(PrepareState& state, BuildContext& ctx, bool linksSomething) {
    auto& plan = ctx.plan;
    if (plan.platform.fields.link.driver.value != "lld") return {};
    auto words = mcpp::manifest::flag_words(plan.manifest.buildConfig.ldflags);
    words.append_range(plan.platform.fields.link.flags.value);
    words.append_range(plan.platform.flags.ldflags);
    if (linksSomething)
        if (auto r = check_driver_words(state, plan, words); !r) return r;
    auto names = named_libraries(words);
    names.append_range(plan.linkIntent.libraries);
    auto dirs = plan.linkIntent.linkLibraryDirs;
    dirs.append_range(searched_directories(plan.projectRoot, words));
    auto answered = c_library_names(state, plan);
    answered.insert_range(graph_library_names(state));
    for (auto const& name : names) {
        if (names_its_file(name) || library_at_hand(plan, dirs, name)) continue;
        if (answered.contains(name)) {
            plan.answeredLibraries.insert(name);
            continue;
        }
        if (!linksSomething) continue;
        const auto t = target_of(state);
        refusal::record(refusal::Code::LibraryNotAtHand);
        return std::unexpected(std::format(
            "{}, has no source in the link of {}: an image links no library of a system, and no "
            "directory of this build holds lib{}.a or lib{}.so.\n"
            "       Depend on a package that provides it, or state it only where a system has it, under\n"
            "       [target.'cfg(not(os = \"{}\"))'.build] (a build program asks `mcpp::target()`, not a "
            "macro of its own).",
            statement_of(state, plan, name), t.str(), name, name, t.os));
    }
    return {};
}

} // namespace mcpp::build
