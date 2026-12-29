// build_dir.cpp -- a configuration's build directory over time (design
// 2026-10-31 §8, 2026-11-12 §17): named by its lineage, emptied when its
// compiler changes, taking over a directory an earlier mcpp named by the whole
// fingerprint, and what it records for the next build and for `mcpp clean --stale`.

module mcpp.build.prepare;
import :state;

import std;
import mcpp.bmi_cache.maintenance;   // dir_size, human_bytes
import mcpp.build.dirlock;
import mcpp.build.graph_engine;
import mcpp.build.stopped;
import mcpp.build.plan;
import mcpp.build.prepare_inputs;    // product_root
import mcpp.build.products;
import mcpp.build.reproducibility;
import mcpp.build.target_layout;
import mcpp.manifest;
import mcpp.build.cache_key;         // kCacheEpoch: the epoch the graph's engine link carries
import mcpp.home.files;
import mcpp.log;
import mcpp.toolchain.fingerprint;
import mcpp.ui;

namespace mcpp::build {

namespace {

using mcpp::toolchain::lineage_text, mcpp::toolchain::toolchain_text, mcpp::toolchain::base_text;
// The payloads the builds of a directory read, each with its packaging revision (payloads.cpp).
constexpr const char* kPayloads = "payloads";
// What a compiled file of the directory is made against (fingerprint.cppm, `base_text`).
constexpr const char* kBaseRecord = "toolchain.base";

// THE COMPILER RECORDS OF THE PREDECESSOR ARE NOT TAKEN OVER. Beside each object
// a split compile keeps its slot's records (`<object>.sched.*`, compiler
// transactions): the attempt's transaction, its completion certificate, its
// status and the BMI it preserved. They name the predecessor's paths, and a
// certificate that names another directory's object is refused at the next
// build's admission ("cached compiler certificate does not name its own
// object") -- every build of the configuration after an mcpp upgrade failed so.
// They describe attempts made there, and none is running (the predecessor's
// lock is held), so they are removed: an object they would have admitted is
// compiled again.
void drop_compiler_records(const std::filesystem::path& objects) {
    namespace fs = std::filesystem;
    std::error_code ec;
    std::vector<fs::path> records;
    for (fs::recursive_directory_iterator it(objects, ec), end; !ec && it != end; it.increment(ec)) {
        const auto name = it->path().filename().string();
        if (name.ends_with(".sched") || name.find(".sched.") != std::string::npos) records.push_back(it->path());
    }
    for (const auto& r : records) {
        std::error_code rec;
        fs::remove_all(r, rec);
    }
}

std::string read_small(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

// `text` without its line `<key> ...`.
std::string without_line(std::string_view text, std::string_view key) {
    std::string out;
    for (auto const part : std::views::split(text, '\n')) {
        const std::string_view line(part.begin(), part.end());
        if (line.empty() || (line.starts_with(key) && line.substr(key.size()).starts_with(' '))) continue;
        out += line;
        out += '\n';
    }
    return out;
}

// A RECORD AN EARLIER MCPP WROTE (before 2026.11.13.1) states fewer lines: its
// lineage no `base`, its toolchain no `runtime`. It is read on the lines it states, so
// that an upgrade takes the directory over rather than leaving it beside a new
// one (measured: the 753 MB directory of mcpp's own build an earlier mcpp of
// this release wrote, left). A base switched since is in the commands that
// name it, which ninja compiles again.
bool same_record(std::string_view was, std::string_view now, std::string_view added) {
    if (was == now) return true;
    const bool states = was.starts_with(std::string(added) + " ")
                     || was.find(std::format("\n{} ", added)) != std::string_view::npos;
    return !was.empty() && !states && was == without_line(now, added);
}

// Whether the records `was` (`toolchain`) and `base` (`toolchain.base`) of a
// directory state the toolchain and the base this build has. A directory an
// mcpp before 2026.12.26.1 wrote has no `base`: its `runtime` line, the whole
// contract, stands for it.
bool same_toolchain(std::string_view was, std::string_view base, const mcpp::toolchain::Fingerprint& fp) {
    const auto now = toolchain_text(fp);
    if (base.empty()) return same_record(was, now, "runtime");
    return base == base_text(fp) && without_line(was, "runtime") == without_line(now, "runtime");
}

} // namespace

// A DIRECTORY AN EARLIER MCPP NAMED BY THE WHOLE FINGERPRINT (before
// 2026.11.13.1) or kept at `target/<target>/<key>` (before 2026.12.29.1), or one
// this configuration left under another name, is taken over once by the lineage
// it records; from then on the name holds.
// What a directory's record says changed: the base when only its line differs
// (a base rewritten in place), the toolchain otherwise.
std::string_view what_changed(std::string_view was, std::string_view now) {
    return without_line(was, "runtime") == without_line(now, "runtime") ? "the base" : "the toolchain";
}

void adopt_predecessor_dir(const PrepareState& state, const std::filesystem::path& outputDir) {
    namespace fs = std::filesystem;
    std::error_code ec;
    // A directory without a graph is not yet a build: the fast path takes the
    // lock of the directory the record names before it finds no graph there.
    if (fs::exists(outputDir / "build.ninja", ec)) return;
    // A directory named by the whole fingerprint holds what those inputs made
    // and continues no other (`reproducibility = "strict"`).
    if (state.reproducibility == mcpp::build::reproducibility::Level::Strict) return;
    const auto lineage = lineage_text(state.fp);
    std::optional<fs::path> best;
    fs::file_time_type bestTime{};
    for (auto const& d : target_layout::configurations(state.workRoot / "target")) {
        std::error_code dec;
        if (d == outputDir || !same_record(read_small(d / "lineage"), lineage, "base")) continue;
        // The one this configuration used last: build.ninja is written by every plan.
        const auto t = fs::last_write_time(d / "build.ninja", dec);
        if (!dec && (!best || t > bestTime)) { best = d; bestTime = t; }
    }
    if (!best) return;
    // A predecessor another build holds is left to it; this build opens its own.
    auto held = mcpp::home::FileLock::try_acquire(*best, mcpp::build::dirlock::kLockName);
    if (!held) return;
    const auto shown = best->lexically_relative(state.workRoot).generic_string();
    const auto was_toolchain = read_small(*best / "toolchain");
    const bool sameToolchain = same_toolchain(was_toolchain, read_small(*best / kBaseRecord), state.fp);
    if (sameToolchain) {
        // Its entries move in, one rename each, beside the lock this build
        // may already have created there.
        fs::create_directories(outputDir, ec);
        const auto lock = std::string(mcpp::build::dirlock::kLockName);
        for (auto const& e : fs::directory_iterator(*best, ec)) {
            const auto name = e.path().filename().string();
            if (name == lock || name == lock + ".owner") continue;
            std::error_code mec;
            fs::remove_all(outputDir / name, mec);
            fs::rename(e.path(), outputDir / name, mec);
        }
        drop_compiler_records(outputDir / "obj");
        mcpp::log::info("build/dir", std::format("{} continues as {}", shown,
                        outputDir.lexically_relative(state.workRoot).generic_string()));
    }
    held.reset();
    const auto bytes = sameToolchain ? 0 : mcpp::bmi_cache::dir_size(*best);
    fs::remove_all(*best, ec);
    // `target/<target>/`, which an earlier mcpp made for the directory alone.
    std::error_code pec;
    if (fs::is_empty(best->parent_path(), pec) && !pec) fs::remove(best->parent_path(), pec);
    if (!sameToolchain && !ec)
        mcpp::ui::status("Replaced", std::format(
            "{} ({}): {} changed, and nothing compiled there is reused", shown,
            mcpp::bmi_cache::human_bytes(bytes),
            what_changed(was_toolchain, toolchain_text(state.fp))));
}

std::filesystem::path renew_build_dir(const PrepareState& state, const std::filesystem::path& outputDir) {
    namespace fs = std::filesystem;
    const auto was = read_small(outputDir / "toolchain");
    // THE MACHINE STOPPED UNDER ITS LAST BUILD (mcpp#1132): files written then may be empty under
    // their names. What the caches hold is asked of them again, each file by its size.
    const bool stopped = mcpp::build::stopped::under(outputDir);
    // A PAYLOAD PACKAGED AGAIN HAS OTHER FILES UNDER ITS OWN PATH (mcpp#1140): no command changed, and an archive's
    // files may keep their times, so no edge of the graph sees it.
    const auto replaced = payload_replaced(state, read_small(outputDir / kPayloads));
    if (stopped || replaced || (!was.empty() && !same_toolchain(was, read_small(outputDir / kBaseRecord), state.fp))) {
        // Held by this build (dirlock): nothing else writes here.
        const auto bytes = mcpp::bmi_cache::dir_size(outputDir);
        std::error_code ec;
        for (auto const& e : fs::directory_iterator(outputDir, ec)) {
            if (mcpp::build::dirlock::of_holds(e.path().filename().string())) continue;
            std::error_code rec;
            fs::remove_all(e.path(), rec);
        }
        mcpp::build::stopped::settle(outputDir);
        mcpp::ui::status("Replaced", std::format(
            "{} ({}): {}, and nothing compiled there is reused",
            outputDir.lexically_relative(state.workRoot).generic_string(), mcpp::bmi_cache::human_bytes(bytes),
            stopped ? std::string("the machine stopped during its last build")
            : replaced ? *replaced
                       : std::format("{} changed", what_changed(was, toolchain_text(state.fp)))));
    } else if (const auto fp = read_small(outputDir / "fingerprint"); !fp.empty() && fp != state.fp.hex + "\n") {
        // Another mcpp, std module or runtime contract continues here: the
        // compiler records describe the attempts of the build before, as those
        // of a directory taken over do.
        drop_compiler_records(outputDir / "obj");
    }
    return mcpp::build::graph_engine::refresh(outputDir, mcpp::build::cache_key::kCacheEpoch);
}

// What this configuration uses beside its directory (`mcpp clean --stale`); its
// lineage and toolchain, which the next build of the configuration reads; and
// the whole fingerprint, which the directory's name no longer states.
// A file of the directory written whole: beside it, then renamed over it, so a
// build that shares the directory never reads half of it.
void write_whole(const std::filesystem::path& file, const std::string& text) {
    std::error_code ec;
    auto tmp = file;
    tmp += std::format(".{:x}", std::random_device{}());
    { std::ofstream(tmp, std::ios::binary | std::ios::trunc) << text; }
    std::filesystem::rename(tmp, file, ec);
    if (ec) std::filesystem::remove(tmp, ec);
}

bool build_dir_needs_whole(const PrepareState& state, const std::filesystem::path& outputDir) {
    namespace fs = std::filesystem;
    std::error_code ec;
    // A directory without a graph may be taken over from its predecessor; one
    // of another toolchain is emptied; one of another fingerprint drops the
    // compiler records; one whose engine link is another engine's is relinked.
    // One the machine stopped under is emptied.
    if (!fs::exists(outputDir / "build.ninja", ec)) return true;
    if (mcpp::build::stopped::under(outputDir)) return true;
    if (read_small(outputDir / "toolchain") != toolchain_text(state.fp)) return true;
    if (read_small(outputDir / kBaseRecord) != base_text(state.fp)) return true;
    if (payload_replaced(state, read_small(outputDir / kPayloads))) return true;
    if (read_small(outputDir / "fingerprint") != state.fp.hex + "\n") return true;
    return !mcpp::build::graph_engine::current(outputDir, mcpp::build::cache_key::kCacheEpoch);
}

void place_plan_products(const PrepareState& state, BuildPlan& plan) {
    // A plan that only describes, the build programs' own graph, a host tool's
    // build and a plan in a directory of its own have no product of the project.
    auto const& o = state.overrides;
    if (o.describes() || o.build_program_graph || o.tool_depth != 0 || !o.work_dir.empty()) return;
    plan.productRoot = product_root(*state.tc, state.effectiveProfile);
    const auto place = [&](const mcpp::manifest::Manifest& m, const std::filesystem::path& from) {
        for (auto const& to : m.buildConfig.productPlaces) plan.productPlaces.push_back({from, to, m.package.name});
    };
    const std::filesystem::path bin("bin");
    if (!state.workspacePlan()) return place(*state.m, bin);
    for (std::size_t i = 1; i < state.packages.size(); ++i)
        if (auto const& p = state.packages[i]; p.selectedMember)
            place(p.manifest, p.memberProducts.empty() ? bin : bin / p.memberProducts);
}

bool place_products(const BuildContext& ctx) {
    auto placed = mcpp::build::products::publish(ctx.projectRoot, ctx.outputDir, ctx.plan.state_dir());
    if (!placed) mcpp::ui::error(placed.error());
    return placed.has_value();
}

void record_build_dir(const PrepareState& state, const BuildPlan& plan, const std::filesystem::path& outputDir,
                      const std::filesystem::path& stateDir) {
    std::string uses;
    for (auto const& h : state.usedProgramOut) uses += "out " + h + "\n";
    for (auto const& g : state.usedHostGroups) uses += "host " + g + "\n";
    // The build-cache entries it used: the sweep after a build marks them used
    // for a build that replays this graph without planning.
    auto records = state.usedCacheRecords;
    if (state.describedStdModule)
        records.insert((state.describedStdModule->cacheDir / "std-module.json").string());
    for (auto const& r : records) uses += "cache " + r + "\n";
    // The payloads of this plan, which the fast path compares (mcpp#1140).
    for (auto const& p : state.storePayloads)
        uses += std::format("payload {}\t{}\n", p.dir.generic_string(), p.revision);
    // What the builds of its path packages' tools read, which no edge of the graph does (mcpp#1174).
    for (auto const& file : state.toolReads) uses += "read " + file + "\n";
    // Its package instances, in the configuration's directory (mcpp#1159).
    for (auto const& [_, dir] : plan.instanceDirs) uses += std::format("instance {}\n", dir);
    std::error_code uec;
    // A plan of its own lists what it uses in its directory (the sweeps read
    // every plan's list).
    const auto usesDir = stateDir.empty() ? outputDir : outputDir / stateDir;
    std::filesystem::create_directories(usesDir, uec);
    std::ifstream in(usesDir / "uses.list", std::ios::binary);
    const std::string was{std::istreambuf_iterator<char>(in), {}};
    in.close();
    // Written when it is absent too: an empty list states that nothing is used.
    if (was != uses || !std::filesystem::exists(usesDir / "uses.list", uec))
        write_whole(usesDir / "uses.list", uses);
    else
        mcpp::home::mark_used(usesDir / "uses.list");   // its time is the plan's last use
    for (auto const& [name, text] : {std::pair{"lineage", lineage_text(state.fp)},
                                      std::pair{"toolchain", toolchain_text(state.fp)},
                                      std::pair{kBaseRecord, base_text(state.fp)},
                                      std::pair{kPayloads, payloads_text(state, read_small(outputDir / kPayloads))},
                                      std::pair{"fingerprint", state.fp.hex + "\n"}})
        if (read_small(outputDir / name) != text) write_whole(outputDir / name, text);
}

} // namespace mcpp::build
