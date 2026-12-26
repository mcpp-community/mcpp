// mcpp.invocation — the environment of this invocation of mcpp.
//
// mcpp states variables for itself and for every program it starts: the home
// it uses (MCPP_HOME), the constraints of the run (MCPP_OFFLINE,
// MCPP_DENY_EFFECTS), a hook's variables, a toolchain's PATH on Windows. It
// does not write them into its own process environment: mcpplibs.os reads that
// environment once, as it was given, and a program it starts receives what
// its caller states (design 2026-10-26 §25.3). This module is the statement:
// an override of the started environment, read by every lookup mcpp makes and
// given to every program mcpp starts.
export module mcpp.invocation;

import std;
import mcpplibs.os.platform;
import mcpplibs.os.env;
import mcpplibs.os.process;

export namespace mcpp::invocation {

// A variable's value: this invocation's statement, else the environment mcpp
// was started with. Unset and empty are one answer, nullopt.
std::optional<std::string> get(std::string_view name);

// States a variable for this invocation and every program it starts.
void set(std::string name, std::string value);
// States that a variable is absent, whatever mcpp was started with.
void unset(std::string name);

// Every variable whose name begins with `prefix`, as `NAME=value`, sorted,
// empty values left out: for an identity that changes when any of a family of
// variables does.
std::vector<std::string> with_prefix(std::string_view prefix);

// The statements, as a started program receives them: a value sets the
// variable, nullopt removes it.
std::vector<std::pair<std::string, std::optional<std::string>>> overrides();

// A variable stated for a scope, the previous statement restored after it.
class ScopedEnv {
public:
    ScopedEnv(std::string name, std::optional<std::string> value);
    ~ScopedEnv();
    ScopedEnv(const ScopedEnv&) = delete;
    ScopedEnv& operator=(const ScopedEnv&) = delete;
private:
    std::string name_;
    std::optional<std::optional<std::string>> previous_;   // the statement before, if any
};

// A directory named by a variable; nothing when it is unset or empty.
std::optional<std::filesystem::path> env_directory(std::string_view name);

// `dir` before PATH, for this invocation's lookups and its programs.
void prepend_path(const std::filesystem::path& dir);

// A program found on this invocation's PATH (with PATHEXT on Windows).
std::optional<std::filesystem::path> which(std::string_view program);

// The file this program was started from: as an ok image, the image.
std::filesystem::path self_exe_path();

// The files this program is started from, absolute: the program, and, for an ok
// image, the runner that runs it and the image; the runner alone where it
// carries the image (design 2026-12-18 D9).
struct Started {
    std::filesystem::path program;
    std::filesystem::path image;   // empty for a program of the system
};
Started started();

// The words that start this program again as `name`, before its own arguments.
// A runner takes the image and its name by its own words: the entry of an
// xlings home runs an image under its own name too, and takes a file as its
// first word for a command of xlings (mcpp#1133).
std::vector<std::string> self_command(std::string_view name);

// The identifier the system gives this process.
long process_id();

} // namespace mcpp::invocation

module :private;

import mcpplibs.os.fs;

// mcpp.invocation over mcpplibs.os: the started environment read through
// os::env, the statements held here.

namespace mcpp::invocation {

namespace {

namespace os = mcpplibs::os;

// Names compare without case on Windows, as the system compares them.
std::string key_of(std::string_view name) {
    std::string k(name);
    if (os::host() == os::platform::windows)
        for (auto& c : k) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return k;
}

struct Statement {
    std::string name;                  // as stated
    std::optional<std::string> value;  // nullopt: absent
};

std::shared_mutex g_lock;
std::map<std::string, Statement>& statements() {
    static std::map<std::string, Statement> s;
    return s;
}

std::optional<std::optional<std::string>> stated(std::string_view name) {
    std::shared_lock g(g_lock);
    auto& s = statements();
    if (auto it = s.find(key_of(name)); it != s.end()) return it->second.value;
    return std::nullopt;
}

}  // namespace

std::optional<std::string> get(std::string_view name) {
    if (auto s = stated(name)) {
        if (!*s || (*s)->empty()) return std::nullopt;
        return **s;
    }
    auto v = os::env::get(name);
    if (!v || v->empty()) return std::nullopt;
    return v;
}

void set(std::string name, std::string value) {
    std::unique_lock g(g_lock);
    auto k = key_of(name);
    statements()[k] = Statement{ std::move(name), std::move(value) };
}

void unset(std::string name) {
    std::unique_lock g(g_lock);
    auto k = key_of(name);
    statements()[k] = Statement{ std::move(name), std::nullopt };
}

std::vector<std::string> with_prefix(std::string_view prefix) {
    std::map<std::string, std::string> seen;   // key -> NAME=value
    for (auto& e : os::env::variables()) {
        const auto eq = e.find('=');
        if (eq == std::string::npos || eq + 1 == e.size()) continue;
        if (!std::string_view(e).starts_with(prefix)) continue;
        seen[key_of(std::string_view(e).substr(0, eq))] = e;
    }
    {
        std::shared_lock g(g_lock);
        for (auto& [k, st] : statements()) {
            if (!std::string_view(st.name).starts_with(prefix)) continue;
            if (!st.value || st.value->empty()) seen.erase(k);
            else seen[k] = st.name + "=" + *st.value;
        }
    }
    std::vector<std::string> out;
    for (auto& [k, e] : seen) out.push_back(e);
    std::ranges::sort(out);
    return out;
}

std::vector<std::pair<std::string, std::optional<std::string>>> overrides() {
    std::shared_lock g(g_lock);
    std::vector<std::pair<std::string, std::optional<std::string>>> out;
    for (auto& [k, st] : statements()) out.emplace_back(st.name, st.value);
    return out;
}

ScopedEnv::ScopedEnv(std::string name, std::optional<std::string> value) : name_(std::move(name)) {
    previous_ = stated(name_);
    if (value) set(name_, *value);
    else unset(name_);
}

ScopedEnv::~ScopedEnv() {
    std::unique_lock g(g_lock);
    auto& s = statements();
    if (!previous_) s.erase(key_of(name_));
    else s[key_of(name_)] = Statement{ name_, *previous_ };
}

std::optional<std::filesystem::path> env_directory(std::string_view name) {
    if (auto v = get(name)) return std::filesystem::path(*v);
    return std::nullopt;
}

void prepend_path(const std::filesystem::path& dir) {
    const auto current = get("PATH").value_or("");
    const std::string sep(1, os::conventions().path_list_separator);
    set("PATH", current.empty() ? dir.string() : dir.string() + sep + current);
}

std::optional<std::filesystem::path> which(std::string_view program) {
    return os::env::find_executable(program, get("PATH").value_or(""));
}

std::filesystem::path self_exe_path() {
    return os::env::image().value_or(std::filesystem::path{});
}

Started started() {
    const auto words = os::env::self_command();
    Started out;
    if (!words.empty()) out.program = os::fs::from_utf8(words.front());
    if (words.size() > 1) out.image = os::fs::from_utf8(words[1]);
    return out;
}

std::vector<std::string> self_command(std::string_view name) {
    const auto from = started();
    std::vector<std::string> out{os::fs::utf8(from.program)};
    if (!from.image.empty()) out.insert(out.end(), {std::format("--argv0={}", name), "--", os::fs::utf8(from.image)});
    return out;
}

long process_id() {
    static const long id = [] {
        auto me = os::process::self();
        return me ? static_cast<long>(me->id) : 0L;
    }();
    return id;
}

}  // namespace mcpp::invocation
