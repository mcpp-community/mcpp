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

namespace {

// A DESCRIPTION WRITES FILES INTO ITS PAYLOAD, and it changes while the version and the packaging revision stay: an
// index corrects a `config.h`. The files then hold other bytes under a path that says "never changes", and the unit
// cache served what was compiled over the previous ones (compat.ffmpeg, 2026-12-27: a header without a definition
// `utils.c` reads, and the build succeeded over the object of before).
std::string written_digest(const mcpp::manifest::Manifest& m) {
    std::string text;
    for (auto const& [path, content] : m.buildConfig.generatedFiles)
        text += std::format("{}\t{}\n{}", path.generic_string(), content.size(), content);
    return text.empty() ? text : mcpp::toolchain::hash_string(text);
}

} // namespace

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
    for (std::size_t i = 1; i < state.packages.size(); ++i) {
        const auto dir = mcpp::provider::payload_holding(state.packages[i].root);
        add(dir, false);
        if (dir) found.at(*dir).written = written_digest(state.packages[i].manifest);
    }
    state.storePayloads.clear();
    for (auto& [dir, payload] : found) state.storePayloads.push_back(std::move(payload));
}

namespace {

// The record's lines: `<directory>\t<revision>`, and `<directory>\twritten\t<digest>` for what the package's description
// writes into it. The second is a line of its own, since an mcpp before 2026.12.27.1 compares the first whole and keeps
// a line it does not look for: one that reads a directory by turns with this one empties nothing.
std::map<std::string, std::string> read_payloads(std::string_view record) {
    std::map<std::string, std::string> out;
    std::istringstream lines{std::string(record)};
    for (std::string line; std::getline(lines, line);)
        if (const auto tab = line.rfind('\t'); tab != std::string::npos) out.emplace(line.substr(0, tab), line.substr(tab + 1));
    return out;
}

std::string written_key(const PrepareState::StorePayload& p) { return p.dir.generic_string() + "\twritten"; }

} // namespace

// Every payload, those as first packaged too: one newly read is told from one packaged again. What another selection
// of the workspace read stays, since its objects do.
std::string payloads_text(const PrepareState& state, std::string_view was) {
    auto recorded = read_payloads(was);
    for (auto const& p : state.storePayloads) {
        recorded.insert_or_assign(p.dir.generic_string(), std::to_string(p.revision));
        if (p.written.empty()) recorded.erase(written_key(p));
        else recorded.insert_or_assign(written_key(p), p.written);
    }
    std::string text;
    for (auto const& [key, value] : recorded) text += std::format("{}\t{}\n", key, value);
    return text;
}

std::optional<std::string> payload_replaced(const PrepareState& state, std::string_view record) {
    const auto recorded = read_payloads(record);
    for (auto const& p : state.storePayloads) {
        if (const auto was = recorded.find(p.dir.generic_string()); was != recorded.end() && was->second != std::to_string(p.revision))
            return std::format("{} was packaged again (revision {}, was {})", p.name(), p.revision, was->second);
        // Without the line, that of an mcpp that does not write it, the directory is taken as it is.
        if (const auto was = recorded.find(written_key(p)); was != recorded.end() && was->second != p.written)
            return std::format("the description of {} writes other files into it", p.name());
    }
    return std::nullopt;
}

} // namespace mcpp::build
