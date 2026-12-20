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

} // namespace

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
