// payloads.cpp -- the payloads of a store a build reads, by the packaging revision that gave each its files (mcpp#1140).
//
// A store's directory names a version, and a newer revision of the version replaces the files under that name. What is
// kept by such a path was therefore kept too long: the package cache, the std cache and the unit cache served objects
// of the previous payload, and a build directory held them. Each takes the revision now, where it is above zero, from
// the list made here: a cache that is keyed by paths states it beside the key (mcpp.libs.entry_payloads).

module mcpp.build.prepare;
import :state;

import std;
import mcpp.provider.select;
import mcpp.runtime.binding;
import mcpp.toolchain.linkmodel;

namespace mcpp::build {

namespace fs = std::filesystem;

mcpp::libs::entry_payloads::Payloads PrepareState::StorePayload::stated() const {
    if (revision <= 0) return {};
    // WHEN IT WAS PUT IN PLACE IS ASKED OF THE PACKAGE'S DIRECTORY, which changes when a version enters or leaves it.
    // The payload's own changes with each registration of it, which writes its record again and none of its files.
    std::error_code ec;
    const auto at = fs::last_write_time(dir.parent_path(), ec);
    return {{name() + revision_suffix(revision)}, ec ? fs::file_time_type::max() : at};
}

mcpp::libs::entry_payloads::Payloads payload_of(const PrepareState& state, std::size_t pkgIdx) {
    if (pkgIdx >= state.packages.size()) return {};
    const auto dir = mcpp::provider::payload_holding(state.packages[pkgIdx].root);
    if (!dir) return {};
    return PrepareState::StorePayload{*dir, state.packages[pkgIdx].manifest.package.payloadRevision, false}.stated();
}

// Run once the graph and the toolchain are final, before anything is keyed by them.
void name_store_payloads(PrepareState& state) {
    std::map<fs::path, PrepareState::StorePayload> found;
    auto add = [&](const std::optional<fs::path>& dir, bool ofToolchain) {
        if (!dir) return;
        auto [it, made] = found.try_emplace(*dir, PrepareState::StorePayload{*dir, 0, ofToolchain});
        if (made) it->second.revision = std::max(0, mcpp::provider::revision_of(*dir).value_or(0));
        it->second.ofToolchain |= ofToolchain;
    };
    if (state.tc) {
        auto& tc = *state.tc;
        const auto& binding = state.targetRuntimeBinding ? *state.targetRuntimeBinding : state.runtimeBindingSnapshot;
        if (!tc.runtimeContractHash.empty()) tc.baseDigest = mcpp::runtime::base_digest(binding);
        // The compiler, the directories its compile line names, and the C library behind an environment's links.
        const auto compiler = mcpp::provider::payload_holding(tc.binaryPath);
        add(compiler, true);
        const mcpp::toolchain::PathEscape plain = [](const fs::path& p) { return p.generic_string(); };
        tc.payloads = {};
        std::string words;
        for (auto const& t : mcpp::toolchain::resolve_clang_driver(tc).compile_tokens(plain)) words += t + "\n";
        for (auto const& t : mcpp::toolchain::resolve_link_model(tc).compile_tokens(plain)) words += t + "\n";
        for (auto const& dir : mcpp::provider::payloads_named(words, state.storeRoots)) add(dir, true);
        for (auto const& dir : binding.libraryDirs) add(mcpp::provider::payload_holding(dir), true);
        for (auto const& [dir, payload] : found)
            if (dir != compiler) tc.payloads.join(payload.stated());
    }
    for (std::size_t i = 1; i < state.packages.size(); ++i) add(mcpp::provider::payload_holding(state.packages[i].root), false);
    state.storePayloads.clear();
    for (auto& [dir, payload] : found) state.storePayloads.push_back(std::move(payload));
}

namespace {

// The record's lines, `<directory>\t<revision>`.
std::map<std::string, std::string> read_payloads(std::string_view record) {
    std::map<std::string, std::string> out;
    std::istringstream lines{std::string(record)};
    for (std::string line; std::getline(lines, line);)
        if (const auto tab = line.rfind('\t'); tab != std::string::npos) out.emplace(line.substr(0, tab), line.substr(tab + 1));
    return out;
}

} // namespace

// Every payload, those as first packaged too: one newly read is told from one packaged again. What another selection
// of the workspace read stays, since its objects do.
std::string payloads_text(const PrepareState& state, std::string_view was) {
    auto recorded = read_payloads(was);
    for (auto const& p : state.storePayloads) recorded.insert_or_assign(p.dir.generic_string(), std::to_string(p.revision));
    std::string text;
    for (auto const& [dir, revision] : recorded) text += std::format("{}\t{}\n", dir, revision);
    return text;
}

std::optional<std::string> payload_replaced(const PrepareState& state, std::string_view record) {
    const auto recorded = read_payloads(record);
    for (auto const& p : state.storePayloads) {
        const auto was = recorded.find(p.dir.generic_string());
        if (was != recorded.end() && was->second != std::to_string(p.revision))
            return std::format("{} was packaged again (revision {}, was {})", p.name(), p.revision, was->second);
    }
    return std::nullopt;
}

} // namespace mcpp::build
