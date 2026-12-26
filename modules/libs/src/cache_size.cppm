// mcpp.libs.cache_size — the grammar of [cache] max_size (mcpp#1153).
//
// The value is a string and one of three things:
//
//   "Infinity"   no size budget; age collection and the other maintenance still run
//   "None"       the build cache is disabled for this home
//   "<n><unit>"  a positive size such as "20GiB"
//
// Every other value is refused. The magnitude letter and the optional `i` are
// read in either case, but the final `B`/`b` is case-sensitive: `MiB` is
// mebibytes of bytes and `Mib` is mebibits (one eighth as many bytes). A size
// must be a whole number of bytes and greater than zero.

export module mcpp.libs.cache_size;

import std;

export namespace mcpp::libs::cache_size {

enum class Kind { Limited, Unlimited, Disabled };

struct Policy {
    Kind           kind = Kind::Limited;
    std::uintmax_t bytes = 0;   // only when kind == Limited
};

std::expected<Policy, std::string> parse(std::string_view text);

} // namespace mcpp::libs::cache_size

module :private;

namespace mcpp::libs::cache_size {

namespace {

std::unexpected<std::string> invalid(std::string_view text, std::string_view why) {
    return std::unexpected(std::format(
        "invalid [cache] max_size value '{}': {}; expected \"Infinity\", \"None\", or a size "
        "such as \"20GiB\" (B bytes, b bits; the case of B/b selects bytes or bits)",
        text, why));
}

} // namespace

std::expected<Policy, std::string> parse(std::string_view text) {
    if (text == "Infinity") return Policy{Kind::Unlimited, 0};
    if (text == "None") return Policy{Kind::Disabled, 0};
    if (text.empty()) return invalid(text, "it is empty");

    std::size_t i = 0;
    std::uintmax_t number = 0;
    while (i < text.size() && std::isdigit(static_cast<unsigned char>(text[i]))) {
        const auto digit = static_cast<std::uintmax_t>(text[i] - '0');
        if (number > (std::numeric_limits<std::uintmax_t>::max() - digit) / 10)
            return invalid(text, "the number is too large");
        number = number * 10 + digit;
        ++i;
    }
    if (i == 0) return invalid(text, "it does not begin with digits");
    if (i == text.size()) return invalid(text, "it names no unit");

    const auto suffix = text.substr(i);
    std::uintmax_t multiplier = 1;
    bool bits = false;
    if (suffix == "B" || suffix == "b") {
        bits = suffix == "b";
    } else {
        const char magnitude = static_cast<char>(std::tolower(static_cast<unsigned char>(suffix[0])));
        int power = 0;
        if (magnitude == 'k') power = 1;
        else if (magnitude == 'm') power = 2;
        else if (magnitude == 'g') power = 3;
        else if (magnitude == 't') power = 4;
        else return invalid(text, "the unit is not one of B, KiB/MiB/GiB/TiB, or their bit forms");
        for (int p = 0; p < power; ++p) multiplier *= 1024;
        std::size_t j = 1;
        if (j < suffix.size() && (suffix[j] == 'i' || suffix[j] == 'I')) ++j;
        if (j + 1 != suffix.size()) return invalid(text, "the unit is not one of B, KiB/MiB/GiB/TiB, or their bit forms");
        if (suffix[j] == 'B') bits = false;
        else if (suffix[j] == 'b') bits = true;
        else return invalid(text, "the unit ends in neither B nor b");
    }

    if (number == 0) return invalid(text, "the size must be greater than zero");
    if (number > std::numeric_limits<std::uintmax_t>::max() / multiplier)
        return invalid(text, "the size is too large");
    auto bytes = number * multiplier;
    if (bits) {
        if (bytes % 8 != 0) return invalid(text, "the size is not a whole number of bytes");
        bytes /= 8;
    }
    if (bytes == 0) return invalid(text, "the size must be greater than zero");
    return Policy{Kind::Limited, bytes};
}

} // namespace mcpp::libs::cache_size
