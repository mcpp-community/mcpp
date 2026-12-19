// mcpp.ui.terminal — the terminal mcpp draws on, over mcpplibs.os: detection,
// size, UTF-8 output, a live display's frames, keys for a game, and standard
// output sent to standard error while a document is prepared.
//
// Provides:
//   is_tty()          — whether stdout is a terminal
//   is_terminal(s)    — whether a standard stream is a terminal
//   can_move_cursor(s)— whether a live display may be drawn on it
//   cols(s), rows(s)  — the size of the terminal a stream reaches
//   write(s, text)    — UTF-8 text to a standard stream
//   write_frame(s, b) — a frame of a live display, in one write
//   same_terminal()   — whether stdout and stderr reach one terminal
//   KeyInput          — keys read from the terminal while a game plays

export module mcpp.ui.terminal;

import std;
import mcpplibs.os.windows;

export namespace mcpp::ui::terminal {

// The two standard streams a human reads.
enum class Stream { Out, Err };

// Returns true if stdout is connected to a terminal (TTY).
bool is_tty();
bool input_is_terminal();

// Whether the stream is a terminal: `isatty` on POSIX, macOS included, and a
// console on Windows. Until 2026.9.29.5 this was compiled only under
// `__unix__`, which Apple's compilers do not define, so macOS and Windows were
// never terminals and drew neither colour nor a live line. A Windows program
// under mintty writes to a pipe, not a console, and is not a terminal here.
bool is_terminal(Stream s);

// Whether a display that moves the cursor may be drawn on the stream: a
// terminal, not `TERM=dumb`, and on Windows a console that accepted virtual
// terminal processing. The first call on Windows enables that processing, so
// that the escape sequences mcpp writes are interpreted rather than printed.
bool can_move_cursor(Stream s);

// The width in columns of the terminal the stream reaches. Tries that terminal
// first (TIOCGWINSZ on the stream's descriptor, or the console's window on
// Windows), falls back to $COLUMNS, then to 80. The stream is a parameter
// because the display is drawn on one stream while the other may be a pipe: a
// width asked of a descriptor that is not a terminal is always the fallback.
std::size_t cols(Stream s);

// The terminal's height in rows, by the same order, with $LINES and 24.
std::size_t rows(Stream s);

// Writes UTF-8 text to the stream. A Windows console receives it as UTF-16
// through WriteConsoleW, so that text outside ASCII (`·`, `→`, a path in
// Chinese) appears as written whatever the console's code page is; the stdio
// buffer is flushed first, so the two paths keep their order. Everything else
// receives the bytes through stdio, unflushed.
void write(Stream s, std::string_view text);

// Writes a frame of a live display in one operation. The stdio buffers of
// both streams are flushed first, so that everything written before arrives
// before; the frame then leaves in one write(2) on POSIX (repeated only for a
// partial write or an interruption) and in one WriteConsoleW on a Windows
// console. Written through stdio, a frame whose last row has no line end was
// flushed in two parts on a line-buffered terminal, and a terminal that
// painted between them showed the display half-drawn (measured: 184 of 202
// frames of one build, .agents/docs/2026-09-30-build-output-refinement-design.md
// F1).
void write_frame(Stream s, std::string_view bytes);

// Whether standard error reaches the terminal standard output reaches: both
// are terminals (a process has at most one console on Windows, and on POSIX
// two terminals at once is a redirection to another one, which is left out). A line for the stream a live
// display is not drawn on can then travel in the frame written to the stream it
// is drawn on.
bool same_terminal();

// Whether the terminal the stream reaches is likely to draw East Asian
// ambiguous-width characters (`·`, `…`, `→`, the box-drawing block) two columns
// wide: a Windows console whose output code page is 932, 936, 949 or 950, or,
// on POSIX, a locale (LC_ALL, LC_CTYPE, then LANG) for Chinese, Japanese or
// Korean. The answer is a likelihood; a live display that budgets its width
// by it is never wider than the terminal either way.
bool ambiguous_wide(Stream s);

// Whether the terminal can be expected to draw characters beyond ASCII from
// its font or a fallback, braille included: on POSIX a UTF-8 locale (LC_ALL,
// LC_CTYPE, then LANG); on Windows a terminal that names itself (Windows
// Terminal sets WT_SESSION, VS Code and others TERM_PROGRAM). The console
// host alone has no glyph fallback, and its long-standing default font lacks
// the braille block.
bool unicode_capable();

// The keys a game reads (build output design revision 3, §5.14): the arrows,
// the space bar, and `wasd` as a second set of arrows.
enum class Key { Up, Down, Left, Right, Space };

// The keys in `pending`, the bytes a POSIX terminal sent: an arrow is
// `ESC [ A` to `ESC [ D`, `ESC O A` to `ESC O D` in application mode, or
// `ESC [ 1 ; 5 A` and the like with a modifier; a sequence for any other key
// is skipped whole. An incomplete sequence at the end is left in `pending`.
std::vector<Key> decode_keys(std::string& pending);

// KEYS READ FROM THE TERMINAL FOR THE LIFETIME OF THE OBJECT, without echo and
// without waiting for a line end; Ctrl-C still interrupts. Active only when
// standard input and the stream the display is drawn on (`display`) are both
// terminals and, on POSIX, mcpp is in the terminal's foreground process group:
// a background job that changed the terminal's mode would be stopped by
// SIGTTOU. The mode the terminal had is restored when the object is destroyed,
// and before mcpp ends if a request to end it arrives first (mcpp.run's
// watcher runs the restoration among its cleanups).
class KeyInput {
public:
    explicit KeyInput(Stream display);
    ~KeyInput();
    KeyInput(const KeyInput&) = delete;
    KeyInput& operator=(const KeyInput&) = delete;
    bool active() const { return active_; }
    // The keys pressed since the last call; never blocks.
    std::vector<Key> read();
private:
    struct State;
    std::unique_ptr<State> state_;
    bool active_ = false;
    std::string pending_;          // an escape sequence not yet complete
};

// EVERYTHING WRITTEN TO STANDARD OUTPUT GOES TO STANDARD ERROR UNTIL THIS IS
// DESTROYED.
//
// The redirection is made at the file descriptor, so a child process that
// inherits standard output follows it, and so does narration that prints to
// stdout without consulting any quiet flag. A command whose standard output is
// a document (`mcpp emit build-database`) plans under one of these and prints
// the document after it is gone: people still see the progress, on stderr, and
// the document arrives alone.
//
// THE SAVED OUTPUT IS NOT INHERITED (mcpplibs.os `output_to_error`). It is the
// caller's pipe, and a child started during the redirection (a build program,
// an xlings refresh) that inherited it would keep the caller from reading
// end-of-file for as long as the child lives, however long after mcpp itself
// exited. Measured (mcpp-community/mcpp#648): a build program started by
// `emit build-database` held the caller's pipe as its descriptor 3.
// Writes `text` to the process's standard output as it was before any
// StdoutToStderr took it: a machine-readable stream (the build's NDJSON
// events) keeps the channel the protocol owns while the narration around it is
// redirected.
void write_protocol_stdout(std::string_view text);

class StdoutToStderr {
public:
    StdoutToStderr();
    ~StdoutToStderr();
    StdoutToStderr(const StdoutToStderr&) = delete;
    StdoutToStderr& operator=(const StdoutToStderr&) = delete;
private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace mcpp::ui::terminal

module :private;

import mcpplibs.mwrap.libc;
import mcpplibs.os.platform;
import mcpplibs.os.terminal;
import mcpplibs.os.stdio;
import mcpp.invocation;
import mcpp.run;

// mcpp.ui.terminal over mcpplibs.os.

namespace libc = mcpplibs::mwrap::libc::macros;

namespace mcpp::ui::terminal {

namespace os = mcpplibs::os;

namespace {

std::FILE* file_of(Stream s) { return s == Stream::Out ? libc::stdout() : libc::stderr(); }
os::terminal::stream stream_of(Stream s) {
    return s == Stream::Out ? os::terminal::stream::out : os::terminal::stream::err;
}

} // namespace

bool is_terminal(Stream s) {
    return os::terminal::interactive(stream_of(s));
}

bool input_is_terminal() {
    return os::terminal::interactive(os::terminal::stream::in);
}

bool is_tty() { return is_terminal(Stream::Out); }

bool can_move_cursor(Stream s) {
    if (!is_terminal(s)) return false;
    if (mcpp::invocation::get("TERM") == "dumb") return false;
    // A POSIX terminal is taken to obey them; a console is asked, and is
    // switched to virtual terminal processing by the asking.
    if (os::host() == os::platform::windows) return os::terminal::sequences(stream_of(s));
    else return true;
}

namespace {
std::size_t from_env(const char* name, std::size_t fallback) {
    if (auto e = mcpp::invocation::get(name)) {
        try { auto n = std::stoul(*e); if (n > 0) return n; } catch (...) {}
    }
    return fallback;
}
} // namespace

std::size_t cols(Stream s) {
    if (const auto size = os::terminal::size(stream_of(s)); size && size->columns > 0)
        return size->columns;
    return from_env("COLUMNS", 80);
}

std::size_t rows(Stream s) {
    if (const auto size = os::terminal::size(stream_of(s)); size && size->rows > 0)
        return size->rows;
    return from_env("LINES", 24);
}

namespace {
// The whole of `bytes` to the stream through mcpplibs.os, which gives a
// console UTF-16 (openkal K10): text outside ASCII appears as written
// whatever the console's code page is.
bool write_through_os(Stream s, std::string_view bytes) {
    return (s == Stream::Out ? os::stdio::write_output(bytes) : os::stdio::write_error(bytes)).has_value();
}
} // namespace

void write(Stream s, std::string_view text) {
    if (text.empty()) return;
    if (os::host() == os::platform::windows) {
        if (is_terminal(s)) {
            std::fflush(file_of(s));
            if (write_through_os(s, text)) return;
        }
    }
    libc::errno() = 0;
    std::fwrite(text.data(), 1, text.size(), file_of(s));
    // A standard output that has lost its reader (`mcpp … | head`) ends mcpp
    // in order at the first line it refuses (design 2026-10-26 §25.5).
    if (s == Stream::Out && std::ferror(libc::stdout())
        && libc::errno() == static_cast<int>(std::errc::broken_pipe))
        mcpp::run::end_for_closed_output();
}

void write_frame(Stream s, std::string_view bytes) {
    if (bytes.empty()) return;
    std::fflush(libc::stdout());
    std::fflush(libc::stderr());
    // One write of the whole frame (repeated by the library only for a
    // partial write or an interruption); on Windows only to a console, the
    // C runtime's text mode keeping the line ends of anything else.
    if (os::host() != os::platform::windows || is_terminal(s))
        if (write_through_os(s, bytes)) return;
    std::fwrite(bytes.data(), 1, bytes.size(), file_of(s));
    std::fflush(file_of(s));
}

bool same_terminal() {
    return is_terminal(Stream::Out) && is_terminal(Stream::Err);
}

bool ambiguous_wide(Stream s) {
    // Native Windows only: an ok image reaches no Win32 function, and mcpplibs.os leaves the
    // code pages, long paths, the registry and the drives undefined there (okrun's affair).
    if constexpr (os::is_windows) {
        const unsigned cp = os::windows::console_output_code_page(s == Stream::Err);
        if (cp == 932 || cp == 936 || cp == 949 || cp == 950) return true;
    }
    for (const char* name : {"LC_ALL", "LC_CTYPE", "LANG"}) {
        const auto v = mcpp::invocation::get(name);
        if (!v) continue;
        const std::string_view l(*v);
        return l.starts_with("zh") || l.starts_with("ja") || l.starts_with("ko");
    }
    return false;
}

bool unicode_capable() {
    if (os::host() == os::platform::windows) {
        for (const char* name : {"WT_SESSION", "TERM_PROGRAM"})
            if (mcpp::invocation::get(name)) return true;
        return false;
    } else {
        for (const char* name : {"LC_ALL", "LC_CTYPE", "LANG"}) {
            const auto v = mcpp::invocation::get(name);
            if (!v) continue;
            std::string l(*v);
            for (auto& c : l) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return l.find("utf-8") != std::string::npos || l.find("utf8") != std::string::npos;
        }
        return false;
    }
}

std::vector<Key> decode_keys(std::string& pending) {
    std::vector<Key> keys;
    std::size_t i = 0;
    while (i < pending.size()) {
        const char c = pending[i];
        if (c == '\x1b') {
            if (i + 1 >= pending.size()) break;   // wait for the rest
            if (pending[i + 1] != '[' && pending[i + 1] != 'O') { ++i; continue; }
            // Parameter and intermediate bytes (0x20 to 0x3F), then one final
            // byte (0x40 to 0x7E) that names the key.
            std::size_t end = i + 2;
            while (end < pending.size()
                   && static_cast<unsigned char>(pending[end]) >= 0x20
                   && static_cast<unsigned char>(pending[end]) <= 0x3F)
                ++end;
            if (end >= pending.size()) break;     // wait for the final byte
            switch (pending[end]) {
            case 'A': keys.push_back(Key::Up);    break;
            case 'B': keys.push_back(Key::Down);  break;
            case 'C': keys.push_back(Key::Right); break;
            case 'D': keys.push_back(Key::Left);  break;
            default: break;
            }
            i = end + 1;
            continue;
        }
        switch (c) {
        case ' ': keys.push_back(Key::Space); break;
        case 'w': case 'W': keys.push_back(Key::Up);    break;
        case 's': case 'S': keys.push_back(Key::Down);  break;
        case 'a': case 'A': keys.push_back(Key::Left);  break;
        case 'd': case 'D': keys.push_back(Key::Right); break;
        default: break;
        }
        ++i;
    }
    pending.erase(0, i);
    return keys;
}

// ─── Keys for a game, over mcpplibs.os ───────────────────────────────────
//
// The terminal in raw mode that keeps the interrupting keystroke, and reads that
// never wait. On Windows the arrows arrive as the same sequences, a console
// in raw mode reporting virtual-terminal input.

struct KeyInput::State {
    std::optional<os::terminal::raw_mode> mode;
    int cleanup = -1;
};

KeyInput::KeyInput(Stream display) : state_(std::make_unique<State>()) {
    if (!is_terminal(display) || !os::terminal::foreground()) return;
    auto mode = os::terminal::raw_mode::enter({ .keep_interrupt = true });
    if (!mode) return;
    state_->mode = std::move(*mode);
    // A request to end mcpp while the game plays gives the terminal back first.
    State* s = state_.get();
    state_->cleanup = mcpp::run::add_cleanup([s] { s->mode.reset(); });
    active_ = true;
}

KeyInput::~KeyInput() {
    if (!state_) return;
    if (state_->cleanup >= 0) mcpp::run::remove_cleanup(state_->cleanup);
    state_->mode.reset();
}

std::vector<Key> KeyInput::read() {
    std::vector<Key> keys;
    if (!active_) return keys;
    for (;;) {
        auto chunk = os::stdio::read_input_for(std::chrono::milliseconds(0), 64);
        if (!chunk || !chunk->has_value() || (*chunk)->empty()) break;
        pending_ += **chunk;
    }
    return decode_keys(pending_);
}

// ─── Standard output sent to standard error ──────────────────────────────

namespace {
std::mutex g_protocolLock;
os::stdio::output_to_error* g_protocol = nullptr;   // the active diversion, if any
}  // namespace

struct StdoutToStderr::State {
    std::optional<os::stdio::output_to_error> diversion;
};

void write_protocol_stdout(std::string_view text) {
    std::lock_guard g(g_protocolLock);
    if (g_protocol) {
        (void)g_protocol->write_original(text);
        return;
    }
    std::fwrite(text.data(), 1, text.size(), libc::stdout());
    std::fflush(libc::stdout());
}

StdoutToStderr::StdoutToStderr() : state_(std::make_unique<State>()) {
    std::fflush(libc::stdout());
    auto d = os::stdio::output_to_error::begin();
    if (!d) return;
    state_->diversion = std::move(*d);
    std::lock_guard g(g_protocolLock);
    if (!g_protocol) g_protocol = &*state_->diversion;
}

StdoutToStderr::~StdoutToStderr() {
    std::fflush(libc::stdout());
    if (!state_ || !state_->diversion) return;
    {
        std::lock_guard g(g_protocolLock);
        if (g_protocol == &*state_->diversion) g_protocol = nullptr;
    }
    state_->diversion.reset();
}

} // namespace mcpp::ui::terminal
