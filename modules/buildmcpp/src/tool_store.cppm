// mcpp.build.tool_store — where a dependency's HOST tools live, and how an
// entry gets filled.
//
// #355: a package can build a binary its consumers need at build time (protoc,
// grpc_cpp_plugin, flatc, moc, a transpiler). Until now a consumer had no way
// to reach it: `mcpp::dep_dir()` gives the dependency's SOURCE tree, and a
// dependency's `kind = "bin"` targets are never built at all (plan.cppm only
// walks the ROOT manifest's targets; the one exception, `kind = "shared"`, is
// built for the --target triple and so is useless as a host tool anyway).
//
// WHY IT CANNOT BE A NODE IN THE MAIN GRAPH
//
// Ordering. `build.mcpp` runs inside prepare (prepare.cppm's dep loop and root
// call site); the BuildPlan does not exist yet and build.ninja is written later
// still, in execute.cppm. Anything the main graph produces is therefore
// unavailable to the program that needs it. Add cross-compilation and it is not
// even the right binary: the main graph builds for --target, and a code
// generator has to run HERE.
//
// So the tool is produced by a NESTED build — the dependency package built as
// its own root, for the host, into a global store. That is Cargo's
// [build-dependencies], Bazel's exec configuration, vcpkg's `"host": true` and
// Conan's `tool_requires`, which is the whole industry's answer to this.
//
// WHAT MAKES IT CHEAP
//
// A tool is an EXECUTABLE, so it has zero ABI contact with the main build.
// The sub-build may therefore use the tool package's own [toolchain], its own
// profile, and its own resolution of its own dependencies — none of it has to
// agree with the consumer. (Contrast a `kind = "lib"` dependency, where every
// one of those must match.) That is what keeps this from needing a second
// coherent resolution universe.
//
// THE STORE IS THE INTERFACE
//
// An entry is `<key>/bin/<tool><exe>` plus an entry.json. How it gets filled is
// a provider detail: today `build-from-source` (a nested build) and `override`
// (the user pointed at an existing binary). A future `prebuilt-asset` provider
// — the descriptor ships a per-host binary, which is what protobuf upstream
// actually publishes — needs no change on the consumer side.
//
// See .agents/docs/2026-08-05-issue355-dependency-host-tools-design.md.

export module mcpp.build.tool_store;

import std;
import nlohmann.json;
import mcpp.build.unit_cache;   // Stamp
import mcpp.libs.entry_payloads;
import mcpp.manifest;

export namespace mcpp::build::tool_store {

// Bump ONLY when previously written entries become unusable (the layout or the
// key inputs changed shape). Deliberately not the mcpp release number: a tool
// binary's validity has nothing to do with mcpp's version.
inline constexpr int kEpoch = 1;

// How deep a tool request may nest before mcpp calls it a cycle. A tool
// package's own build.mcpp may legitimately need another tool (gRPC's needs
// protoc), so the limit cannot be 1 — but an unbounded chain is a bug, and
// hanging is a worse diagnostic than a named cycle.
inline constexpr int kMaxDepth = 4;

// One resolved tool: the package it came from, the target name, and the
// absolute path to the executable.
struct Tool {
    std::string           packageName;   // canonical FQN, e.g. "compat.protobuf"
    std::string           targetName;    // the [targets.X] name, e.g. "protoc"
    std::filesystem::path path;          // absolute path to the executable
    bool                  fromOverride = false;
};

// Everything that decides whether two requests are the same tool. Kept as a
// struct so the key inputs are recorded verbatim in entry.json and compared
// field by field on a hit — hash equality alone is never trusted (the
// discipline mcpp.bmi_cache established).
struct Key {
    int         epoch = kEpoch;
    std::string indexName;        // "compat" / "mcpplibs" / ...
    std::string packageName;      // canonical FQN
    std::string version;
    std::string targetName;
    std::string hostTriple;
    std::string compilerIdentity; // the HOST toolchain that will build it
    std::string profile;
    std::vector<std::string> features;   // resolved closure, sorted
    // The tool package's TRANSITIVE dependency closure, as sorted
    // `<name>@<version>` entries. Without it, bumping something the tool
    // depends on leaves a stale binary in the store — a silently wrong
    // artifact, the failure mode this project has paid for more than once.
    //
    // Transitive rather than direct-only: for an index package a frozen
    // version cannot change its own dependencies, so direct edges would do —
    // but a PATH dependency can, and then a change two levels down leaves the
    // tool's direct list untouched.
    std::vector<std::string> upstreamKeys;
    // Empty, but for an entry whose key another one of other inputs holds already: the
    // digest of what its build read (`Inputs`).
    std::string observed;
    // Beside the key, not in it (mcpp.libs.entry_payloads): the tool package's
    // payload, where it was packaged again under its version (mcpp#1140).
    mcpp::libs::entry_payloads::Payloads payloads;
};

std::string key_hex(const Key& k);
nlohmann::json to_json(const Key& k);

// A SOURCE TREE THAT HAS NO VERSION OF ITS OWN is named in a key by the digest
// of its content (`<version>+path.<digest>`), which the engine computes once for
// the build programs, this store and the dependency cache (mcpp.build
// source_digest, mcpp#974). A `git` package is keyed by its resolved commit.

// <cacheRoot>/tool/<index>/<pkg>@<ver>/<keyHex>/
std::filesystem::path entry_dir(const std::filesystem::path& cacheRoot, const Key& k);

// WHAT THE TOOL OF A `path` PACKAGE WAS BUILT FROM, beside its key (mcpp#1174).
//
// The key names the package's tree by content, which is known before a build
// and is not what the build reads: more, since an edit of a header no unit of
// the tool includes is another tree, and less, since a unit may include a file
// the tree does not hold. What the compiles read is known once they ran, and
// the entry states it, as the unit cache's manifests and a build program's
// record do. A tool is served from an entry whose files hold what they held;
// and the entry of an earlier content of the tree serves the present one when
// the trees have one shape (mcpp.build.source_digest) and those files hold.
struct Inputs {
    // A file, and its content. In a tree of the tool's packages, or in a
    // directory their manifests name: relative to the tool's package, so that
    // another checkout compares its own.
    struct Read {
        std::string file;   // UTF-8, `/` separators
        mcpp::build::unit_cache::Stamp stamp;
    };
    // Every step of the build was a compile or a link and stated what it read.
    // A build program, an action or a resource script reads what no record
    // names, so the entry of such a build serves its own tree alone.
    bool              whole = false;
    std::string       shape;    // of the trees of the tool's packages
    std::vector<Read> reads;
};

// Written before `write_entry`; an entry of a path package without them (an
// engine before 2026.12.29.2 wrote it) is built again.
void state_inputs(const std::filesystem::path& entryDir, const Inputs& inputs);
std::optional<Inputs> stated_inputs(const std::filesystem::path& entryDir);
// Whether every file read holds the content it held, `tree` being the tool's package here.
bool hold(const Inputs& inputs, const std::filesystem::path& tree);
// The files read, absolute.
std::vector<std::filesystem::path> files_of(const Inputs& inputs, const std::filesystem::path& tree);
// The digest of what was read, for `Key::observed`.
std::string digest_of(const Inputs& inputs);

// The key of `k` with each path package named without its content: the same for
// every content of the trees.
Key without_contents(Key k);

// An entry that serves `k`, the tool's package being at `tree` with the shape
// `shape`: `k`'s own directory, else one of an earlier content of the trees
// (the one `tree` uses, where several serve). nullopt: the tool is built.
std::optional<std::filesystem::path>
find_entry(const std::filesystem::path& cacheRoot, const Key& k, std::string_view shape,
           const std::filesystem::path& tree, std::string_view exeSuffix);

// <cacheRoot>/tool/.build/<16 hex>/ -- where one consumer builds one entry.
//
// NAMED WITHOUT THE CONTENT OF THE TREES (`without_contents`): the units of a
// tool are compiled in one directory whatever was edited, and the unit cache,
// whose key holds that directory, places those that read none of the edit.
//
// A SIBLING OF THE ENTRIES, NOT A CHILD OF ONE. The sub-build's own layout
// (`target/<triple>/<fingerprint>/obj/...`) is appended to this path, and the
// entry directory already spends its length on the index, the package, its
// version with the source stamp and the key: 133 characters on a Windows
// runner before the sub-build added its own (mcpp#641, item 3). The scratch
// needs none of those names, only an identity per (entry, consumer) pair, so
// that two projects building one tool at once do not share a ninja tree and a
// re-run reuses its own.
std::filesystem::path scratch_dir(const std::filesystem::path& cacheRoot,
                                  const std::filesystem::path& entryDir,
                                  const std::filesystem::path& consumerRoot);
std::filesystem::path bin_path(const std::filesystem::path& entryDir,
                               std::string_view toolName,
                               std::string_view exeSuffix);

// A complete, verified entry? (bin present AND entry.json records the same key
// inputs — never just the hash — AND every shared object the entry records is
// beside the tool.)
bool entry_valid(const std::filesystem::path& entryDir, const Key& k,
                 std::string_view toolName, std::string_view exeSuffix);

// The shared objects of the graph published beside the tool (mcpp#535), by
// file name under `bin/`; written before `write_entry`, read by `entry_valid`.
void record_shared_objects(const std::filesystem::path& entryDir,
                           const std::vector<std::string>& names);

// Writes the entry's record, and before it what each of `programs` holds, by
// size (`bin/<name>`: the tool and the shared objects published with it).
// `source` is the tree a `path` package was
// built from: it becomes a user of the entry and stops being one of the
// entries of the same package it used under another stamp
// (`<version>+path.<stamp>`), which are removed when no tree uses them -- a
// path package's every edit was a new key, and none was ever collected
// (mcpp#874); another checkout's build may still read one (mcpp#1025).
void write_entry(const std::filesystem::path& entryDir, const Key& k,
                 std::span<const std::string> programs, const std::filesystem::path& source = {});

// Marks the entry used now: `mcpp cache` collects by last use, and the
// record's time is that use (the record's content is the key, compared
// field by field, and does not change).
// A hit of the entry for the `path` package at `source`: the tree becomes one
// of its users and leaves the entries of its earlier contents
// (mcpp.libs.entry_users). Nothing for an index package.
void add_user(const std::filesystem::path& entryDir, const Key& k,
              const std::filesystem::path& source);

void touch(const std::filesystem::path& entryDir);

// ── Overrides (the escape hatch every comparable system provides) ──────────
//
// vcpkg has VCPKG_HOST_TRIPLET, CMake projects have LLVM_NATIVE_TOOL_DIR and
// QT_HOST_PATH, Cargo has `target = "target"`. Without one, a user whose tool
// cannot be built from source — or who simply already has the right binary —
// has no way forward at all.
//
// Resolution order (first hit wins):
//   1. MCPP_TOOL_<SANITIZED_PKG>_<SANITIZED_TOOL>   (env; CI / distro packaging)
//   2. [tools.overrides] "<pkg>:<tool>" = "<path>"  (manifest)
//
// An override deliberately does NOT enter the store key: it is an escape
// hatch, not a reproducible input, and pretending otherwise would let a local
// path silently decide a cached artifact's identity.
std::optional<std::filesystem::path>
find_override(const mcpp::manifest::Manifest& rootManifest,
              std::string_view packageName, std::string_view shortName,
              std::string_view toolName);

// MCPP_FEATURE_-style sanitizer, shared with the env contract so a name is
// spelled the same on both sides.
std::string sanitize_env(std::string s);

// The env var name a build.mcpp reads for this tool.
std::string env_var_name(std::string_view packageName, std::string_view toolName);
// What `dep_bin` reads when several packages answer that name (design
// 2026-11-21, build programs' inputs §3.7).
std::string ambiguous_env_var_name(std::string_view packageName, std::string_view toolName);

} // namespace mcpp::build::tool_store

module :private;

import mcpp.invocation;
import mcpp.libs.entry_sizes;
import mcpp.libs.entry_users;
import mcpp.toolchain.fingerprint;
import mcpplibs.os.fs;

namespace mcpp::build::tool_store {

namespace fs = std::filesystem;

std::string sanitize_env(std::string s) {
    for (auto& c : s)
        c = std::isalnum(static_cast<unsigned char>(c))
          ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : '_';
    return s;
}

std::string env_var_name(std::string_view packageName, std::string_view toolName) {
    return "MCPP_DEP_" + sanitize_env(std::string(packageName))
         + "_BIN_" + sanitize_env(std::string(toolName));
}

std::string ambiguous_env_var_name(std::string_view packageName, std::string_view toolName) {
    return "MCPP_DEP_AMBIGUOUS_" + sanitize_env(std::string(packageName))
         + "_BIN_" + sanitize_env(std::string(toolName));
}

nlohmann::json to_json(const Key& k) {
    nlohmann::json j;
    j["epoch"]             = k.epoch;
    j["index"]             = k.indexName;
    j["package"]           = k.packageName;
    j["version"]           = k.version;
    j["target"]            = k.targetName;
    j["host_triple"]       = k.hostTriple;
    j["compiler_identity"] = k.compilerIdentity;
    j["profile"]           = k.profile;
    j["features"]          = k.features;
    j["upstream_keys"]     = k.upstreamKeys;
    if (!k.observed.empty()) j["observed"] = k.observed;
    return j;
}

std::string key_hex(const Key& k) {
    return mcpp::toolchain::hash_string(to_json(k).dump());
}

fs::path entry_dir(const fs::path& cacheRoot, const Key& k) {
    return cacheRoot / "tool"
         / (k.indexName.empty() ? std::string("_") : k.indexName)
         / std::format("{}@{}", k.packageName, k.version)
         / key_hex(k);
}

fs::path scratch_dir(const fs::path& cacheRoot, const fs::path& entryDir,
                     const fs::path& consumerRoot) {
    // Identities, not narrow spellings: a home or project directory whose name
    // the Windows code page cannot spell must not throw here.
    const auto entry    = entryDir.lexically_normal().generic_u8string();
    const auto consumer = consumerRoot.lexically_normal().generic_u8string();
    std::string joined(reinterpret_cast<const char*>(entry.data()), entry.size());
    joined += '\n';
    joined.append(reinterpret_cast<const char*>(consumer.data()), consumer.size());
    return cacheRoot / "tool" / ".build" / mcpp::toolchain::hash_string(joined);
}

fs::path bin_path(const fs::path& entryDir, std::string_view toolName,
                  std::string_view exeSuffix) {
    return entryDir / "bin" / (std::string(toolName) + std::string(exeSuffix));
}

void record_shared_objects(const fs::path& entryDir, const std::vector<std::string>& names) {
    std::error_code ec;
    if (names.empty()) { fs::remove(entryDir / "shared-objects", ec); return; }
    fs::create_directories(entryDir, ec);
    std::ofstream os(entryDir / "shared-objects", std::ios::trunc);
    for (auto const& n : names) os << n << '\n';
}

namespace {

// The record of an entry whose programs are there and undamaged, made against the payloads there
// are now; a value that is no object otherwise.
nlohmann::json sound_record(const fs::path& entryDir, const Key& k,
                            std::string_view toolName, std::string_view exeSuffix) {
    // Each program and shared object there, and of the size it was published with: a machine that
    // stopped then leaves an empty file under its name (mcpp#1132).
    std::vector<std::string> programs{std::format("bin/{}{}", toolName, exeSuffix)};
    if (std::ifstream so(entryDir / "shared-objects"); so)
        for (std::string name; std::getline(so, name);)
            if (!name.empty()) programs.push_back("bin/" + name);
    if (!mcpp::libs::entry_sizes::damaged(entryDir, programs).empty()) return {};
    if (!mcpp::libs::entry_payloads::made_against(entryDir, entryDir / programs.front(), k.payloads)) return {};
    std::ifstream is(entryDir / "entry.json");
    return is ? nlohmann::json::parse(is, nullptr, false) : nlohmann::json{};
}

// `<version>+path.<digest>`, the digest dropped.
std::string without_content(std::string version) {
    constexpr std::string_view kPath = "+path.";
    if (const auto at = version.find(kPath); at != std::string::npos) version.resize(at + kPath.size());
    return version;
}

// A record without what names the contents of trees, to be compared with another's.
nlohmann::json without_contents(nlohmann::json record) {
    if (!record.is_object() || !record.value("version", nlohmann::json{}).is_string()
        || !record.value("upstream_keys", nlohmann::json{}).is_array())
        return {};
    record["version"] = without_content(record["version"].get<std::string>());
    for (auto& up : record["upstream_keys"])
        if (up.is_string()) up = without_content(up.get<std::string>());
    record.erase("observed");
    return record;
}

} // namespace

bool entry_valid(const fs::path& entryDir, const Key& k,
                 std::string_view toolName, std::string_view exeSuffix) {
    // Field-by-field, not hash-vs-hash: a directory named by a hash proves
    // only that someone once computed that hash. This is the same rule
    // bmi_cache follows and for the same reason.
    return sound_record(entryDir, k, toolName, exeSuffix) == to_json(k);
}

Key without_contents(Key k) {
    k.version = without_content(std::move(k.version));
    for (auto& up : k.upstreamKeys) up = without_content(std::move(up));
    k.observed.clear();
    return k;
}

namespace {
constexpr std::string_view kInputsFile = "inputs.tsv", kInputsHead = "mcpp-tool-inputs-v1";

fs::path file_at(const std::string& file, const fs::path& tree) {
    const auto p = mcpplibs::os::fs::from_utf8(file);
    return p.is_absolute() ? p : (tree / p).lexically_normal();
}
}

void state_inputs(const fs::path& entryDir, const Inputs& inputs) {
    std::error_code ec;
    fs::create_directories(entryDir, ec);
    std::ofstream out(entryDir / kInputsFile, std::ios::binary | std::ios::trunc);
    out << std::format("{}\t{}\t{}\n", kInputsHead, inputs.whole ? "whole" : "part", inputs.shape);
    for (auto const& r : inputs.reads)
        out << std::format("{}\t{}\t{}\t{}\n", r.stamp.size, r.stamp.mtime, r.stamp.digest, r.file);
}

std::optional<Inputs> stated_inputs(const fs::path& entryDir) {
    std::ifstream in(entryDir / kInputsFile, std::ios::binary);
    std::string line;
    const auto fields = [&](std::size_t count) {
        std::vector<std::string_view> out;
        std::string_view rest = line;
        for (; out.size() + 1 < count; ) {
            const auto tab = rest.find('\t');
            if (tab == std::string_view::npos) return std::vector<std::string_view>{};
            out.push_back(rest.substr(0, tab));
            rest.remove_prefix(tab + 1);
        }
        out.push_back(rest);
        return out;
    };
    if (!std::getline(in, line)) return std::nullopt;
    const auto head = fields(3);
    if (head.empty() || head[0] != kInputsHead) return std::nullopt;
    Inputs inputs{.whole = head[1] == "whole", .shape = std::string(head[2])};
    while (std::getline(in, line)) {
        const auto row = fields(4);
        if (row.empty()) return std::nullopt;
        Inputs::Read r{.file = std::string(row[3]), .stamp = {.digest = std::string(row[2])}};
        std::from_chars(row[0].data(), row[0].data() + row[0].size(), r.stamp.size);
        std::from_chars(row[1].data(), row[1].data() + row[1].size(), r.stamp.mtime);
        inputs.reads.push_back(std::move(r));
    }
    return inputs;
}

bool hold(const Inputs& inputs, const fs::path& tree) {
    return std::ranges::all_of(inputs.reads, [&](const Inputs::Read& r) {
        return mcpp::build::unit_cache::unchanged(file_at(r.file, tree), r.stamp);
    });
}

std::vector<fs::path> files_of(const Inputs& inputs, const fs::path& tree) {
    std::vector<fs::path> out;
    for (auto const& r : inputs.reads) out.push_back(file_at(r.file, tree));
    return out;
}

std::string digest_of(const Inputs& inputs) {
    std::string text;
    for (auto const& r : inputs.reads) text += std::format("{}\t{}\n", r.file, r.stamp.digest);
    return mcpp::toolchain::hash_string(text);
}

std::optional<fs::path> find_entry(const fs::path& cacheRoot, const Key& k, std::string_view shape,
                                   const fs::path& tree, std::string_view exeSuffix) {
    const auto own = entry_dir(cacheRoot, k);
    const bool sound = entry_valid(own, k, k.targetName, exeSuffix);
    // A versioned package's key names what it is made of.
    if (tree.empty()) return sound ? std::optional(own) : std::nullopt;
    if (sound)
        if (const auto inputs = stated_inputs(own); inputs && hold(*inputs, tree)) return own;
    // The entries of the package's trees: `<package>@<version>+path.<digest>/<key>/`.
    const auto prefix = std::format("{}@{}", k.packageName, without_content(k.version));
    const auto wanted = to_json(without_contents(k));
    const auto mine = to_json(k);
    std::vector<fs::path> serve;
    std::error_code ec, dec;
    for (auto const& content : fs::directory_iterator(own.parent_path().parent_path(), ec)) {
        if (!mcpplibs::os::fs::generic_utf8(content.path().filename()).starts_with(prefix)) continue;
        for (auto const& entry : fs::directory_iterator(content.path(), dec)) {
            const auto inputs = stated_inputs(entry.path());
            if (!inputs) continue;
            auto record = sound_record(entry.path(), k, k.targetName, exeSuffix);
            if (without_contents(record) != wanted) continue;
            record.erase("observed");
            if ((record == mine || (inputs->whole && inputs->shape == shape)) && hold(*inputs, tree))
                serve.push_back(entry.path());
        }
    }
    if (serve.empty()) return std::nullopt;
    const auto at = tree.lexically_normal().generic_u8string();
    const std::string user(at.begin(), at.end());
    const auto used = std::ranges::find_if(serve, [&](const fs::path& entry) {
        return std::ranges::contains(mcpp::libs::entry_users::users(entry), user);
    });
    return used != serve.end() ? *used : std::ranges::min(serve);
}

void write_entry(const fs::path& entryDir, const Key& k, std::span<const std::string> programs,
                 const fs::path& source) {
    std::error_code ec;
    fs::create_directories(entryDir, ec);
    mcpp::libs::entry_sizes::state(entryDir, programs);
    mcpp::libs::entry_payloads::state(entryDir, k.payloads);
    {
        std::ofstream os(entryDir / "entry.json", std::ios::trunc);
        if (os) os << to_json(k).dump(2) << '\n';
    }
    const auto plus = k.version.find("+path.");
    if (source.empty() || plus == std::string::npos) return;
    // The tree is a user of this entry and no longer of the ones it was built
    // into before (mcpp.libs.entry_users, the rule the dependency cache holds).
    mcpp::libs::entry_users::supersede(
        entryDir, std::format("{}@{}", k.packageName, k.version.substr(0, plus + 6)), source);
}

void add_user(const fs::path& entryDir, const Key& k, const fs::path& source) {
    const auto plus = k.version.find("+path.");
    if (source.empty() || plus == std::string::npos) return;
    // A hit under another digest than the tree's last one moves the tree as a
    // write does: a tree edited to the content another checkout stored hits
    // that entry, and the entry of its previous content goes once no tree uses it.
    mcpp::libs::entry_users::supersede(
        entryDir, std::format("{}@{}", k.packageName, k.version.substr(0, plus + 6)), source);
}

// The rule of mcpp::home::mark_used, which this module cannot import: the
// record's time, at most once in ten minutes.
void touch(const fs::path& entryDir) {
    std::error_code ec;
    const auto record = entryDir / "entry.json";
    const auto now = fs::file_time_type::clock::now();
    const auto was = fs::last_write_time(record, ec);
    if (ec || now - was < std::chrono::minutes(10)) return;
    fs::last_write_time(record, now, ec);
}

std::optional<fs::path>
find_override(const mcpp::manifest::Manifest& rootManifest,
              std::string_view packageName, std::string_view shortName,
              std::string_view toolName) {
    // 1. Environment — the CI / distro-packaging channel, and the one that
    //    works without editing a manifest you may not own.
    for (auto const& name : { std::string(packageName), std::string(shortName) }) {
        if (name.empty()) continue;
        auto var = "MCPP_TOOL_" + sanitize_env(name) + "_"
                 + sanitize_env(std::string(toolName));
        if (auto v = mcpp::invocation::get(var))
            return fs::path(*v);
    }
    // 2. [tools.overrides] in the ROOT manifest. Accepts both the canonical
    //    and the namespace-stripped spelling, matching how `tools = [...]`
    //    itself may be written.
    for (auto const& name : { std::string(packageName), std::string(shortName) }) {
        if (name.empty()) continue;
        auto it = rootManifest.toolOverrides.find(
            std::format("{}:{}", name, toolName));
        if (it != rootManifest.toolOverrides.end() && !it->second.empty())
            return fs::path(it->second);
    }
    return std::nullopt;
}

} // namespace mcpp::build::tool_store
