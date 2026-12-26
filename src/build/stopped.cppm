// mcpp.build.stopped — whether the machine stopped under a build of a directory (mcpp#1132).
//
// mcpp and the compilers write a file beside its name and rename it. The end of a process undoes
// nothing of that; the end of the machine does: what was written in the last seconds lies under its
// name after the restart, empty and with a current time, and a build takes it for up to date
// (measured: 29 of 1769 objects, and every record of the compilers that ran).
//
// A HOLDER OF THE DIRECTORY STATES ITS BOOT THERE, as the name of an empty file. A file system's
// journal keeps names in the order they were made, so a statement made before an output is there
// whenever the output's name is, while the bytes of either may not be. The statement goes with the
// hold and leaves `ended.<boot>`. What the next holder finds says how the last one ended:
//
//   a statement of this boot       its process was ended; what it wrote is whole
//   a statement of another boot    the machine stopped during the build; nothing here is trusted
//   `ended` of another boot        the build was over, but the machine may have stopped in the
//                                  seconds after it: an output that is empty says so
export module mcpp.build.stopped;

import std;

export namespace mcpp::build::stopped {

// Where a directory holds its statements; a renewal of the directory keeps it.
inline constexpr std::string_view kDirName = ".mcpp-running";

// The statement of one hold of `outputDir`, taken back when the hold ends.
class Statement {
public:
    explicit Statement(const std::filesystem::path& outputDir);
    ~Statement();
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;

private:
    std::filesystem::path file_;
};

// Whether the machine stopped under a build of `outputDir`, or in the seconds after one. A holder
// that is not alone may see a statement of a running build whose boot is not told apart from
// another (a clock set meanwhile): only a holder that is alone acts on the answer.
bool under(const std::filesystem::path& outputDir);

// The statements earlier holds left are removed: the holder is alone, and the directory is emptied
// or was found whole.
void settle(const std::filesystem::path& outputDir);

} // namespace mcpp::build::stopped

module :private;

import mcpp.invocation;

namespace mcpp::build::stopped {

namespace {

namespace fs = std::filesystem;

constexpr std::string_view kEnded = "ended.";

// The boot this process runs in: the system's own name of it where a file states one (Linux), else
// the second the machine was started, as the wall clock and the clock that counts from the start
// give it.
const std::string& boot() {
    static const std::string identity = [] {
        std::ifstream in("/proc/sys/kernel/random/boot_id");
        if (std::string id; std::getline(in, id) && !id.empty()) return "b" + id;
        namespace c = std::chrono;
        const auto started = c::system_clock::now().time_since_epoch()
                           - c::duration_cast<c::system_clock::duration>(c::steady_clock::now().time_since_epoch());
        return std::format("t{}", c::duration_cast<c::seconds>(started).count());
    }();
    return identity;
}

// Two names of one boot. A start computed from two clocks moves with the wall clock's corrections; a
// machine does not start twice within these seconds.
bool same_boot(std::string_view a, std::string_view b) {
    if (a == b) return true;
    std::int64_t ta = 0, tb = 0;
    if (!a.starts_with('t') || !b.starts_with('t')) return false;
    std::from_chars(a.data() + 1, a.data() + a.size(), ta);
    std::from_chars(b.data() + 1, b.data() + b.size(), tb);
    return (ta > tb ? ta - tb : tb - ta) <= 20;
}

// An output that no compiler, archiver or linker leaves empty.
bool is_empty_output(const fs::directory_entry& e, const fs::path& outputDir) {
    static constexpr std::string_view kinds[] = {".o", ".obj", ".gcm", ".pcm", ".ifc", ".a", ".lib",
                                                 ".so", ".dylib", ".dll", ".exe", ".oke", ".okso"};
    std::error_code ec;
    if (!e.is_regular_file(ec) || ec || e.file_size(ec) != 0 || ec) return false;
    const auto kind = e.path().extension().string();
    return std::ranges::contains(kinds, kind)
        || (kind.empty() && e.path().parent_path() == outputDir / "bin");
}

bool holds_empty_output(const fs::path& outputDir) {
    std::error_code ec;
    for (fs::recursive_directory_iterator it(outputDir, ec), end; !ec && it != end; it.increment(ec))
        if (is_empty_output(*it, outputDir)) return true;
    return false;
}

} // namespace

Statement::Statement(const fs::path& outputDir) {
    static std::atomic<unsigned> count{0};
    std::error_code ec;
    fs::create_directories(outputDir / kDirName, ec);
    file_ = outputDir / kDirName / std::format("{}.{}.{}", boot(), mcpp::invocation::process_id(), count++);
    std::ofstream(file_, std::ios::binary);
}

Statement::~Statement() {
    std::error_code ec;
    const auto ended = file_.parent_path() / (std::string(kEnded) + boot());
    if (!fs::exists(ended, ec)) std::ofstream(ended, std::ios::binary);
    fs::remove(file_, ec);
}

bool under(const fs::path& outputDir) {
    std::error_code ec;
    std::vector<fs::path> ended;
    for (auto const& e : fs::directory_iterator(outputDir / kDirName, ec)) {
        const auto name = e.path().filename().string();
        const bool over = name.starts_with(kEnded);
        const auto of = over ? std::string_view(name).substr(kEnded.size()) : std::string_view(name).substr(0, name.find('.'));
        if (same_boot(of, boot())) continue;
        if (!over) return true;
        ended.push_back(e.path());
    }
    if (ended.empty()) return false;
    if (holds_empty_output(outputDir)) return true;
    // Whole: not looked through again in this boot.
    for (auto const& e : ended) fs::remove(e, ec);
    return false;
}

void settle(const fs::path& outputDir) {
    const auto own = std::format("{}.{}.", boot(), mcpp::invocation::process_id());
    std::error_code ec;
    std::vector<fs::path> left;
    for (auto const& e : fs::directory_iterator(outputDir / kDirName, ec))
        if (!e.path().filename().string().starts_with(own)) left.push_back(e.path());
    for (auto const& f : left) fs::remove(f, ec);
}

} // namespace mcpp::build::stopped
