// mcpp.libs.json_fields - the JSON mcpp reads from other programs and writes
// for them, through nlohmann.json.
//
// The events xlings streams, a test program's protocol, a build record and a
// library's module manifest are read field by field; machine output is
// written as text with strings escaped. Each reader once held its own accessor
// and each writer its own escaper (six and four copies); one reading and one
// escaping now serve all of them, and they are the library's.

export module mcpp.libs.json_fields;

import std;
import nlohmann.json;

export namespace mcpp::libs::json_fields {

// The string at `key` of the object `j`: empty when `j` is not an object, has
// no such key, or holds another type there. Never throws: what another program
// wrote is read, not trusted.
std::string text(const nlohmann::json& j, std::string_view key);

// The number at `key`, or nullopt as for `text`.
std::optional<double> number(const nlohmann::json& j, std::string_view key);

// The boolean at `key`, or false as for `text`.
bool flag(const nlohmann::json& j, std::string_view key);

// The non-negative integer at `key` (a count, a size in bytes), or nullopt as
// for `text`.
std::optional<std::uint64_t> count(const nlohmann::json& j, std::string_view key);

// The strings of the array at `key`, in order, its other elements left out;
// empty as for `text`.
std::vector<std::string> texts(const nlohmann::json& j, std::string_view key);

// The string at `path`, a key of the outermost object and of each object it
// leads to, of the JSON text `json`; empty as for `text`. Read no further than
// the answer, and nothing else is built: a file that has grown by megabytes
// answers a question about its head in the time of its head (mcpp#1174).
std::string text_at(std::string_view json, std::initializer_list<std::string_view> path);

// `s` as the inside of a JSON string, the quotes left to the caller: the
// library's escaping, with bytes that are not UTF-8 replaced (U+FFFD) rather
// than refused.
std::string escaped(std::string_view s);

} // namespace mcpp::libs::json_fields

module :private;

namespace mcpp::libs::json_fields {

namespace {

const nlohmann::json* field(const nlohmann::json& j, std::string_view key) {
    if (!j.is_object()) return nullptr;
    const auto it = j.find(std::string(key));
    return it == j.end() ? nullptr : &*it;
}

// Follows one path of keys through the events of a parse, and stops it, by the
// `false` a handler answers, at the value there or where an object of the path
// ends without it.
class StringAt final : public nlohmann::json::json_sax_t {
public:
    explicit StringAt(std::span<const std::string_view> path) : path_(path) {}
    std::string found;

    bool null() override { return !answer(); }
    bool boolean(bool) override { return !answer(); }
    bool number_integer(number_integer_t) override { return !answer(); }
    bool number_unsigned(number_unsigned_t) override { return !answer(); }
    bool number_float(number_float_t, const string_t&) override { return !answer(); }
    bool binary(binary_t&) override { return !answer(); }
    bool string(string_t& s) override {
        if (!answer()) return true;
        found = std::move(s);
        return false;
    }
    bool key(string_t& k) override {
        if (open_ == along_) here_ = k == path_[open_ - 1];
        return true;
    }
    bool start_object(std::size_t) override {
        if (answer()) return false;
        if (open_ == along_ && (open_ == 0 || here_)) ++along_;
        ++open_;
        return true;
    }
    bool start_array(std::size_t) override { return !answer() && ++open_; }
    bool end_object() override { return leave(); }
    bool end_array() override { return leave(); }
    bool parse_error(std::size_t, const std::string&, const nlohmann::json::exception&) override { return false; }

private:
    // Whether the value at hand is the one the whole path names.
    bool answer() const { return open_ == along_ && here_ && open_ == path_.size(); }
    bool leave() { return open_-- != along_; }

    std::span<const std::string_view> path_;
    std::size_t open_ = 0;    // the containers around the value at hand
    std::size_t along_ = 0;   // how many of them, from the outermost, are the path's objects
    bool here_ = false;       // the last key met in the innermost of those is the path's
};

} // namespace

std::string text_at(std::string_view json, std::initializer_list<std::string_view> path) {
    StringAt at({path.begin(), path.size()});
    (void)nlohmann::json::sax_parse(json, &at);
    return std::move(at.found);
}

std::string text(const nlohmann::json& j, std::string_view key) {
    const auto* f = field(j, key);
    return f && f->is_string() ? f->get<std::string>() : std::string{};
}

std::optional<double> number(const nlohmann::json& j, std::string_view key) {
    const auto* f = field(j, key);
    if (!f || !f->is_number()) return std::nullopt;
    return f->get<double>();
}

bool flag(const nlohmann::json& j, std::string_view key) {
    const auto* f = field(j, key);
    return f && f->is_boolean() && f->get<bool>();
}

std::optional<std::uint64_t> count(const nlohmann::json& j, std::string_view key) {
    const auto* f = field(j, key);
    if (!f || !(f->is_number_unsigned() || (f->is_number_integer() && f->get<std::int64_t>() >= 0)))
        return std::nullopt;
    return f->get<std::uint64_t>();
}

std::vector<std::string> texts(const nlohmann::json& j, std::string_view key) {
    std::vector<std::string> out;
    if (const auto* f = field(j, key); f && f->is_array())
        for (auto const& v : *f)
            if (v.is_string()) out.push_back(v.get<std::string>());
    return out;
}

std::string escaped(std::string_view s) {
    const auto quoted = nlohmann::json(std::string(s)).dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    return quoted.substr(1, quoted.size() - 2);
}

} // namespace mcpp::libs::json_fields
