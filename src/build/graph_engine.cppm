// mcpp.build.graph_engine -- the engine a build directory's graph runs
// (design 2026-11-12 §17, W1).
//
// The graph runs this engine in its commands -- the capped compile
// (`$mcpp __compiler-cap ... -- <compiler>`), BMI comparison, link wrapping,
// staging, module bindings -- and ninja compares each command with the one it
// last ran. This engine's own path changes with each release
// (`xim-x-mcpp/<version>/bin/mcpp`), so a graph that named it there changed
// every command on an upgrade, and every unit was compiled again although the
// compiler would have written the same objects (measured: every unit of a
// workspace's members). The graph names the build directory's own link to the
// engine instead, which the planner makes current under the directory's lock:
// a command then changes with its compiler, its flags and its files. The link's
// path carries the epoch of what the engine writes (kCacheEpoch, which the
// planner passes): a release that changes what the engine's steps write bumps
// it, and every edge runs again.
//
// An engine that is an ok image (design 2026-12-18 D9) is started by a runner:
// the link is then the runner under the name of its role, `okrun`, with the
// image beside it, and a step starts the two words `<okrun> <image>` (design
// 2026-12-21 D10). A runner chooses its role by the name it is started under:
// xlings' entry program started as `mcpp` is a shim, which hands the call to
// the xlings image of `$HOME` and fails where there is none (mcpp#1114 A4), and
// okrun 0.8.3 started as `mcpp` reads no launch record. Started as `okrun` with
// the image as its first argument, every runner runs the image. The commands
// do not change with the runner's path either.
export module mcpp.build.graph_engine;

import std;
import mcpplibs.os;

export namespace mcpp::build::graph_engine {

// The link a build directory's graph names: `<dir>/engine/epoch-<N>/mcpp`, or
// where this engine is an ok image, the runner `<dir>/engine/epoch-<N>/okrun`.
std::filesystem::path link(const std::filesystem::path& outputDir, int epoch);

// The words a step starts the engine with, the link first: the link alone, or
// where this engine is an ok image the runner and the image beside it.
std::vector<std::filesystem::path> words(const std::filesystem::path& link);

// Makes the link this engine -- a hard link where the file system makes one,
// else a copy, with the libraries a native engine on Windows loads from its own
// directory -- and returns what the graph names: the link, or this engine's
// own path when neither could be made. Called under the directory's lock.
std::filesystem::path refresh(const std::filesystem::path& outputDir, int epoch);

// The link at `to` (the path a plan's graph names), made again where it is
// missing: a cold build (`--cache off`) empties the directory after the plan
// named it. Returns `to`, or the running engine's own path when no link can be
// made there.
std::filesystem::path place(const std::filesystem::path& to);

// Whether `named`, the engine a graph names, is this engine: its own path, or
// a link that is the same file or a copy of it.
bool is_this_engine(const std::filesystem::path& named);

// Whether the directory's link of `epoch` is this engine already: `refresh`
// then changes nothing (a build that shares the directory asks first).
bool current(const std::filesystem::path& outputDir, int epoch);

} // namespace mcpp::build::graph_engine

module :private;

import mcpp.diag;
import mcpp.invocation;
import mcpp.toolchain.platform;
import mcpp.libs.copy;

namespace mcpp::build::graph_engine {

namespace {
namespace fs = std::filesystem;

// The same file, or a copy of its size and time.
bool same_file(const fs::path& a, const fs::path& b) {
    std::error_code ec;
    if (fs::equivalent(a, b, ec) && !ec) return true;
    std::error_code s1, s2, t1, t2;
    return fs::file_size(a, s1) == fs::file_size(b, s2) && !s1 && !s2
        && fs::last_write_time(a, t1) == fs::last_write_time(b, t2) && !t1 && !t2;
}

// This engine as it is started: its program, and the image that program runs
// where this mcpp is an ok image started by a runner.
struct Running {
    fs::path program;
    fs::path image;
};
Running running() {
    const auto command = mcpp::invocation::self_command();
    Running r;
    if (!command.empty()) r.program = command.front();
    if (command.size() > 1) r.image = command[1];
    return r;
}

// Beside the runner of an engine that is an image: the image, as `mcpp` with its
// own extension.
fs::path image_beside(const fs::path& link, const fs::path& image) {
    return link.parent_path() / ("mcpp" + image.extension().string());
}

bool same_engine(const fs::path& link, const Running& r) {
    if (!same_file(link, r.program)) return false;
    if (r.image.empty()) return true;
    return same_file(image_beside(link, r.image), r.image);
}
} // namespace

std::filesystem::path link(const std::filesystem::path& outputDir, int epoch) {
    const std::string_view role = running().image.empty() ? "mcpp" : "okrun";
    return outputDir / "engine" / std::format("epoch-{}", epoch)
         / (std::string(role) + std::string(mcpplibs::os::conventions().exe_suffix));
}

std::vector<std::filesystem::path> words(const std::filesystem::path& link) {
    const auto r = running();
    if (r.image.empty()) return {link};
    // The engine's own runner and image where no link could be made.
    if (link == r.program) return {r.program, r.image};
    return {link, image_beside(link, r.image)};
}

bool is_this_engine(const std::filesystem::path& named) {
    const auto r = running();
    return (r.image.empty() && named == r.program) || same_engine(named, r);
}

namespace {
// What the link is made from: the running engine's file, or, where that file
// was replaced while it ran (Linux names it `<path> (deleted)`, as when an
// engine rebuilds itself in its own repository), the running image itself. An
// engine started by a runner reads its files where they are: procfs names the
// runner's process.
std::filesystem::path source_of(const std::filesystem::path& self, bool started_by_runner) {
    std::error_code ec;
    if (started_by_runner || std::filesystem::is_regular_file(self, ec)) return self;
    // A system that presents the running image as a file (procfs) reads it
    // there whether or not its path still names it.
    const std::filesystem::path image{"/proc/self/exe"};
    if (std::filesystem::is_regular_file(image, ec)) return image;
    return self;
}

// `to` as a hard link to `self` where the file system makes one, else a copy
// carrying its time.
std::error_code link_or_copy(const fs::path& self, const fs::path& to, bool started_by_runner) {
    const auto from = source_of(self, started_by_runner);
    std::error_code ec;
    fs::create_directories(to.parent_path(), ec);
    ec.clear();
    if (from == self) fs::create_hard_link(from, to, ec);
    if (from != self || ec) {
        ec.clear();
        ec = mcpp::libs::copy::file(from, to);
        if (!ec && from == self) fs::last_write_time(to, fs::last_write_time(self, ec), ec);
        // The copy keeps whether its source may be started, and the source may be the
        // image the runner loaded, which is not itself a program: the copy is marked as the
        // program it is, where the volume records it.
        if (!ec) ec = mcpp::libs::copy::mark_executable(to);
    }
    return ec;
}

bool is_library(const fs::path& p) {
    auto ext = p.extension().u8string();
    for (auto& c : ext) if (c >= u8'A' && c <= u8'Z') c = static_cast<char8_t>(c - u8'A' + u8'a');
    return ext == u8".dll";
}

// The libraries beside a native engine on Windows, beside its link too. The loader looks in
// the directory of the program it starts first, and a build places a program's C++ runtime
// there; a link elsewhere without them did not start where the system holds no copy of that
// runtime (measured: 0xC0000135, STATUS_DLL_NOT_FOUND, for every step the graph wrapped).
std::error_code libraries_beside(const fs::path& program, const fs::path& to) {
    std::error_code walk;
    for (fs::directory_iterator it(program.parent_path(), walk), end; !walk && it != end; it.increment(walk)) {
        std::error_code kind;
        const auto& p = it->path();
        if (!it->is_regular_file(kind) || kind || !is_library(p)) continue;
        if (auto ec = link_or_copy(p, to.parent_path() / p.filename(), false)) return ec;
    }
    return walk;
}
} // namespace

std::filesystem::path place(const std::filesystem::path& to) {
    const auto r = running();
    if (same_engine(to, r)) return to;
    const bool image = !r.image.empty();
    std::error_code ec = link_or_copy(r.program, to, image);
    // A host without a recorded library path (no rpath) finds a program's libraries beside it.
    if (!ec && !image && !mcpp::toolchain::platform::supports_rpath())
        ec = libraries_beside(r.program, to);
    if (!ec && image) ec = link_or_copy(r.image, image_beside(to, r.image), image);
    if (!ec) return to;
    std::error_code rec;
    fs::remove(to, rec);
    if (!image) {
        mcpp::diag::degraded("build/engine",
                             std::format("the build directory's link to this mcpp could not be made: {}", ec.message()),
                             "the graph names this mcpp's own path, so the next mcpp compiles every unit again");
        return r.program;
    }
    // An image has no path of its own a step can start: the graph names the link, and a step
    // that runs the engine fails naming it.
    mcpp::diag::degraded("build/engine",
                         std::format("the build directory's runner and image of this mcpp could not be made: {}",
                                     ec.message()),
                         "the steps that run mcpp cannot start it, and the build fails at the first of them");
    return to;
}

bool current(const std::filesystem::path& outputDir, int epoch) {
    return same_engine(link(outputDir, epoch), running());
}

std::filesystem::path refresh(const std::filesystem::path& outputDir, int epoch) {
    const auto to = link(outputDir, epoch);
    if (same_engine(to, running())) return to;
    std::error_code ec;
    // A link of another epoch is named by no graph this engine writes.
    fs::remove_all(to.parent_path().parent_path(), ec);
    return place(to);
}

} // namespace mcpp::build::graph_engine
