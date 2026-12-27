// mcpp.pack.prebuilt — the consumer's half of a library package.
//
// A package produced by `mcpp pack` is an ordinary mcpp package: it carries a
// normal `mcpp.toml`, and mcpp's existing "the payload has its own manifest"
// route builds against it with no new code. That is the design, and it is why
// an mcpp too old to know about any of this still WORKS with these packages.
//
// What this module adds is the part an old mcpp cannot do: check that the
// binaries in the package were built for the toolchain about to link them, and
// that the interface sitting next to them is still the one they were built
// from. Both failures are otherwise silent.
//
// THE SECOND ONE IS THE DANGEROUS ONE. Measured on a real build: change one
// line of a shipped interface — swap two `int` members of a struct, which the
// Itanium ABI does not mangle — and the consumer compiles, links, runs, and
// prints transposed data. No diagnostic at any stage. A digest cannot prevent
// a producer from shipping a mismatched pair in the first place (only atomic
// production does that), but it does catch the pair coming apart afterwards,
// which is the case a path dependency or an extracted store is exposed to.
//
// WHAT MARKS A PACKAGE. `provenance` beginning with `mcpp-pack` on any runtime
// artifact. No new key, no new section: the marker is a value in a field that
// has existed since runtime artifacts did.
//
// Design: .agents/docs/2026-08-17-library-distribution-design.md §3.2.

export module mcpp.pack.prebuilt;

import std;
import mcpp.manifest;
import mcpp.pack.abi_tag;

export namespace mcpp::pack {

inline constexpr std::string_view kPackProvenancePrefix = "mcpp-pack";

// Was this manifest written by `mcpp pack`?
bool is_distribution_package(const mcpp::manifest::Manifest& m);

struct PrebuiltCheck {
    std::filesystem::path packageRoot;
    std::string           packageLabel;   // "acme.mathkit@0.1.0", for diagnostics
    AbiTag                current;        // the tag THIS build would publish
    // The files the package's link statement names in this build
    // (mcpp.build.linked_files): the artifacts among them are what this build
    // links.
    std::vector<std::filesystem::path> linked;
    // What this build has of each name a range of `[distribution]` asks (SPEC-014 §4.9). A package
    // that states ranges is held to them; without them, to the exact tag.
    const std::map<std::string, std::string>* values = nullptr;
};

// The first range of `leg` this build does not meet, as a build says it; empty when it meets all.
std::string unmet_requirement(const mcpp::manifest::Distribution::Leg& leg,
                              const std::map<std::string, std::string>& values);

// Refuse, with a message the reader can act on, or accept.
//
// Order matters and is the order of the diagnostic: a package that is for
// another architecture entirely should say so before it complains about a
// digest, because the digest is not what the user has to fix.
std::expected<void, std::string>
check_prebuilt(const mcpp::manifest::Manifest& m, const PrebuiltCheck& in);

// Whether the interface of the library `artifact` is C++: its tag names the C++ dimensions, or the leg it lies
// in states a language level (SPEC-014 §4.9), as one whose interface is headers does.
bool has_cxx_interface(const mcpp::manifest::Manifest& m, const std::filesystem::path& packageRoot,
                       const mcpp::manifest::RuntimeArtifact& artifact);

// Every interface the package states is the one its binaries were made with.
std::expected<void, std::string>
check_interfaces(const mcpp::manifest::Manifest& m, const std::filesystem::path& root, std::string_view label);

} // namespace mcpp::pack

module :private;

import mcpp.build.linked_files;
import mcpp.libs.path_identity;
import mcpp.pack.digest;

namespace mcpp::pack {

namespace {

bool is_library_role(std::string_view role) {
    return role == "static-library" || role == "shared-library";
}

// Whether the library a link names is the artifact at `artifact`: the same
// library name in the same directory, so a PE import library is its DLL's.
bool links(const std::vector<std::filesystem::path>& linked, const std::filesystem::path& artifact) {
    return std::ranges::any_of(linked, [&](const std::filesystem::path& file) {
        return mcpp::build::library_stem(file) == mcpp::build::library_stem(artifact)
            && mcpp::libs::path_identity::same(file.parent_path(), artifact.parent_path());
    });
}

// One range against what the build has; none when it is met.
std::optional<TagMismatch> unmet(const mcpp::manifest::Range& range, const std::map<std::string, std::string>& values) {
    // The values name every range this build has a rule for, empty where it lacks the thing.
    const auto have = values.find(range.name);
    if (have != values.end() && !have->second.empty() && range.holds(have->second)) return std::nullopt;
    // A build over source layers of its own has no base package: a static library names C and C++ alone.
    if (have == values.end() && range.name == "libokrt") return std::nullopt;
    const auto space = range.text.find(' ');
    auto need = space == std::string::npos ? std::string{} : range.text.substr(space + 1);
    if (range.bounds.empty() || have == values.end())
        return TagMismatch{ range.name, need, "no rule for that name in this mcpp" };
    return TagMismatch{ range.name, need, have->second.empty() ? "no " + range.name : have->second };
}

// The leg of `[distribution]` an artifact lies in: its directory below `lib/`, without `shared`.
const mcpp::manifest::Distribution::Leg* leg_of(const mcpp::manifest::Manifest& m, const std::filesystem::path& root,
                                                const std::filesystem::path& artifact) {
    auto dir = artifact.lexically_normal().lexically_relative((root / "lib").lexically_normal()).parent_path();
    if (dir.filename() == "shared") dir = dir.parent_path();
    return m.distribution.leg(dir.generic_string());
}

} // namespace

std::string unmet_requirement(const mcpp::manifest::Distribution::Leg& leg,
                              const std::map<std::string, std::string>& values) {
    for (auto const& range : leg.requires_)
        if (auto bad = unmet(range, values))
            return std::format("it needs {}, this build has {}", range.text, bad->got);
    return {};
}

bool has_cxx_interface(const mcpp::manifest::Manifest& m, const std::filesystem::path& packageRoot,
                       const mcpp::manifest::RuntimeArtifact& artifact) {
    if (const auto tag = parse_abi_tag(artifact.abi); tag && !tag->c_surface()) return true;
    auto const* leg = leg_of(m, packageRoot, artifact.path.is_absolute() ? artifact.path : packageRoot / artifact.path);
    return leg && std::ranges::contains(leg->requires_, "c++", &mcpp::manifest::Range::name);
}

bool is_distribution_package(const mcpp::manifest::Manifest& m) {
    for (auto const& a : m.runtimeConfig.artifacts)
        if (a.provenance.starts_with(kPackProvenancePrefix)) return true;
    return false;
}

std::expected<void, std::string>
check_prebuilt(const mcpp::manifest::Manifest& m, const PrebuiltCheck& in)
{
    std::error_code ec;

    // ── 1. the artifacts are where the manifest says ──────────────────
    //
    // A package whose `lib/` was trimmed in transit links against nothing and
    // fails at the linker, naming a path nobody recognises.
    for (auto const& a : m.runtimeConfig.artifacts) {
        if (!a.provenance.starts_with(kPackProvenancePrefix)) continue;
        auto abs = a.path.is_absolute() ? a.path : in.packageRoot / a.path;
        if (!std::filesystem::exists(abs, ec)) {
            return std::unexpected(std::format(
                "{}: the package declares an artifact at '{}', and it is not there.\n"
                "  The package is incomplete — re-download or re-pack it.",
                in.packageLabel, a.path.string()));
        }
    }

    // ── 2. the artifact this build links accepts this toolchain ───────
    //
    // WHAT IS CHECKED IS WHAT IS LINKED (design 2026-12-25, M7): a package
    // that carries two C++ libraries' builds was accepted while either fitted,
    // and the build linked the other. Where the link statement names no
    // published artifact, one of them has to fit, which is the older rule.
    auto at_root = [&](const std::filesystem::path& p) {
        return p.is_absolute() ? p : in.packageRoot / p;
    };
    std::vector<const mcpp::manifest::RuntimeArtifact*> libraries, chosen;
    for (auto const& a : m.runtimeConfig.artifacts) {
        if (!a.provenance.starts_with(kPackProvenancePrefix)) continue;
        if (!is_library_role(a.role)) continue;
        libraries.push_back(&a);
        if (links(in.linked, at_root(a.path))) chosen.push_back(&a);
    }

    // The mismatch of one artifact; empty when it accepts this toolchain,
    // declares nothing, or declares a tag this mcpp cannot read.
    auto mismatch = [&](const mcpp::manifest::RuntimeArtifact& a) -> std::vector<TagMismatch> {
        if (a.abi.empty()) return {};
        auto published = parse_abi_tag(a.abi);
        if (!published) return {};
        // The device dimension travels beside the tag rather than inside it.
        published->accel = parse_accel(a.accel);
        auto bad = tag_check(*published, in.current);
        auto const* leg = in.values ? leg_of(m, in.packageRoot, at_root(a.path)) : nullptr;
        if (leg) {
            // The compiler is not constrained, and the ranges state the floors; another C++ standard
            // library is still refused by the tag.
            const auto named = [](std::string_view v) {
                return v.substr(0, v.find_last_not_of("0123456789") + 1);
            };
            std::erase_if(bad, [&](const TagMismatch& t) {
                return t.dimension == "compiler" || t.dimension == "standard"
                    || (t.dimension == "stdlib" && named(t.need) == named(t.got)); });
            for (auto const& range : leg->requires_)
                if (auto missed = unmet(range, *in.values)) bad.push_back(std::move(*missed));
        }
        return bad;
    };
    const mcpp::manifest::RuntimeArtifact* refused = nullptr;
    std::vector<TagMismatch> bestRefusal;
    if (!chosen.empty()) {
        for (auto const* a : chosen)
            if (auto bad = mismatch(*a); !bad.empty()) { refused = a; bestRefusal = bad; break; }
    } else if (std::ranges::all_of(libraries, [&](auto const* a) { return !mismatch(*a).empty(); })) {
        // Keep the CLOSEST refusal to show: the one that disagrees least is
        // the one the user is most likely able to act on.
        for (auto const* a : libraries)
            if (auto bad = mismatch(*a); bestRefusal.empty() || bad.size() < bestRefusal.size()) {
                refused = a;
                bestRefusal = bad;
            }
    }

    if (refused) {
        // The device dimension is not part of the tag string, so a listing
        // that printed only the tag would show two indistinguishable lines for
        // a package publishing a CPU and a device build of the same triple.
        // A leg holds an archive and a shared library: its tag is said once.
        std::string tags;
        for (auto const* a : libraries) {
            if (a->abi.empty()) continue;
            const auto line = std::format("\n                   {}", a->accel.empty()
                                              ? a->abi : std::format("{}  accel={}", a->abi, a->accel));
            if (!(tags + '\n').contains(line + '\n')) tags += line;
        }
        std::string why;
        bool accelOnly = !bestRefusal.empty();
        for (auto const& b : bestRefusal) {
            why += std::format("\n    {:<9} needs {}, this build has {}", b.dimension, b.need, b.got);
            if (b.dimension != "accel") accelOnly = false;
        }
        // The remedy differs by dimension, and the generic one is actively
        // misleading for the device axis: pinning [toolchain] cannot change
        // which GPU architecture a build targets.
        const std::string fix = accelOnly
            ? std::string(
                "  fix: build for an architecture the package carries (--accel), or take\n"
                "       a variant that carries no device code (--no-accel), or ask the\n"
                "       publisher for one covering yours.")
            : std::string(
                "  fix: ask the publisher for a build matching your toolchain, or pin\n"
                "       [toolchain] to the one the package was built with.");
        // The device dimension travels beside the tag, so the summary line has
        // to name it too or it contradicts the per-dimension list below.
        const std::string current = in.current.accel.empty()
            ? in.current.str()
            : std::format("{}  accel={}", in.current.str(),
                          accel_str(in.current.accel));
        return std::unexpected(std::format(
            "{}: no prebuilt artifact matches this toolchain.\n"
            "  your toolchain : {}\n"
            "  published tags :{}\n"
            "{}"
            "  closest is {}, and it differs on:{}\n"
            "{}",
            in.packageLabel, current, tags,
            chosen.empty() ? std::string{}
                           : std::format("  this build links {}\n", refused->path.generic_string()),
            refused->abi, why, fix));
    }

    // ── 3. the interface is the one the binaries were built from ──────
    return check_interfaces(m, in.packageRoot, in.packageLabel);
}

std::expected<void, std::string>
check_interfaces(const mcpp::manifest::Manifest& m, const std::filesystem::path& root, std::string_view label)
{
    std::error_code ec;
    for (auto const& a : m.runtimeConfig.artifacts) {
        if (!a.provenance.starts_with(kPackProvenancePrefix)) continue;
        if (a.role != "interface" || a.digest.empty()) continue;

        auto dir = a.path.is_absolute() ? a.path : root / a.path;
        std::vector<std::filesystem::path> files;
        if (std::filesystem::is_directory(dir, ec)) {
            for (auto const& e : std::filesystem::recursive_directory_iterator(dir, ec))
                if (e.is_regular_file()) files.push_back(e.path());
        } else if (std::filesystem::is_regular_file(dir, ec)) {
            files.push_back(dir);
        }
        auto now = interface_set_digest(files);
        if (now != a.digest) {
            return std::unexpected(std::format(
                "{}: '{}' does not match what was packaged.\n"
                "  recorded {}\n"
                "  found    {}\n"
                "  The published interface and the prebuilt binaries are produced\n"
                "  together and are not separately replaceable: an edited interface\n"
                "  compiles and links against binaries that no longer agree with it,\n"
                "  and the result is wrong at run time with no diagnostic.\n"
                "  fix: restore the package from its original archive.",
                label, a.path.string(), a.digest, now));
        }
    }
    return {};
}

} // namespace mcpp::pack
