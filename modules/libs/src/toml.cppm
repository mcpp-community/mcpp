// mcpp.libs.toml — Minimal TOML parser tailored for mcpp.toml / mcpp.lock
// Only the subset required by our schema:
//  - Tables: [a.b.c]
//  - Inline strings: key = "..."  / key = '...'
//  - Booleans: key = true / false
//  - Integers
//  - Arrays of strings: key = ["a", "b"]
//  - Inline tables: key = { version = "..." }, across lines as TOML 1.1 allows
// Comments: # to end of line. Multiline strings ("""/''') supported; no datetime.

export module mcpp.libs.toml;

import std;

export namespace mcpp::libs::toml {

struct Position {
    std::size_t line   = 1;
    std::size_t column = 1;
};

// Two keys at one path (mcpp#1043): a key written twice, a key assigned where a dotted key made
// a table, or a dotted key into an inline table, which is closed. `shorter` is the key that is a
// prefix of the other at a dot boundary (the key itself when it is written twice); the positions
// are where each was written. TOML 1.0 refuses all of them, and so does this reader: a file it
// accepted would be refused by every other reader of the file.
struct KeyConflict {
    std::string shorter;
    std::string longer;
    Position    shorterAt;
    Position    longerAt;
};

struct ParseError {
    std::string                message;
    Position                   where;
    std::optional<KeyConflict> conflict = {};
};

class Value;

using Table = std::map<std::string, Value, std::less<>>;
using Array = std::vector<Value>;

class Value {
public:
    enum class Kind { Null, String, Int, Double, Bool, Array, Table };

    Value() = default;
    Value(std::string s) : kind_(Kind::String), str_(std::move(s)) {}
    Value(std::int64_t i) : kind_(Kind::Int), int_(i) {}
    Value(double d) : kind_(Kind::Double), dbl_(d) {}
    Value(bool b) : kind_(Kind::Bool), bool_(b) {}
    Value(Array a) : kind_(Kind::Array), arr_(std::make_shared<Array>(std::move(a))) {}
    Value(Table t) : kind_(Kind::Table), tab_(std::make_shared<Table>(std::move(t))) {}

    Kind kind() const { return kind_; }
    bool is_string() const { return kind_ == Kind::String; }
    bool is_int()    const { return kind_ == Kind::Int; }
    bool is_double() const { return kind_ == Kind::Double; }
    bool is_bool()   const { return kind_ == Kind::Bool; }
    bool is_array()  const { return kind_ == Kind::Array; }
    bool is_table()  const { return kind_ == Kind::Table; }
    bool is_null()   const { return kind_ == Kind::Null; }

    const std::string&  as_string() const { return str_; }
    std::int64_t        as_int()    const { return int_; }
    double              as_double() const { return dbl_; }
    bool                as_bool()   const { return bool_; }
    const Array&        as_array()  const { return *arr_; }
    Array&              as_array()        { return *arr_; }
    const Table&        as_table()  const { return *tab_; }
    Table&              as_table()        { return *tab_; }

    Position position {};

private:
    Kind                            kind_ = Kind::Null;
    std::string                     str_;
    std::int64_t                    int_  = 0;
    double                          dbl_  = 0;
    bool                            bool_ = false;
    std::shared_ptr<Array>          arr_;
    std::shared_ptr<Table>          tab_;
};

// A table defined twice: once by a `[header]` and once by a dotted key
// (`a.b = 1` under `[t]` defines `t.a`). TOML 1.0 allows neither order; this
// reader took both, and the file it accepted is refused by every other reader
// (mcpp#964). It is recorded rather than refused here: what a caller does with
// it -- a deprecation for a manifest that an older `mcpp add` wrote, a refusal
// for the text an edit is about to write -- is the caller's.
struct TableRedefinition {
    std::string path;      // the table's dotted path
    Position    header;    // where its `[header]` is
    Position    dotted;    // where the first dotted key that defines it is
};

class Document {
public:
    explicit Document(Table root, std::set<std::string, std::less<>> explicitTables = {},
                      std::map<std::string, Position, std::less<>> headers = {},
                      std::vector<TableRedefinition> redefinitions = {})
        : root_(std::move(root)), explicitTables_(std::move(explicitTables)),
          headers_(std::move(headers)), redefinitions_(std::move(redefinitions)) {}

    const Table& root() const { return root_; }
    Table&       root()       { return root_; }

    // Helpers to navigate by dotted path: e.g. "package.name"
    const Value* get(std::string_view dotted_path) const;

    bool                                  contains(std::string_view dotted_path) const { return get(dotted_path) != nullptr; }
    std::optional<std::string>            get_string(std::string_view path) const;
    std::optional<std::int64_t>           get_int(std::string_view path) const;
    std::optional<double>                 get_double(std::string_view path) const;
    std::optional<bool>                   get_bool(std::string_view path) const;
    std::optional<std::vector<std::string>> get_string_array(std::string_view path) const;
    const Table*                          get_table(std::string_view path) const;
    bool                                  has_explicit_table(std::string_view path) const {
        return explicitTables_.contains(path);
    }
    // The dotted paths written as `[header]` or `[[header]]`. `serialize`
    // reads this set so that a table written as a header is written back as
    // one, and a table created by a dotted key or an inline table is not.
    const std::set<std::string, std::less<>>& explicit_tables() const {
        return explicitTables_;
    }
    std::set<std::string, std::less<>>&       explicit_tables() {
        return explicitTables_;
    }

    // Where `dotted_path` is written: a value's own position, or the first
    // `[header]` / `[[header]]` of a table. nullopt for a table that only a
    // dotted key or a deeper header created, and for a path that is absent.
    std::optional<Position> position_of(std::string_view dotted_path) const {
        if (auto* v = get(dotted_path); v && v->position.line > 0) return v->position;
        if (auto it = headers_.find(dotted_path); it != headers_.end()) return it->second;
        return std::nullopt;
    }

    // The tables a header and a dotted key both define, in the order met.
    const std::vector<TableRedefinition>& redefinitions() const { return redefinitions_; }

private:
    Table root_;
    std::set<std::string, std::less<>> explicitTables_;
    std::map<std::string, Position, std::less<>> headers_;
    std::vector<TableRedefinition> redefinitions_;
};

// How a key written twice is read. `refuse` is TOML 1.0's rule and every document's default
// (mcpp#1043). `last` is the reading of releases before it, kept for two files: mcpp.lock, mcpp's
// own record, where an earlier writer gave one package's two entries one table; and the machine's
// config.toml, where a table appended to the default file is the documented key's common form.
enum class Duplicates { refuse, last };
struct ParseOptions {
    Duplicates duplicates = Duplicates::refuse;
};

std::expected<Document, ParseError> parse(std::string_view src, ParseOptions options = {});
std::expected<Document, ParseError> parse_file(const std::filesystem::path& p, ParseOptions options = {});

// Serialization helpers (for emitting mcpp.lock and xpkg generation)
std::string escape_string(std::string_view raw);

// Write a document back as TOML text that `parse` reads into the same tree and
// the same set of explicit tables.
//
// THE EXPLICIT SET IS PART OF THE DOCUMENT'S MEANING, NOT ITS FORMATTING. The
// manifest reader asks `has_explicit_table` to decide whether a dependency
// subtable is a namespace (`[dependencies.acme]`) or a dotted selector, so a
// writer that turned an inline table into a header, or the reverse, would
// change what a re-read manifest declares. A table is therefore written as a
// `[header]` exactly when its path is explicit, as `[[header]]` elements when
// an array's path is explicit, and otherwise inline or through dotted keys.
// Comments and key order are not preserved: the tree carries neither.
std::string serialize(const Document& doc);

} // namespace mcpp::libs::toml

module :private;

// =====================================================================
// Implementation
// =====================================================================

namespace mcpp::libs::toml {

namespace detail {

struct Lexer {
    std::string_view src;
    std::size_t      pos    = 0;
    std::size_t      line   = 1;
    std::size_t      column = 1;

    bool eof() const { return pos >= src.size(); }
    char peek(std::size_t o = 0) const { return pos + o < src.size() ? src[pos + o] : '\0'; }
    Position position() const { return {line, column}; }

    void advance() {
        if (pos >= src.size()) return;
        if (src[pos] == '\n') { ++line; column = 1; } else { ++column; }
        ++pos;
    }

    void skip_whitespace_and_comments() {
        while (!eof()) {
            char c = peek();
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                advance();
            } else if (c == '#') {
                while (!eof() && peek() != '\n') advance();
            } else {
                break;
            }
        }
    }

    void skip_inline_whitespace() {
        while (!eof()) {
            char c = peek();
            if (c == ' ' || c == '\t') advance();
            else break;
        }
    }
};

inline bool is_bare_key_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
        || (c >= '0' && c <= '9') || c == '_' || c == '-';
}

// A Unicode scalar value as UTF-8.
inline void append_utf8(std::string& out, std::uint32_t cp) {
    auto byte = [&](std::uint32_t b) { out.push_back(static_cast<char>(b)); };
    if (cp < 0x80) {
        byte(cp);
    } else if (cp < 0x800) {
        byte(0xC0 | (cp >> 6));
        byte(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        byte(0xE0 | (cp >> 12));
        byte(0x80 | ((cp >> 6) & 0x3F));
        byte(0x80 | (cp & 0x3F));
    } else {
        byte(0xF0 | (cp >> 18));
        byte(0x80 | ((cp >> 12) & 0x3F));
        byte(0x80 | ((cp >> 6) & 0x3F));
        byte(0x80 | (cp & 0x3F));
    }
}

// The escape after a backslash in a basic string, appended to `out`; the
// lexer stands on the character after the backslash and is left after the
// escape. TOML 1.0's set, plus `\0`, which this reader has always accepted.
// `\uXXXX` and `\UXXXXXXXX` name a Unicode scalar value and are written out
// as UTF-8; a surrogate or a value above U+10FFFF is not one, and is refused.
inline std::expected<void, ParseError> read_escape(Lexer& L, std::string& out) {
    const Position at = L.position();
    const char esc = L.peek();
    switch (esc) {
        case 'b': out.push_back('\b'); break;
        case 't': out.push_back('\t'); break;
        case 'n': out.push_back('\n'); break;
        case 'f': out.push_back('\f'); break;
        case 'r': out.push_back('\r'); break;
        case '"': out.push_back('"'); break;
        case '\\': out.push_back('\\'); break;
        case '0': out.push_back('\0'); break;
        case 'u':
        case 'U': {
            const std::size_t digits = esc == 'u' ? 4 : 8;
            std::uint32_t cp = 0;
            for (std::size_t i = 1; i <= digits; ++i) {
                const char h = L.peek(i);
                std::uint32_t d = 0;
                if      (h >= '0' && h <= '9') d = static_cast<std::uint32_t>(h - '0');
                else if (h >= 'a' && h <= 'f') d = static_cast<std::uint32_t>(h - 'a' + 10);
                else if (h >= 'A' && h <= 'F') d = static_cast<std::uint32_t>(h - 'A' + 10);
                else return std::unexpected(ParseError{
                    std::format("invalid escape '\\{}': expected {} hex digits", esc, digits),
                    at});
                cp = (cp << 4) | d;
            }
            if ((cp >= 0xD800 && cp <= 0xDFFF) || cp > 0x10FFFF)
                return std::unexpected(ParseError{
                    std::format("invalid escape '\\{}{}': not a Unicode scalar value",
                                esc, L.src.substr(L.pos + 1, digits)),
                    at});
            append_utf8(out, cp);
            for (std::size_t i = 0; i < digits; ++i) L.advance();
            break;
        }
        default:
            return std::unexpected(ParseError{
                std::format("invalid escape '\\{}'", esc), at});
    }
    L.advance();
    return {};
}

// """multi-line basic""" / '''multi-line literal''' strings (TOML 1.0).
// Entered from read_string once it has seen the triple quote. A newline
// immediately after the opening delimiter is trimmed (spec); basic form
// supports the same escapes as single-line plus the line-ending backslash
// (strips the newline and following whitespace).
inline std::expected<std::string, ParseError> read_multiline_string(Lexer& L, char quote) {
    for (int i = 0; i < 3; ++i) L.advance();          // consume opening delim
    if (L.peek() == '\r') L.advance();
    if (L.peek() == '\n') L.advance();                 // trim first newline
    std::string out;
    while (!L.eof()) {
        if (L.peek() == quote && L.peek(1) == quote && L.peek(2) == quote) {
            // TOML allows 1–2 extra quotes glued to the closing delimiter.
            std::size_t extra = 0;
            while (extra < 2 && L.peek(3 + extra) == quote) ++extra;
            for (std::size_t i = 0; i < extra; ++i) out.push_back(quote);
            for (std::size_t i = 0; i < 3 + extra; ++i) L.advance();
            return out;
        }
        char c = L.peek();
        if (c == '\\' && quote == '"') {
            char nxt = L.peek(1);
            if (nxt == '\n' || nxt == '\r'
                || ((nxt == ' ' || nxt == '\t') && [&] {   // ws-only tail → line-ending backslash
                       std::size_t o = 1;
                       while (L.peek(o) == ' ' || L.peek(o) == '\t') ++o;
                       return L.peek(o) == '\n' || L.peek(o) == '\r';
                   }())) {
                L.advance();                                // backslash
                while (!L.eof() && (L.peek() == ' ' || L.peek() == '\t'
                                    || L.peek() == '\r' || L.peek() == '\n'))
                    L.advance();
                continue;
            }
            L.advance();
            if (auto e = read_escape(L, out); !e) return std::unexpected(e.error());
            continue;
        }
        out.push_back(c);
        L.advance();
    }
    return std::unexpected(ParseError{"unterminated multi-line string", L.position()});
}

inline std::expected<std::string, ParseError> read_string(Lexer& L) {
    char quote = L.peek();
    if (quote != '"' && quote != '\'') {
        return std::unexpected(ParseError{"expected string literal", L.position()});
    }
    if (L.peek(1) == quote && L.peek(2) == quote) {
        return read_multiline_string(L, quote);
    }
    L.advance();
    std::string out;
    while (!L.eof() && L.peek() != quote) {
        char c = L.peek();
        if (c == '\\' && quote == '"') {
            L.advance();
            if (auto e = read_escape(L, out); !e) return std::unexpected(e.error());
        } else if (c == '\n') {
            return std::unexpected(ParseError{"unterminated string", L.position()});
        } else {
            out.push_back(c);
            L.advance();
        }
    }
    if (L.eof()) return std::unexpected(ParseError{"unterminated string", L.position()});
    L.advance(); // closing quote
    return out;
}

inline std::expected<std::string, ParseError> read_key(Lexer& L) {
    L.skip_inline_whitespace();
    if (L.peek() == '"' || L.peek() == '\'') return read_string(L);
    std::string out;
    while (!L.eof() && is_bare_key_char(L.peek())) {
        out.push_back(L.peek());
        L.advance();
    }
    if (out.empty()) {
        return std::unexpected(ParseError{"expected key", L.position()});
    }
    return out;
}

inline std::expected<std::vector<std::string>, ParseError> read_dotted_key(Lexer& L) {
    std::vector<std::string> parts;
    while (true) {
        auto p = read_key(L);
        if (!p) return std::unexpected(p.error());
        parts.push_back(std::move(*p));
        L.skip_inline_whitespace();
        if (L.peek() == '.') { L.advance(); L.skip_inline_whitespace(); }
        else break;
    }
    return parts;
}

std::expected<Value, ParseError> read_value(Lexer& L);

inline std::expected<Value, ParseError> read_array(Lexer& L) {
    if (L.peek() != '[') return std::unexpected(ParseError{"expected '['", L.position()});
    L.advance();
    Array out;
    L.skip_whitespace_and_comments();
    if (L.peek() == ']') { L.advance(); return Value{out}; }
    while (true) {
        L.skip_whitespace_and_comments();
        auto v = read_value(L);
        if (!v) return std::unexpected(v.error());
        out.push_back(std::move(*v));
        L.skip_whitespace_and_comments();
        if (L.peek() == ',') {
            L.advance();
            L.skip_whitespace_and_comments();
            if (L.peek() == ']') { L.advance(); break; }
            continue;
        }
        if (L.peek() == ']') { L.advance(); break; }
        return std::unexpected(ParseError{"expected ',' or ']' in array", L.position()});
    }
    return Value{std::move(out)};
}

// `{ key = value, ... }`, as TOML 1.1 writes it: newlines and comments may
// stand between the braces and the pairs, and a comma may follow the last
// pair. A pair itself stays on one line (`key = value`), as at the top level.
inline std::expected<Value, ParseError> read_inline_table(Lexer& L) {
    if (L.peek() != '{') return std::unexpected(ParseError{"expected '{'", L.position()});
    const Position open = L.position();
    L.advance();
    Table tab;
    while (true) {
        L.skip_whitespace_and_comments();
        if (L.peek() == '}') { L.advance(); break; }
        if (L.eof()) return std::unexpected(ParseError{"unterminated inline table", open});
        auto k = read_key(L);
        if (!k) return std::unexpected(k.error());
        L.skip_inline_whitespace();
        if (L.peek() != '=') {
            return std::unexpected(ParseError{"expected '=' in inline table", L.position()});
        }
        L.advance();
        L.skip_inline_whitespace();
        auto v = read_value(L);
        if (!v) return std::unexpected(v.error());
        tab[*k] = std::move(*v);
        L.skip_whitespace_and_comments();
        if (L.peek() == ',') { L.advance(); continue; }
        if (L.peek() == '}') { L.advance(); break; }
        return std::unexpected(ParseError{"expected ',' or '}' in inline table", L.position()});
    }
    return Value{std::move(tab)};
}

inline std::expected<Value, ParseError> read_value(Lexer& L) {
    L.skip_inline_whitespace();
    Position pos = L.position();
    char c = L.peek();
    Value v;
    if (c == '"' || c == '\'') {
        auto s = read_string(L);
        if (!s) return std::unexpected(s.error());
        v = Value{std::move(*s)};
    } else if (c == '[') {
        auto r = read_array(L);
        if (!r) return std::unexpected(r.error());
        v = std::move(*r);
    } else if (c == '{') {
        auto r = read_inline_table(L);
        if (!r) return std::unexpected(r.error());
        v = std::move(*r);
    } else if (c == 't' || c == 'f') {
        std::string buf;
        while (!L.eof() && (std::isalpha(static_cast<unsigned char>(L.peek())))) {
            buf.push_back(L.peek()); L.advance();
        }
        if (buf == "true")       v = Value{true};
        else if (buf == "false") v = Value{false};
        else return std::unexpected(ParseError{
            std::format("invalid bare value '{}'", buf), pos});
    } else if (c == '-' || (c >= '0' && c <= '9')) {
        std::string buf;
        if (c == '-') { buf.push_back(c); L.advance(); }
        while (!L.eof() && (std::isdigit(static_cast<unsigned char>(L.peek())) || L.peek() == '_')) {
            if (L.peek() != '_') buf.push_back(L.peek());
            L.advance();
        }
        bool fractional = false;
        if (!L.eof() && L.peek() == '.') {
            fractional = true;
            buf.push_back('.'); L.advance();
            while (!L.eof() && (std::isdigit(static_cast<unsigned char>(L.peek())) || L.peek() == '_')) {
                if (L.peek() != '_') buf.push_back(L.peek());
                L.advance();
            }
        }
        if (!L.eof() && (L.peek() == 'e' || L.peek() == 'E')) {
            fractional = true;
            buf.push_back(L.peek()); L.advance();
            if (!L.eof() && (L.peek() == '+' || L.peek() == '-')) { buf.push_back(L.peek()); L.advance(); }
            while (!L.eof() && (std::isdigit(static_cast<unsigned char>(L.peek())) || L.peek() == '_')) {
                if (L.peek() != '_') buf.push_back(L.peek());
                L.advance();
            }
        }
        if (fractional) {
            try {
                v = Value{std::stod(buf)};
            } catch (...) {
                return std::unexpected(ParseError{
                    std::format("invalid number '{}'", buf), pos});
            }
        } else {
            try {
                v = Value{static_cast<std::int64_t>(std::stoll(buf))};
            } catch (...) {
                return std::unexpected(ParseError{
                    std::format("invalid integer '{}'", buf), pos});
            }
        }
    } else {
        return std::unexpected(ParseError{
            std::format("unexpected character '{}'", c), pos});
    }
    v.position = pos;
    return v;
}

// Navigate a table via dotted path; create missing nodes.
inline Table* dive(Table& root, const std::vector<std::string>& path, bool create_intermediate = true) {
    Table* cur = &root;
    for (auto const& seg : path) {
        auto it = cur->find(seg);
        if (it == cur->end()) {
            if (!create_intermediate) return nullptr;
            (*cur)[seg] = Value{Table{}};
            (*cur)[seg].position = {0, 0};   // written nowhere itself
            cur = &(*cur)[seg].as_table();
        } else if (!it->second.is_table()) {
            return nullptr; // collision: existing non-table
        } else {
            cur = &it->second.as_table();
        }
    }
    return cur;
}

// A key's path as the checks of mcpp#1043 compare it: a segment that is not a
// bare key is quoted, so `"a.b" = 1` (one key) and `a.b.c = 1` (a key below
// `a.b`) are different paths, as TOML has them.
inline std::string key_segment(std::string_view seg) {
    const bool bare = !seg.empty() && std::ranges::all_of(seg, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
    });
    return bare ? std::string(seg) : std::format("\"{}\"", seg);
}
inline void append_key(std::string& path, std::string_view seg) {
    path += (path.empty() ? "" : ".") + key_segment(seg);
}

inline std::string join_path(const std::vector<std::string>& path) {
    return std::accumulate(path.begin(), path.end(), std::string{},
        [](std::string a, const std::string& b){
            return a.empty() ? b : a + "." + b;
        });
}

// `[[dotted.path]]` — array-of-tables. Navigate to the parent of the last
// path segment (creating intermediate tables as needed, same as a regular
// `[table]` header), then get-or-create an Array at the last segment and
// append a fresh Table to it. Returns a pointer to the newly-appended table
// so the caller can point current_table at it; every subsequent `key =
// value` line lands in THAT table until the next `[...]`/`[[...]]` header.
// Note: nested AOT (e.g. `[[a.b]]` followed by `[[a.b.c]]`, appending inside
// the *last* `a.b` entry) is NOT supported — every `[[dotted.path]]` dives
// from the document root, not from the currently-open AOT entry. Acceptable
// today since mcpp only uses one flat array-of-tables, `[[build.flags]]`.
inline std::expected<Table*, ParseError> open_array_of_tables(
    Table& root, const std::vector<std::string>& path, Position pos)
{
    std::vector<std::string> parents(path.begin(), path.end() - 1);
    Table* parent = dive(root, parents);
    if (!parent) {
        return std::unexpected(ParseError{
            std::format("table path '{}' conflicts with non-table value",
                        join_path(path)),
            pos});
    }
    const std::string& last = path.back();
    auto it = parent->find(last);
    if (it == parent->end()) {
        (*parent)[last] = Value{Array{}};
        it = parent->find(last);
    } else if (!it->second.is_array()) {
        return std::unexpected(ParseError{
            std::format("table path '{}' conflicts with non-array value",
                        join_path(path)),
            pos});
    }
    Array& arr = it->second.as_array();
    arr.push_back(Value{Table{}});
    arr.back().position = pos;
    return &arr.back().as_table();
}

} // namespace detail

const Value* Document::get(std::string_view dotted_path) const {
    std::vector<std::string_view> parts;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= dotted_path.size(); ++i) {
        if (i == dotted_path.size() || dotted_path[i] == '.') {
            parts.emplace_back(dotted_path.substr(start, i - start));
            start = i + 1;
        }
    }
    if (parts.empty()) return nullptr;
    const Table* cur = &root_;
    for (std::size_t i = 0; i + 1 < parts.size(); ++i) {
        auto it = cur->find(parts[i]);
        if (it == cur->end() || !it->second.is_table()) return nullptr;
        cur = &it->second.as_table();
    }
    auto it = cur->find(parts.back());
    if (it == cur->end()) return nullptr;
    return &it->second;
}

std::optional<std::string> Document::get_string(std::string_view path) const {
    auto* v = get(path);
    if (!v || !v->is_string()) return std::nullopt;
    return v->as_string();
}

std::optional<std::int64_t> Document::get_int(std::string_view path) const {
    auto* v = get(path);
    if (!v || !v->is_int()) return std::nullopt;
    return v->as_int();
}

std::optional<double> Document::get_double(std::string_view path) const {
    auto* v = get(path);
    if (!v || !v->is_double()) return std::nullopt;
    return v->as_double();
}

std::optional<bool> Document::get_bool(std::string_view path) const {
    auto* v = get(path);
    if (!v || !v->is_bool()) return std::nullopt;
    return v->as_bool();
}

std::optional<std::vector<std::string>> Document::get_string_array(std::string_view path) const {
    auto* v = get(path);
    if (!v || !v->is_array()) return std::nullopt;
    std::vector<std::string> out;
    for (auto& e : v->as_array()) {
        if (!e.is_string()) return std::nullopt;
        out.push_back(e.as_string());
    }
    return out;
}

const Table* Document::get_table(std::string_view path) const {
    auto* v = get(path);
    if (!v || !v->is_table()) return nullptr;
    return &v->as_table();
}

std::expected<Document, ParseError> parse(std::string_view src, ParseOptions options) {
    using namespace detail;
    // A UTF-8 byte-order mark is not part of the document.
    //
    // MSVC writes one by default, so an mcpp.toml authored on Windows commonly
    // begins `EF BB BF [ p a c k a g e ]`. The lexer saw those bytes as the
    // start of a bare key and reported `1:1: error: expected key`, which is a
    // true statement about the token and tells the author nothing about the
    // file. The same mark is skipped by the source scanner for the same reason
    // and with the same sentence: the mark is an encoding annotation, not text,
    // and every other reader of these files skips it.
    //
    // Consumed here rather than in the manifest reader so that the rule holds
    // for every document this parser is given — mcpp.toml, mcpp.lock, and the
    // configuration files — instead of for the one that happened to report it.
    if (src.starts_with("\xEF\xBB\xBF")) src.remove_prefix(3);
    Lexer L { src };
    Table root;
    std::set<std::string, std::less<>> explicitTables;
    std::map<std::string, Position, std::less<>> headers;
    Table* current_table = &root;
    // The table the next `key = value` lands in, as its dotted path; nullopt
    // inside an array of tables, whose elements share one path and are each a
    // table of their own. `dottedTables` holds the tables dotted keys defined.
    std::optional<std::string> currentPath = std::string{};
    std::optional<std::string> currentKey = std::string{};   // currentPath, segments quoted
    std::map<std::string, Position, std::less<>> dottedTables;
    // Every key a `key = value` line assigned, and every inline table, by
    // its path from the root (mcpp#1043).
    std::map<std::string, Position, std::less<>> assigned;
    std::map<std::string, Position, std::less<>> inlineTables;
    const auto conflict = [](std::string shorter, Position shorterAt, std::string longer, Position longerAt) {
        std::string message = shorter == longer
            ? std::format("`{}` is defined twice: line {} and line {}", shorter, shorterAt.line, longerAt.line)
            : std::format("`{}` is a value here, and a table for `{}` (line {})", shorter, longer, longerAt.line);
        const Position where = shorter == longer ? longerAt : shorterAt;
        return std::unexpected(ParseError{std::move(message), where,
                                          KeyConflict{std::move(shorter), std::move(longer), shorterAt, longerAt}});
    };
    std::vector<TableRedefinition> redefinitions;
    auto redefined = [&](const std::string& path, Position header, Position dotted) {
        if (std::ranges::none_of(redefinitions, [&](auto const& r) { return r.path == path; }))
            redefinitions.push_back({path, header, dotted});
    };

    while (true) {
        L.skip_whitespace_and_comments();
        if (L.eof()) break;

        if (L.peek() == '[') {
            const auto headerAt = L.position();
            L.advance();
            if (L.peek() == '[') {
                // [[dotted.path]] — array-of-tables (#227). Every occurrence
                // appends a fresh table to the array at `path`; current_table
                // then points at that new table for subsequent key = value
                // lines.
                L.advance();
                auto path = read_dotted_key(L);
                if (!path) return std::unexpected(path.error());
                L.skip_inline_whitespace();
                if (L.peek() != ']' || L.peek(1) != ']') {
                    return std::unexpected(ParseError{"expected ']]'", L.position()});
                }
                L.advance();
                L.advance();
                auto t = open_array_of_tables(root, *path, headerAt);
                if (!t) return std::unexpected(t.error());
                explicitTables.insert(join_path(*path));
                headers.emplace(join_path(*path), headerAt);
                current_table = *t;
                currentPath.reset();
                currentKey.reset();
                continue;
            }
            auto path = read_dotted_key(L);
            if (!path) return std::unexpected(path.error());
            L.skip_inline_whitespace();
            if (L.peek() != ']') {
                return std::unexpected(ParseError{"expected ']'", L.position()});
            }
            L.advance();
            // A header into an inline table, or into a key's value, opens a
            // table that is closed or is not one (mcpp#1043).
            if (options.duplicates == Duplicates::refuse) {
                std::string prefix, whole;
                for (auto const& seg : *path) append_key(whole, seg);
                for (auto const& seg : *path) {
                    append_key(prefix, seg);
                    if (auto in = inlineTables.find(prefix); in != inlineTables.end())
                        return conflict(prefix, in->second, whole, headerAt);
                }
            }
            auto* t = dive(root, *path);
            if (!t) return std::unexpected(ParseError{
                std::format("table path '{}' conflicts with non-table value",
                            join_path(*path)),
                L.position()});
            explicitTables.insert(join_path(*path));
            headers.emplace(join_path(*path), headerAt);
            current_table = t;
            currentPath = join_path(*path);
            currentKey = std::string{};
            for (auto const& seg : *path) append_key(*currentKey, seg);
            if (auto d = dottedTables.find(*currentPath); d != dottedTables.end())
                redefined(*currentPath, headerAt, d->second);
        } else {
            // key = value
            const auto keyAt = L.position();
            auto path = read_dotted_key(L);
            if (!path) return std::unexpected(path.error());
            L.skip_inline_whitespace();
            if (L.peek() != '=') {
                return std::unexpected(ParseError{"expected '='", L.position()});
            }
            L.advance();
            auto v = read_value(L);
            if (!v) return std::unexpected(v.error());

            Table* target = current_table;
            // The key's path from the root; none inside an array of tables,
            // whose elements are tables of their own.
            std::optional<std::string> full;
            if (currentKey && options.duplicates == Duplicates::refuse) {
                full = *currentKey;
                for (auto const& seg : *path) append_key(*full, seg);
                // A dotted key into an inline table, or into a key's value.
                std::string prefix = *currentKey;
                for (std::size_t i = 0; i + 1 < path->size(); ++i) {
                    append_key(prefix, (*path)[i]);
                    if (auto in = inlineTables.find(prefix); in != inlineTables.end())
                        return conflict(prefix, in->second, *full, keyAt);
                    if (auto a = assigned.find(prefix); a != assigned.end())
                        return conflict(prefix, a->second, *full, keyAt);
                }
            }
            if (path->size() > 1) {
                std::vector<std::string> parents(path->begin(), path->end() - 1);
                auto* t = dive(*current_table, parents);
                if (!t) return std::unexpected(ParseError{"key path conflict", L.position()});
                target = t;
                // Every table the key passes through is defined by it.
                std::string defined = currentPath.value_or(std::string{});
                for (std::size_t i = 0; currentPath && i < parents.size(); ++i) {
                    defined += (defined.empty() ? "" : ".") + parents[i];
                    dottedTables.emplace(defined, keyAt);
                    if (auto h = headers.find(defined); h != headers.end() && explicitTables.contains(defined))
                        redefined(defined, h->second, keyAt);
                }
            }
            if (full) {
                // Written twice, or assigned where dotted keys made a table:
                // the key a later line names cannot replace or merge what an
                // earlier one defined (mcpp#1043).
                if (auto a = assigned.find(*full); a != assigned.end())
                    return conflict(*full, a->second, *full, keyAt);
                if (target->contains(path->back())) {
                    const auto below = *full + ".";
                    auto child = assigned.lower_bound(below);
                    if (child != assigned.end() && child->first.starts_with(below))
                        return conflict(*full, keyAt, child->first, child->second);
                    const auto h = headers.find(*full);
                    return conflict(*full, h != headers.end() ? h->second : keyAt, *full, keyAt);
                }
                assigned.emplace(*full, keyAt);
                if (v->is_table()) inlineTables.emplace(*full, keyAt);
            }
            (*target)[path->back()] = std::move(*v);
        }
    }

    return Document{std::move(root), std::move(explicitTables), std::move(headers),
                    std::move(redefinitions)};
}

std::expected<Document, ParseError> parse_file(const std::filesystem::path& p, ParseOptions options) {
    std::ifstream is(p);
    if (!is) {
        return std::unexpected(ParseError{
            std::format("cannot open '{}'", p.string()), {0, 0}});
    }
    std::stringstream ss;
    ss << is.rdbuf();
    return parse(ss.str(), options);
}

namespace detail {

inline bool is_bare_key(std::string_view k) {
    if (k.empty()) return false;
    for (char c : k)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-'))
            return false;
    return true;
}

inline std::string render_key(std::string_view k) {
    return is_bare_key(k) ? std::string(k) : escape_string(k);
}

inline std::string render_value(const Value& v);

inline std::string render_inline_table(const Table& t) {
    std::string out = "{";
    bool first = true;
    for (auto const& [k, v] : t) {
        out += first ? " " : ", ";
        first = false;
        out += render_key(k) + " = " + render_value(v);
    }
    out += first ? "}" : " }";
    return out;
}

inline std::string render_value(const Value& v) {
    switch (v.kind()) {
        case Value::Kind::String: return escape_string(v.as_string());
        case Value::Kind::Int:    return std::to_string(v.as_int());
        case Value::Kind::Double: {
            std::ostringstream out;
            out.precision(15);
            out << v.as_double();
            return out.str();
        }
        case Value::Kind::Bool:   return v.as_bool() ? "true" : "false";
        case Value::Kind::Table:  return render_inline_table(v.as_table());
        case Value::Kind::Array: {
            std::string out = "[";
            bool first = true;
            for (auto const& e : v.as_array()) {
                if (!first) out += ", ";
                first = false;
                out += render_value(e);
            }
            return out + "]";
        }
        case Value::Kind::Null:   break;
    }
    return "\"\"";
}

inline std::string child_path(std::string_view parent, std::string_view key) {
    return parent.empty() ? std::string(key) : std::format("{}.{}", parent, key);
}

// The dotted path a header line spells, each segment rendered as a key.
inline std::string render_header(const std::vector<std::string>& segs) {
    std::string out;
    for (auto const& s : segs) {
        if (!out.empty()) out += '.';
        out += render_key(s);
    }
    return out;
}

// Whether any table below `path` (inclusive) must be written as a header.
inline bool needs_header(const std::set<std::string, std::less<>>& ex,
                         const std::string& path, const Value& v) {
    if (ex.contains(path)) return true;
    if (!v.is_table()) return false;
    for (auto const& [k, c] : v.as_table())
        if (needs_header(ex, child_path(path, k), c)) return true;
    return false;
}

struct Writer {
    const std::set<std::string, std::less<>>& ex;
    std::string out;

    struct Deferred { std::vector<std::string> segs; const Value* v; bool aot; };

    static std::string dotted(const std::vector<std::string>& segs) {
        std::string p;
        for (auto const& s : segs) p = p.empty() ? s : p + "." + s;
        return p;
    }

    // Emit the body of the section whose table is `t` at dotted `path`
    // (segments `segs`): its values, then dotted keys for implicit
    // containers, then the headers of its explicit descendants.
    void section(const Table& t, const std::string& path,
                 const std::vector<std::string>& segs) {
        std::vector<Deferred> later;
        body(t, path, segs, {}, later);
        flush(later);
    }

    void flush(const std::vector<Deferred>& later) {
        for (auto const& d : later) {
            if (d.aot) {
                for (auto const& e : d.v->as_array()) {
                    out += std::format("\n[[{}]]\n", render_header(d.segs));
                    std::vector<Deferred> nested;
                    body(e.as_table(), dotted(d.segs), d.segs, {}, nested);
                    flush(nested);
                }
            } else {
                out += std::format("\n[{}]\n", render_header(d.segs));
                section(d.v->as_table(), dotted(d.segs), d.segs);
            }
        }
    }

    void body(const Table& t, const std::string& path,
              const std::vector<std::string>& segs,
              const std::vector<std::string>& dottedPrefix,
              std::vector<Deferred>& later) {
        auto prefix = [&](std::string_view k) {
            std::string p;
            for (auto const& s : dottedPrefix) p += render_key(s) + ".";
            return p + render_key(k);
        };
        // `package` first at the root: a manifest opens with the package it
        // declares. Key order carries no meaning in TOML, so this is only
        // the order a reader expects.
        std::vector<const std::pair<const std::string, Value>*> order;
        for (auto const& e : t) order.push_back(&e);
        if (path.empty())
            std::ranges::stable_partition(order,
                [](auto const* e) { return e->first == "package"; });
        for (auto const* e : order) {
            auto const& k = e->first;
            auto const& v = e->second;
            const auto cp = child_path(path, k);
            auto childSegs = segs;
            childSegs.push_back(k);
            if (v.is_array() && ex.contains(cp)) {
                later.push_back(Deferred{ childSegs, &v, true });
                continue;
            }
            if (!v.is_table() || !needs_header(ex, cp, v)) {
                out += prefix(k) + " = " + render_value(v) + "\n";
                continue;
            }
            if (ex.contains(cp)) {
                later.push_back(Deferred{ childSegs, &v, false });
                continue;
            }
            // An implicit container with an explicit descendant: its own
            // values are written as dotted keys from this section, which
            // keeps the container implicit.
            auto nextPrefix = dottedPrefix;
            nextPrefix.push_back(k);
            body(v.as_table(), cp, childSegs, nextPrefix, later);
        }
    }
};

} // namespace detail

std::string serialize(const Document& doc) {
    detail::Writer w{ doc.explicit_tables(), {} };
    w.section(doc.root(), "", {});
    return w.out;
}

// A basic string TOML 1.0 reads back as `raw`. Every control character
// (U+0000-U+001F, U+007F) is escaped, since TOML forbids them unescaped in a
// basic string: the reader accepts `\b`, `\f` and `\uXXXX` (#867), so a value
// may hold one, and `serialize` (the normalised manifest of `mcpp publish`)
// would otherwise write a document no TOML reader accepts. The short forms are
// used where TOML has one, `\uXXXX` elsewhere; `\0`, which this reader also
// accepts, is not TOML 1.0 and is never written.
std::string escape_string(std::string_view raw) {
    std::string out = "\"";
    for (char c : raw) {
        const auto u = static_cast<unsigned char>(c);
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b";  break;
            case '\t': out += "\\t";  break;
            case '\n': out += "\\n";  break;
            case '\f': out += "\\f";  break;
            case '\r': out += "\\r";  break;
            default:
                if (u < 0x20 || u == 0x7F) out += std::format("\\u{:04X}", static_cast<unsigned>(u));
                else out.push_back(c);
        }
    }
    out += '"';
    return out;
}

} // namespace mcpp::libs::toml
