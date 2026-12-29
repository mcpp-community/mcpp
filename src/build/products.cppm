// mcpp.build.products — the products of a build under the paths people name
// (design 2026-12-28 §2.4, §2.9).
//
// A configuration builds in a directory of its own, `target/.build/<key>/`,
// whose `bin/` holds what the build links and what a program needs beside it.
// When the build has succeeded, those files are PLACED: under
// `target/<target>/<profile>/bin/`, the engine's own placement, and in each
// directory a build program states (`mcpp::place_products`). One mechanism
// gives both, so a layout a plugin offers has the guarantees of the engine's:
//
//   * the path is a function of the target, the profile and the name. What it
//     holds is the product of the last build of that target and profile that
//     succeeded, whichever compiler, flags or level built it;
//   * a build that fails changes no product. Each file is replaced by a rename;
//   * a product is a file, never a link to a directory of the engine: a hard
//     link where the file system makes one, a copy elsewhere, so it can be
//     copied, packed or put into a container image as it stands;
//   * what was placed is recorded with the identity of its source, so the
//     products of another configuration replace these although nothing was
//     compiled and every time is older;
//   * a product no target makes any more is removed, when it is as it was
//     placed. A file nobody placed is never written over.
//
// TWO RECORDS. `<configuration>/products.json` says which names below `bin/`
// the targets make, by product directory, and which they made once and make no
// longer: ninja leaves the output of an edge that is gone, and such a file is
// not a product. `target/.products.json` says what was placed where, and which
// configuration the paths of each target and profile show.
export module mcpp.build.products;

import std;
import mcpp.build.plan;

export namespace mcpp::build::products {

// States what the plan's graph makes, in the configuration's record, and where
// its products are placed, in the plan's (`<state>/places.json`). `graph` is
// the text of its build.ninja. Two placements that would write one file are
// refused, naming both. Called when the graph is written; nothing for a plan
// whose products are not placed (`BuildPlan::productRoot` empty).
std::expected<void, std::string> declare(const BuildPlan& plan, std::string_view graph);

// Places the products of a build that succeeded. `state` is the plan's
// directory. Nothing to do costs one `stat` for each file.
std::expected<void, std::string> publish(const std::filesystem::path& project,
                                         const std::filesystem::path& configuration,
                                         const std::filesystem::path& state);

// The product paths of one build's files: `of` answers where a file below the
// configuration's directory is placed, relative to the project's root; empty
// when it is not placed.
class Paths {
public:
    Paths(const std::filesystem::path& configuration, const std::filesystem::path& state);
    std::filesystem::path of(const std::filesystem::path& file) const;
private:
    std::filesystem::path                                      configuration_;
    std::vector<std::pair<std::string, std::filesystem::path>> places_;   // the engine's, longest first
};

// The configurations the product paths show, by key: those the last successful
// build of each target and profile used.
std::set<std::string> shown(const std::filesystem::path& project);
// The target and profile a configuration was last built for (`<target>/<profile>`),
// empty for a directory no build declared.
std::string built_for(const std::filesystem::path& configuration);

// `mcpp clean`: removes what was placed outside `target/` and is as it was
// placed, and the directories that leaves empty. The files that were changed
// since are kept and named in `kept`.
struct Removed {
    std::size_t                        files = 0;
    std::vector<std::filesystem::path> kept;
};
Removed remove_placed(const std::filesystem::path& project);

// The outputs a graph's text states below `bin/`, unescaped.
std::vector<std::string> outputs(std::string_view graph);

} // namespace mcpp::build::products

module :private;

import nlohmann.json;
import mcpp.build.stage;            // same_content
import mcpp.home.files;
import mcpp.libs.copy;
import mcpp.libs.path_identity;
import mcpplibs.os.fs;

namespace mcpp::build::products {

namespace fs = std::filesystem;
using nlohmann::json;

namespace {

constexpr const char* kDeclared = "products.json";    // in a configuration's directory
constexpr const char* kPlaces   = "places.json";      // in a plan's
constexpr const char* kPlaced   = ".products.json";   // in target/
constexpr const char* kAside    = "aside";            // an entry whose earlier file was set aside

// A name in the records: UTF-8, with `/` on every system.
std::string text(const fs::path& p) { return mcpplibs::os::fs::generic_utf8(p.lexically_normal()); }
fs::path path(std::string_view s) { return mcpplibs::os::fs::from_utf8(s); }

json read(const fs::path& file) {
    const auto held = mcpp::home::read_whole(file);
    auto doc = json::parse(held.value_or("{}"), nullptr, false);
    return doc.is_object() ? doc : json::object();
}

// Written when it differs: the records are read far more often than changed.
bool write(const fs::path& file, const json& doc) {
    const auto now = doc.dump(1) + "\n";
    if (mcpp::home::read_whole(file) == now) return true;
    return mcpp::home::write_replacing(file, now);
}

std::set<std::string> names(const json& in, const char* key) {
    std::set<std::string> out;
    if (auto it = in.find(key); it != in.end() && it->is_array())
        for (auto const& e : *it)
            if (e.is_string()) out.insert(e.get<std::string>());
    return out;
}

// One writer of a project's records at a time, across processes and the
// threads of a build of several configurations.
mcpp::home::Turn turn(const fs::path& target) {
    return mcpp::home::Turn(target, ".products.lock",
                            {.resource = "the products of this project", .doing = "placing products"});
}

// The size and the time of a file: what tells a file that was written again.
json stamp(const fs::path& file) {
    std::error_code ec, tec;
    const auto size = fs::file_size(file, ec);
    const auto time = fs::last_write_time(file, tec);
    if (ec || tec) return nullptr;
    return json::array({size, time.time_since_epoch().count()});
}

bool below(const std::string& name, const std::string& dir) {
    return name.size() > dir.size() && name.starts_with(dir) && name[dir.size()] == '/';
}

// The product directories of a plan: `bin`, or each member's.
std::set<std::string> product_dirs(const BuildPlan& plan) {
    std::set<std::string> out;
    for (auto const& g : plan.linkGroups)
        if (!g.linkOnly) out.insert(text(g.productDir));
    if (out.empty()) out.insert(text(plan.productDir));
    return out;
}

// The product directory `name` belongs to: the longest of `dirs` it lies below.
std::string dir_of(const std::string& name, const std::set<std::string>& dirs) {
    std::string best;
    for (auto const& d : dirs)
        if (below(name, d) && d.size() > best.size()) best = d;
    return best;
}

// A file beside a program that is not of the product: the stamp of the placed
// DLLs, the lock of a unit two plans may write, the file a running program keeps.
bool is_mark(const std::string& name) {
    return name.ends_with(".dlls") || name.contains(".mcpp-") || mcpp::home::is_set_aside(name);
}

// Whether the linker writes over the file it finds, so that a second name of it
// would change with the next build before that build succeeds: link.exe does so
// for what it writes beside the image. The image itself is set aside first.
bool written_in_place(const fs::path& file) {
    const auto ext = mcpplibs::os::fs::utf8(file.extension());
    return ext == ".pdb" || ext == ".lib" || ext == ".exp" || ext == ".ilk";
}

// The files below `from` that are not in another product directory: by name
// relative to `from`, links to directories as links.
void walk(const fs::path& from, const std::set<fs::path>& others, std::vector<fs::path>& out) {
    std::error_code ec;
    for (fs::recursive_directory_iterator it(from, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code sec;
        const auto status = it->symlink_status(sec);
        if (fs::is_directory(status)) {
            if (others.contains(it->path())) it.disable_recursion_pending();
            continue;
        }
        out.push_back(it->path().lexically_relative(from));
    }
}

// The text of a link that stays within the tree `from`, which the same link in
// the placed tree reaches too; nothing for any other file.
std::optional<fs::path> inner_link(const fs::path& from, const fs::path& file) {
    std::error_code ec;
    if (!fs::is_symlink(file, ec)) return std::nullopt;
    const auto to = fs::read_symlink(file, ec);
    if (ec || to.is_absolute()) return std::nullopt;
    const auto reached = (file.parent_path() / to).lexically_normal().lexically_relative(from);
    if (reached.empty() || *reached.begin() == "..") return std::nullopt;
    return to;
}

// Places one file; true when the earlier one was set aside (mcpp::home::set_aside).
std::expected<bool, std::string> put(const fs::path& from, const fs::path& to, const std::optional<fs::path>& link) {
    std::error_code ec;
    fs::create_directories(to.parent_path(), ec);
    auto tmp = to;
    tmp += std::format(".{:x}.tmp", std::random_device{}());
    if (link) {
        fs::create_symlink(*link, tmp, ec);
    } else {
        const bool copied = written_in_place(from);
        if (!copied) fs::create_hard_link(from, tmp, ec);
        if (copied || ec) ec = mcpp::libs::copy::file(from, tmp);
    }
    // A directory an earlier product left where a file is placed now.
    std::error_code dec;
    if (!ec && fs::is_directory(fs::symlink_status(to, dec))) fs::remove_all(to, dec);
    std::error_code rec;
    if (!ec) {
        if (mcpp::home::replace_file_within(tmp, to, ec, std::chrono::milliseconds{100})) return false;
        // A program that runs may keep its file under another name only.
        const auto aside = mcpp::home::set_aside(to);
        if (mcpp::home::replace_file(tmp, to, ec)) return true;
        if (!aside.empty()) fs::rename(aside, to, rec);
    }
    fs::remove(tmp, rec);
    return std::unexpected(std::format(
        "cannot place {}: {}\n"
        "  from: {}\n"
        "  help: another program holds the file open: end it and build again",
        mcpplibs::os::fs::utf8(to), ec.message(), mcpplibs::os::fs::utf8(from)));
}

// Removes a placed file; the name goes at least, where a running program keeps the file.
bool take_away(const fs::path& file, const json& entry) {
    std::error_code ec;
    if (entry.value(kAside, false)) mcpp::home::drop_set_aside(file);
    if (fs::remove(file, ec)) return true;
    mcpp::home::set_aside(file);
    return !fs::exists(fs::symlink_status(file, ec));
}

// Whether a placed file is as it was placed.
bool untouched(const fs::path& file, const json& entry) {
    std::error_code ec;
    if (auto it = entry.find("link"); it != entry.end())
        return fs::is_symlink(file, ec) && it->is_string()
            && text(fs::read_symlink(file, ec)) == it->get<std::string>();
    return !fs::is_symlink(file, ec) && stamp(file) == entry.value("placed", json());
}

void remove_empty_above(const fs::path& file, const fs::path& stop) {
    std::error_code ec;
    for (auto dir = file.parent_path(); dir != stop && dir.has_relative_path() && fs::is_empty(dir, ec) && !ec;
         dir = dir.parent_path())
        if (!fs::remove(dir, ec)) return;
}

// A file placed before where a directory of `name` is now: a program `e2e` that
// became the programs of a directory `e2e/`.
void clear_above(json& files, const fs::path& project, const fs::path& name) {
    for (auto above = name.parent_path(); !above.empty(); above = above.parent_path()) {
        const auto old = files.find(text(above));
        if (old == files.end() || !untouched(project / above, *old)) continue;
        if (take_away(project / above, *old)) files.erase(old);
    }
}

std::string of_entry(const json& entry, const char* key) { return entry.value(key, std::string{}); }

} // namespace

std::vector<std::string> outputs(std::string_view graph) {
    std::vector<std::string> out;
    for (std::size_t at = 0; at < graph.size();) {
        auto end = graph.find('\n', at);
        if (end == std::string_view::npos) end = graph.size();
        const auto line = graph.substr(at, end - at);
        at = end + 1;
        if (!line.starts_with("build ")) continue;
        std::string word;
        const auto flush = [&] {
            if (word.starts_with("bin/")) out.push_back(word);
            word.clear();
        };
        for (std::size_t i = 6; i < line.size(); ++i) {
            const char c = line[i];
            if (c == '$' && i + 1 < line.size()) { word += line[++i]; continue; }
            if (c == ':') break;
            if (c == ' ' || c == '|') { flush(); continue; }
            word += c;
        }
        flush();
    }
    std::ranges::sort(out);
    out.erase(std::ranges::unique(out).begin(), out.end());
    return out;
}

// A LINKER WRITES NO FILE OVER A DIRECTORY, and no directory is made over a file.
// Both are left by an earlier graph of the configuration that gave the name the
// other form: the member `view` had `bin/view/`, and a test `view` was added.
static void make_way(const fs::path& configuration, const std::set<std::string>& files) {
    std::error_code ec;
    for (auto const& name : files) {
        const auto file = configuration / path(name);
        if (fs::is_directory(fs::symlink_status(file, ec))) fs::remove_all(file, ec);
        for (auto above = file.parent_path(); above != configuration && above.has_relative_path(); above = above.parent_path())
            if (fs::is_regular_file(fs::symlink_status(above, ec))) fs::remove(above, ec);
    }
}

std::expected<void, std::string> declare(const BuildPlan& plan, std::string_view graph) {
    if (plan.productRoot.empty()) return {};
    const auto dirs = product_dirs(plan);

    // What the graph makes, by product directory, a test's files apart; and
    // what it links, of which one path has one.
    std::set<std::string> tests, linked;
    for (auto const& lu : plan.linkUnits)
        for (auto const& file : {lu.output, lu.programDatabase, lu.importLibrary})
            if (!file.empty()) (lu.kind == LinkUnit::TestBinary ? tests : linked).insert(text(file));
    const auto is_test = [&](const std::string& name) {
        return tests.contains(name) || std::ranges::any_of(tests, [&](const std::string& t) {
                   return name.size() > t.size() && name.starts_with(t) && name[t.size()] == '.';
               });
    };
    std::map<std::string, std::set<std::string>> made, tested;
    for (auto const& name : outputs(graph)) {
        const auto dir = dir_of(name, dirs);
        if (dir.empty() || is_mark(name)) continue;
        (is_test(name) ? tested : made)[dir].insert(name.substr(dir.size() + 1));
    }

    make_way(plan.outputDir, linked);
    make_way(plan.outputDir, tests);

    // Two placements of this plan that link one file: the engine's own differ
    // by their product directory, so one of the two is a build program's. What
    // is only copied beside two programs -- a shared library both load, the DLLs
    // of the C++ runtime -- is one file as long as its content is one, which
    // `publish` sees.
    struct Place { std::string from, to, by; };
    std::vector<Place> places;
    for (auto const& d : dirs) places.push_back({d, text(plan.productRoot / path(d)), {}});
    for (auto const& p : plan.productPlaces)
        if (dirs.contains(text(p.from))) places.push_back({text(p.from), text(p.to), p.by});
    std::map<std::string, const Place*> writer;
    const auto said = [](const Place& p) {
        return p.by.empty() ? std::string("the engine") : std::format("the build program of `{}`", p.by);
    };
    for (auto const& p : places)
        for (auto const& name : made[p.from]) {
            if (!linked.contains(p.from + "/" + name)) continue;
            const auto [it, first] = writer.emplace(text(path(p.to) / path(name)), &p);
            if (first || (it->second->from == p.from && it->second->to == p.to)) continue;
            return std::unexpected(std::format(
                "two products are placed at `{}`: `{}/{}` by {}, and one of `{}` by {}.\n"
                "       Rename one of the targets, or place the two packages in different directories.",
                it->first, p.from, name, said(p), it->second->from, said(*it->second)));
        }

    // The configuration's record: what is made now replaces what was made, by
    // kind, and what was made and is made no longer is remembered as retired. A
    // plan without tests says nothing of them.
    const auto target = plan.projectRoot / "target";
    const auto held = turn(target);
    if (held.failure()) return std::unexpected(held.failure()->message());
    const auto file = plan.outputDir / kDeclared;
    auto doc = read(file);
    doc["schemaVersion"] = 1;
    doc["of"] = text(plan.productRoot.lexically_relative("target"));
    auto& byDir = doc["dirs"];
    for (auto const& d : dirs) {
        auto& entry = byDir[d];
        const auto wasMade = names(entry, "made"), wasTested = names(entry, "tests");
        const auto nowMade = tests.empty() ? made[d] : wasMade;
        const auto nowTested = tests.empty() ? wasTested : tested[d];
        auto retired = names(entry, "retired");
        retired.insert_range(wasMade);
        retired.insert_range(wasTested);
        std::erase_if(retired, [&](const std::string& n) {
            return nowMade.contains(n) || nowTested.contains(n) || made[d].contains(n);
        });
        entry = {{"made", nowMade}, {"tests", nowTested}, {"retired", retired}};
    }
    auto list = json::array();
    for (auto const& p : places) list.push_back({{"from", p.from}, {"to", p.to}, {"by", p.by}});
    if (!write(file, doc)
        || !write(plan.state_dir() / kPlaces, {{"schemaVersion", 1}, {"of", doc["of"]}, {"places", list}}))
        return std::unexpected(std::format("cannot write the record of the products in {}",
                                           mcpplibs::os::fs::utf8(plan.outputDir)));
    return {};
}

namespace {

// Places what `plan` states and takes away what it placed before and places no
// longer. `record` says what stands where at every return, that of a refusal too.
std::expected<void, std::string> place_all(const fs::path& project, const fs::path& configuration,
                                           const json& plan, json& record) {
    const auto dirs = read(configuration / kDeclared).value("dirs", json::object());
    const auto key = configuration.filename().string();
    const auto of = of_entry(plan, "of");
    auto& files = record["files"];

    std::set<std::string> placed, covered;
    for (auto const& place : plan["places"]) {
        const auto from = of_entry(place, "from"), to = of_entry(place, "to"), by = of_entry(place, "by");
        covered.insert(from);
        const auto entry = dirs.value(from, json::object());
        auto left_out = names(entry, "retired");
        if (!by.empty()) left_out.insert_range(names(entry, "tests"));
        std::set<fs::path> others;
        for (auto it = dirs.begin(); it != dirs.end(); ++it)
            if (below(it.key(), from)) others.insert(configuration / path(it.key()));

        const auto source = configuration / path(from);
        std::vector<fs::path> found;
        walk(source, others, found);
        for (auto const& name : found) {
            if (is_mark(text(name)) || left_out.contains(text(name))) continue;
            const auto src = source / name;
            const auto shownAt = text(path(to) / name);
            const auto dst = project / path(shownAt);
            const auto link = inner_link(source, src);
            const auto was = files.find(shownAt);
            const auto now = stamp(src);
            json entryNow{{"of", of}, {"from", from}, {"to", to}, {"by", by}, {"key", key}, {"source", now}};
            if (link) entryNow["link"] = text(*link);
            if (!placed.insert(shownAt).second) {
                if (mcpp::build::stage::same_content(src, dst)) continue;
                return std::unexpected(std::format(
                    "two different files are placed at `{}`: that of `{}`, and that of `{}`.\n"
                    "       Place the two packages in different directories.", shownAt, of_entry(files[shownAt], "from"), from));
            }
            // What an earlier placement set aside goes once nothing holds it.
            if (was != files.end() && was->value(kAside, false) && !mcpp::home::drop_set_aside(dst)) entryNow[kAside] = true;
            if (was != files.end() && untouched(dst, *was)) {
                const bool same = link ? was->contains("link") && (*was)["link"] == entryNow["link"]
                                       : !was->contains("link") && of_entry(*was, "key") == key
                                             && was->value("source", json()) == now && !now.is_null();
                if (same) {
                    entryNow["placed"] = was->value("placed", json());
                    *was = std::move(entryNow);
                    continue;
                }
            }
            std::error_code ec;
            const bool there = fs::exists(fs::symlink_status(dst, ec));
            // THE SAME FILE ALREADY: the record was lost, or another placement
            // of this build gave it.
            const bool identical = there && !link && mcpp::libs::path_identity::same(src, dst);
            if (there && !identical && !by.empty()) {
                const bool ours = was != files.end();
                const bool another = ours && of_entry(*was, "from") != from;
                if ((!ours || another) && !mcpp::build::stage::same_content(src, dst))
                    return std::unexpected(another
                        ? std::format("`{}` is a product of `{}`, and the build program of `{}` places another there.\n"
                                      "       Rename one of the targets, or run `mcpp clean` when the first is made no longer.",
                                      shownAt, of_entry(*was, "from"), by)
                        : std::format("`{}` was not placed by mcpp, and the build program of `{}` places a product there.\n"
                                      "       Move the file, or place the products in another directory.", shownAt, by));
            }
            if (!identical) {
                clear_above(files, project, path(shownAt));
                const auto aside = put(src, dst, link);
                if (!aside) return std::unexpected(aside.error());
                if (*aside) entryNow[kAside] = true;
            }
            entryNow["placed"] = link ? json(nullptr) : stamp(dst);
            files[shownAt] = std::move(entryNow);
        }
    }

    // What these product directories placed before and place no longer.
    for (auto it = files.begin(); it != files.end();) {
        auto const& entry = it.value();
        const bool here = of_entry(entry, "of") == of && covered.contains(of_entry(entry, "from"));
        if (!here || placed.contains(it.key())) { ++it; continue; }
        const auto file = project / path(it.key());
        if (untouched(file, entry) && take_away(file, entry)) remove_empty_above(file, project);
        it = files.erase(it);
    }
    for (auto const& from : covered) record["builds"][of][from] = key;
    return {};
}

} // namespace

std::expected<void, std::string> publish(const fs::path& project, const fs::path& configuration,
                                         const fs::path& state) {
    const auto plan = read(state / kPlaces);
    if (!plan.contains("places")) return {};
    const auto target = project / "target";
    const auto held = turn(target);
    if (held.failure()) return std::unexpected(held.failure()->message());

    auto record = read(target / kPlaced);
    record["schemaVersion"] = 1;
    if (!record["files"].is_object()) record["files"] = json::object();
    // WRITTEN WHERE ONE FILE COULD NOT BE PLACED AS WELL: those placed before it
    // are this program's, and the build after the cause is gone replaces them.
    const auto done = place_all(project, configuration, plan, record);
    if (!write(target / kPlaced, record) && done)
        return std::unexpected(std::format("cannot write {}", mcpplibs::os::fs::utf8(target / kPlaced)));
    return done;
}

Paths::Paths(const fs::path& configuration, const fs::path& state) : configuration_(configuration) {
    const auto places = read(state / kPlaces).value("places", json::array());
    for (auto const& place : places)
        if (of_entry(place, "by").empty()) places_.emplace_back(of_entry(place, "from"), path(of_entry(place, "to")));
    std::ranges::sort(places_, std::greater{}, [](auto const& p) { return p.first.size(); });
}

fs::path Paths::of(const fs::path& file) const {
    const auto name = text(file.lexically_relative(configuration_));
    for (auto const& [from, to] : places_)
        if (below(name, from)) return to / path(name.substr(from.size() + 1));
    return {};
}

std::set<std::string> shown(const fs::path& project) {
    std::set<std::string> out;
    const auto builds = read(project / "target" / kPlaced).value("builds", json::object());
    for (auto const& byDir : builds)
        for (auto const& key : byDir)
            if (key.is_string()) out.insert(key.get<std::string>());
    return out;
}

std::string built_for(const fs::path& configuration) { return of_entry(read(configuration / kDeclared), "of"); }

Removed remove_placed(const fs::path& project) {
    Removed out;
    const auto files = read(project / "target" / kPlaced).value("files", json::object());
    for (auto it = files.begin(); it != files.end(); ++it) {
        auto const& name = it.key();
        if (below(name, "target")) continue;
        const auto file = project / path(name);
        std::error_code ec;
        if (!fs::exists(fs::symlink_status(file, ec))) continue;
        if (!untouched(file, it.value())) { out.kept.push_back(path(name)); continue; }
        if (take_away(file, it.value())) ++out.files;
        remove_empty_above(file, project);
    }
    return out;
}

} // namespace mcpp::build::products
