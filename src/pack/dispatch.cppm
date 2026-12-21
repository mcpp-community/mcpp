// mcpp.pack.dispatch — the part of a provided format's pass that a program's
// pack and a library's pack share: which artifact actions the request
// introduced, verifying the products those actions declared, placing them
// under `-o <directory>/`, and reporting them. One rule, one implementation:
// a library's dispatch used to carry a copy that drifted from the program's.

export module mcpp.pack.dispatch;

import std;
import mcpp.manifest;
import mcpp.ui;

export namespace mcpp::pack {

// The identity of an artifact action: unique within the package that declared
// it, and nothing more.
using ArtifactIdentities = std::set<std::pair<std::string, std::string>>;

// The artifact actions a plan already had, before a format was requested. A
// dispatch reports what the REQUEST introduced; this is the other half of that
// subtraction.
ArtifactIdentities artifact_identities(
    std::span<const mcpp::manifest::BuildAction> actions);

// Whether `action` is an artifact action this request introduced: an artifact
// action whose identity was absent before the format was requested.
bool introduced_artifact(const mcpp::manifest::BuildAction& action,
                         const ArtifactIdentities& preexisting);

// What an artifact action submits: its outputs and the inputs they consume.
struct SubmittedProducts {
    std::vector<std::string> outputs;
    std::vector<std::string> inputs;
};

void add_submitted(SubmittedProducts& into,
                   const mcpp::manifest::BuildAction& action);

// Resolve a declared output against the build's output directory.
std::filesystem::path absolute_output(const std::filesystem::path& outputDir,
                                      const std::string& path);

// Copy a provider's distributable `product` into `dir` under its own name,
// with those of `beside` (outputs the product consumed) below the product's
// own directory, at their places relative to it. Each destination is replaced,
// and nothing else in `dir` is touched. Returns why it failed, or nothing.
std::string copy_distributable(const std::filesystem::path& product,
                               const std::vector<std::filesystem::path>& beside,
                               const std::filesystem::path& dir);

struct PackedProducts {
    // Terminal outputs: outputs no other introduced action consumes.
    std::vector<std::filesystem::path> reported;
    // Outputs consumed by another introduced action, carried beside a product
    // that reads them (dist-web's script and module, for example).
    std::vector<std::filesystem::path> intermediate;
};

// Remove declared outputs before a drive that may continue past a failure, so
// a file a previous pass left in place cannot be read as this pass's product.
void clear_declared_outputs(
    std::span<const std::string> outputs,
    const std::function<std::filesystem::path(const std::string&)>& absolute_of);

// Verify every declared output exists, classify terminal and intermediate
// outputs, fall back to the intermediate set when a provider wrote a cycle,
// and, when `outputDir` is non-empty, copy each terminal output below it with
// its consumed outputs beside it; when `outputFile` is (`-o <file>`), the one
// terminal output is copied to that name. Returns the prepared products or why
// the pass failed.
std::expected<PackedProducts, std::string> collect_products(
    std::string_view format,
    const SubmittedProducts& submitted,
    const std::function<std::filesystem::path(const std::string&)>& absolute_of,
    bool driveFailed,
    const std::filesystem::path& outputDir = {},
    const std::filesystem::path& outputFile = {});

// The refusal of a format a package declared and no build program submitted.
std::string no_action_claimed(std::string_view format,
                              std::string_view said = {});

// The human report of what a dispatched format produced. A format may submit
// one output per file of a distribution tree (1,309 for one program of the
// validation project), and a line per file then buries the rest of the pass.
// Up to `kListedOutputs` outputs are named one per line; more are named by the
// entry each lies in below their common parent, with a count, and --verbose
// names every one. `--message-format json` lists every output in either case.
void report_packed(const std::vector<std::filesystem::path>& outputs,
                   const mcpp::ui::PathContext& pathCtx);

} // namespace mcpp::pack

module :private;

import mcpp.log;
import mcpp.libs.copy;

namespace mcpp::pack {

namespace detail {

constexpr std::size_t kListedOutputs = 8;

} // namespace detail

void clear_declared_outputs(
    std::span<const std::string> outputs,
    const std::function<std::filesystem::path(const std::string&)>& absolute_of)
{
    std::error_code ec;
    for (auto const& o : outputs) std::filesystem::remove_all(absolute_of(o), ec);
}

ArtifactIdentities artifact_identities(
    std::span<const mcpp::manifest::BuildAction> actions)
{
    ArtifactIdentities out;
    for (auto const& a : actions)
        if (a.role == mcpp::manifest::BuildAction::Role::Artifact)
            out.emplace(a.packageName, a.id);
    return out;
}

bool introduced_artifact(const mcpp::manifest::BuildAction& action,
                         const ArtifactIdentities& preexisting)
{
    return action.role == mcpp::manifest::BuildAction::Role::Artifact
        && !preexisting.contains({action.packageName, action.id});
}

void add_submitted(SubmittedProducts& into,
                   const mcpp::manifest::BuildAction& action)
{
    for (auto const& o : action.outputs) into.outputs.push_back(o);
    for (auto const& i : action.inputs)  into.inputs.push_back(i);
}

std::filesystem::path absolute_output(const std::filesystem::path& outputDir,
                                      const std::string& path)
{
    auto q = std::filesystem::path(path).is_absolute()
           ? std::filesystem::path(path) : outputDir / path;
    return q.lexically_normal();
}

std::string copy_distributable(const std::filesystem::path& product,
                               const std::vector<std::filesystem::path>& beside,
                               const std::filesystem::path& dir)
{
    namespace fs = std::filesystem;
    const auto base = product.parent_path().lexically_normal();
    std::vector<std::pair<fs::path, fs::path>> copies{{product, dir / product.filename()}};
    for (auto const& b : beside) {
        const auto rel = b.lexically_normal().lexically_relative(base);
        if (rel.empty() || *rel.begin() == "..") continue;
        copies.emplace_back(b, dir / rel);
    }
    std::error_code ec;
    for (auto const& [from, to] : copies) {
        fs::remove_all(to, ec);
        if (to.has_parent_path()) fs::create_directories(to.parent_path(), ec);
        const bool directory = fs::is_directory(from, ec);
        ec = directory ? mcpp::libs::copy::tree(from, to, /*followLinks=*/true) : mcpp::libs::copy::file(from, to);
        if (ec) return std::format("cannot write {}: {}", to.string(), ec.message());
    }
    return {};
}

std::expected<PackedProducts, std::string> collect_products(
    std::string_view format,
    const SubmittedProducts& submitted,
    const std::function<std::filesystem::path(const std::string&)>& absolute_of,
    bool driveFailed,
    const std::filesystem::path& outputDir,
    const std::filesystem::path& outputFile)
{
    std::set<std::filesystem::path> consumed;
    for (auto const& i : submitted.inputs) consumed.insert(absolute_of(i));
    PackedProducts products;
    for (auto const& o : submitted.outputs) {
        auto abs = absolute_of(o);
        std::error_code ec;
        if (!std::filesystem::is_regular_file(abs, ec)
            && !std::filesystem::is_directory(abs, ec)) {
            // A drive that failed says why; its missing file is the pass's
            // failure, not a success that carried nothing.
            return std::unexpected(driveFailed
                ? std::format("--pkg-format {} did not produce {}: its step failed",
                              format, abs.string())
                : std::format("--pkg-format {} reported success and produced nothing at {}",
                              format, abs.string()));
        }
        if (consumed.contains(abs)) products.intermediate.push_back(std::move(abs));
        else products.reported.push_back(std::move(abs));
    }
    // Every output consumed by another: a cycle a provider should not write,
    // reported as all outputs rather than as nothing.
    if (products.reported.empty()) products.reported = products.intermediate;
    if (!outputDir.empty()) {
        std::error_code ec;
        for (auto& r : products.reported) {
            const auto into = std::filesystem::absolute(outputDir / r.filename(), ec).lexically_normal();
            // A provider may have written it there already (the okb is written
            // beside the staged tree, in target/dist/): removing the
            // destination would remove the product.
            if (into == r.lexically_normal()) continue;
            if (auto why = copy_distributable(r, products.intermediate, into.parent_path()); !why.empty())
                return std::unexpected(why);
            r = into;
        }
    }
    // `-o <file>` names the one product (measured: `-o dist/mcpp-<v>.okb` left the okb in
    // target/dist/ and wrote nothing there); a format that writes several takes a directory.
    if (!outputFile.empty()) {
        if (products.reported.size() != 1)
            return std::unexpected(std::format(
                "-o names one file, and --pkg-format {} wrote {}.\n  use: -o <directory>/",
                format, products.reported.size()));
        std::error_code ec;
        auto& r = products.reported.front();
        const auto into = std::filesystem::absolute(outputFile, ec).lexically_normal();
        if (into != r.lexically_normal()) {
            if (auto why = copy_distributable(r, products.intermediate, into.parent_path()); !why.empty())
                return std::unexpected(why);
            const auto copied = into.parent_path() / r.filename();
            if (copied != into) {
                std::filesystem::rename(copied, into, ec);
                if (ec) return std::unexpected(std::format("cannot write {}: {}", into.string(), ec.message()));
            }
            r = into;
        }
    }
    return products;
}

std::string no_action_claimed(std::string_view format, std::string_view said)
{
    if (!said.empty())
        return std::format("no action claimed --pkg-format '{}'.{}", format, said);
    return std::format(
        "no action claimed --pkg-format '{}'.\n"
        "  A package declared it provides this format, and no build "
        "program submitted a new\n"
        "  `role = \"artifact\"` action when it was asked for.\n"
        "  The provider must gate on the request and not on anything "
        "else:\n"
        "      mcpp::provides_pack_format(\"{}\");                     "
        "// always\n"
        "      if (std::string_view(mcpp::pack_format()) == \"{}\") ..."
        "   // then submit",
        format, format, format);
}

void report_packed(const std::vector<std::filesystem::path>& outputs,
                   const mcpp::ui::PathContext& pathCtx)
{
    if (outputs.size() <= detail::kListedOutputs || mcpp::log::is_verbose()) {
        for (auto const& o : outputs)
            mcpp::ui::status("Packed", mcpp::ui::shorten_path(o, pathCtx));
        return;
    }
    auto parent = outputs.front().parent_path();
    for (auto const& o : outputs) {
        auto a = parent.begin(), b = o.begin();
        std::filesystem::path common;
        for (; a != parent.end() && b != o.end() && *a == *b; ++a, ++b) common /= *a;
        parent = common;
    }
    // Each entry, in the order first reached, with the outputs below it and
    // whether it is itself an output (then named alone).
    struct Entry { std::filesystem::path path; std::size_t outputs = 0; bool isOutput = false; };
    std::vector<Entry> entries;
    for (auto const& o : outputs) {
        // Outputs with no common parent (two drives) are named one by one.
        const auto rel = parent.empty() ? std::filesystem::path{} : o.lexically_relative(parent);
        const auto path = rel.empty() || rel == "." ? o : parent / *rel.begin();
        auto it = std::ranges::find(entries, path, &Entry::path);
        if (it == entries.end()) it = entries.insert(entries.end(), Entry{path});
        ++it->outputs;
        it->isOutput = it->isOutput || path == o;
    }
    for (auto const& e : entries)
        mcpp::ui::status("Packed", e.outputs == 1 && e.isOutput
            ? mcpp::ui::shorten_path(e.path, pathCtx)
            : std::format("{} ({} {})", mcpp::ui::shorten_path(e.path, pathCtx), e.outputs,
                          e.outputs == 1 ? "file" : "files"));
}

} // namespace mcpp::pack
