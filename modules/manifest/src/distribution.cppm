// mcpp.manifest.distribution -- `[distribution]` of a library package (SPEC-014 §4.9): what `mcpp pack`
// states of the package it wrote, and what a build that uses the package chooses its form by.

export module mcpp.manifest.distribution;

import std;
import mcpp.libs.toml;

export namespace mcpp::manifest {

// The version of the table this mcpp writes and reads.
inline constexpr int kDistributionFormat = 1;

// One item of `requires`: `glibc >=2.38`, `foo >=1.2 <2`, `msvc-crt ==md`.
struct Range {
    struct Bound { std::string op, value; };

    std::string        text;     // as it is written
    std::string        name;
    std::vector<Bound> bounds;   // none: the text is no range this mcpp knows, and holds for nothing

    // Whether `value`, what a build has of `name`, lies in it. Versions are compared by their
    // numbers, a missing one as 0; `==` compares the text.
    bool holds(std::string_view value) const;
};
Range parse_range(std::string_view text);

struct Distribution {
    struct Leg {
        std::string        name;     // its directory below lib/
        std::string        built;
        std::vector<Range> requires_;
        // The versions this leg alone was made with, beside `dependencies`.
        std::vector<std::string> dependencies;
    };
    // How a program of a system uses the images of `leg` (SPEC-014 §6.1).
    struct Interface {
        std::string              leg;           // the images' target without its architecture
        std::vector<std::string> includeDirs;   // package-relative, as the two below
        std::vector<std::string> sources;
        std::vector<std::string> modules;
        std::vector<std::string> images;        // in the order they are opened
        std::string              carrierName;
        std::string              carrierVersion;
        std::vector<std::string> carrierFeatures;
        std::vector<std::string> completeOn;
        std::vector<std::string> compilers;     // those that compile it; none stated: any
    };

    int                      format = 0;   // 0: the package states none
    std::string              source;
    std::string              sourceSha256;
    std::vector<std::string> features;
    std::vector<std::string> dependencies;
    std::vector<Leg>         legs;
    std::optional<Interface> interface;

    const Leg* leg(std::string_view name) const;
};

// The table. Of a format this mcpp does not know the number alone is read.
std::expected<Distribution, std::string> read_distribution(const mcpp::libs::toml::Table& table);

} // namespace mcpp::manifest

module :private;

namespace mcpp::manifest {

namespace {

namespace t = mcpp::libs::toml;

std::vector<int> numbers(std::string_view version) {
    std::vector<int> out;
    for (auto const part : std::views::split(version.substr(0, version.find('-')), '.')) {
        int n = 0;
        std::from_chars(part.data(), part.data() + part.size(), n);
        out.push_back(n);
    }
    while (!out.empty() && out.back() == 0) out.pop_back();
    return out;
}

bool within(const Range::Bound& bound, std::string_view value) {
    if (bound.op == "==") return value == bound.value;
    const auto order = numbers(value) <=> numbers(bound.value);
    if (bound.op == ">=") return order >= 0;
    if (bound.op == "<")  return order < 0;
    if (bound.op == ">")  return order > 0;
    return order <= 0;
}

std::string text(const t::Table& table, std::string_view key) {
    auto it = table.find(key);
    return it != table.end() && it->second.is_string() ? it->second.as_string() : std::string{};
}

std::vector<std::string> texts(const t::Table& table, std::string_view key) {
    std::vector<std::string> out;
    if (auto it = table.find(key); it != table.end() && it->second.is_array())
        for (auto const& v : it->second.as_array())
            if (v.is_string()) out.push_back(v.as_string());
    return out;
}

const t::Table* table_of(const t::Table& table, std::string_view key) {
    auto it = table.find(key);
    return it != table.end() && it->second.is_table() ? &it->second.as_table() : nullptr;
}

} // namespace

bool Range::holds(std::string_view value) const {
    return !bounds.empty() && std::ranges::all_of(bounds, [&](auto const& b) { return within(b, value); });
}

Range parse_range(std::string_view text) {
    Range out{ .text = std::string(text) };
    std::vector<Range::Bound> bounds;
    for (auto const part : std::views::split(text, ' ')) {
        const std::string_view word(part.begin(), part.end());
        if (word.empty()) continue;
        if (out.name.empty()) { out.name = word; continue; }
        const auto digits = word.find_first_not_of("<>=");
        const auto op = word.substr(0, digits);
        if (digits == word.npos || !std::ranges::contains(std::array{">=", "<=", "==", ">", "<"}, op)) return out;
        bounds.push_back({ std::string(op), std::string(word.substr(digits)) });
    }
    out.bounds = std::move(bounds);
    return out;
}

const Distribution::Leg* Distribution::leg(std::string_view name) const {
    auto it = std::ranges::find_if(legs, [&](const Leg& l) { return l.name == name; });
    return it == legs.end() ? nullptr : &*it;
}

std::expected<Distribution, std::string> read_distribution(const t::Table& table) {
    auto format = table.find("format");
    if (format == table.end() || !format->second.is_int() || format->second.as_int() < 1)
        return std::unexpected(std::string("[distribution] format is a number, 1 or higher"));
    Distribution out{ .format = static_cast<int>(format->second.as_int()) };
    if (out.format > kDistributionFormat) return out;
    out.source       = text(table, "source");
    out.sourceSha256 = text(table, "source_sha256");
    out.features     = texts(table, "features");
    out.dependencies = texts(table, "dependencies");
    if (auto legs = table_of(table, "legs"))
        for (auto const& [name, value] : *legs) {
            if (!value.is_table()) continue;
            Distribution::Leg leg{ .name = name, .built = text(value.as_table(), "built") };
            for (auto const& range : texts(value.as_table(), "requires")) leg.requires_.push_back(parse_range(range));
            leg.dependencies = texts(value.as_table(), "dependencies");
            out.legs.push_back(std::move(leg));
        }
    if (auto made = table_of(table, "interface")) {
        Distribution::Interface in{
            .leg         = text(*made, "leg"),
            .includeDirs = texts(*made, "include_dirs"),
            .sources     = texts(*made, "sources"),
            .modules     = texts(*made, "modules"),
            .images      = texts(*made, "images"),
            .completeOn  = texts(*made, "complete_on"),
            .compilers   = texts(*made, "compilers"),
        };
        if (auto carrier = table_of(*made, "carrier")) {
            in.carrierName     = text(*carrier, "name");
            in.carrierVersion  = text(*carrier, "version");
            in.carrierFeatures = texts(*carrier, "features");
        }
        if (in.leg.empty() || in.images.empty() || in.carrierName.empty())
            return std::unexpected(std::string("[distribution.interface] states its leg, its images and its carrier"));
        out.interface = std::move(in);
    }
    return out;
}

} // namespace mcpp::manifest
