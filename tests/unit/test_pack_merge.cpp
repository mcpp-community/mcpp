// The manifests of library packages of one source, united by `mcpp pack --merge` (mcpp.pack.manifest_emit,
// SPEC-014 §4.6): what one pack of all their legs writes, whatever order the inputs are named in.
import std;
import mcpplibs.mtest;
import mcpp.manifest;
import mcpp.pack.distribution;
import mcpp.pack.manifest_emit;

using namespace mcpplibs::mtest;

namespace {

using mcpp::pack::PackageDoc;
using mcpp::pack::PackageLeg;

PackageLeg leg(std::string triple, std::string file, bool shared, bool beside = false) {
    PackageLeg l;
    l.triple = triple;
    l.dir = triple;
    l.beside = beside;
    l.libFile = beside ? "shared/" + file : file;
    l.linkFile = l.libFile;
    l.linkName = "z";
    l.abiTag = triple;
    l.digest = "fnv1a:" + std::to_string(std::hash<std::string>{}(triple + file));
    l.buildKey = "key-" + triple;
    l.shared = shared;
    l.built = "gcc 16.1.0";
    l.ranges = {"glibc >=2.14"};
    return l;
}

PackageDoc doc(std::vector<PackageLeg> legs) {
    PackageDoc d;
    d.namespace_ = "compat";
    d.name = "zlib";
    d.version = "1.4";
    d.builtBy = "2026.12.26.1";
    d.includeDirs = {"include"};
    d.interfaceDigests = {{"include", "fnv1a:1111111111111111"}};
    d.targetName = "zlib";
    d.source = "compat.zlib@1.4";
    d.sourceSha256 = std::string(64, 'a');
    d.targetShared = std::ranges::all_of(legs, [](auto const& l) { return l.shared; });
    d.legs = std::move(legs);
    return d;
}

PackageDoc images_doc(const std::string& arch) {
    auto d = doc({leg(arch + "-openkal", "libz.a", false), leg(arch + "-openkal", "libz.okso", true, true)});
    d.interfaceDigests.emplace_back("interface-c", "fnv1a:2222222222222222");
    mcpp::manifest::Distribution::Interface in;
    in.leg = "openkal";
    in.includeDirs = {"interface-c"};
    in.sources = {"interface-c/src/z.c"};
    in.images = {"shared/libz.okso"};
    in.carrierName = "openkal-run";
    in.carrierVersion = "^0.10.0";
    in.completeOn = {"linux", "macos", "windows"};
    d.interface = in;
    d.interfaceImages = {{"lib/" + arch + "-openkal/shared/libz.okso", "sha256:" + arch}};
    return d;
}

std::string merged(std::vector<std::pair<std::string, std::string>> inputs) {
    auto text = mcpp::pack::merge_package_manifests(std::move(inputs));
    return text ? *text : "refused: " + text.error();
}

std::string refusal(std::vector<std::pair<std::string, std::string>> inputs) {
    auto text = mcpp::pack::merge_package_manifests(std::move(inputs));
    return text ? std::string("merged") : text.error();
}

std::string emit(const PackageDoc& d) { return mcpp::pack::emit_package_manifest(d); }

namespace fs = std::filesystem;
namespace dist = mcpp::pack::distribution;

void write(const fs::path& file, std::string_view text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

std::string slurp(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

// A described library package of one leg at `root`, whose one header every leg shares.
fs::path library_package(const fs::path& root, const std::string& triple, const PackageDoc& manifest) {
    write(root / "include" / "z.h", "int z;\n");
    write(root / "lib" / triple / "libz.a", "archive of " + triple);
    write(root / "mcpp.toml", emit(manifest));
    dist::Package p;
    p.name = "zlib";
    p.version = "1.4";
    p.linkage = "static";
    p.mode = "library";
    p.kind = "library";
    p.legs = {triple};
    p.runsOnSelf = {"linux-x86_64"};
    p.runsOnSet = true;
    if (triple.ends_with("openkal")) {
        p.runsOnSelf.clear();
        p.runsOnWith["okrun"] = {"linux-x86_64", "macos-x86_64"};
    }
    dist::Stated stated;
    stated.role["lib/" + triple + "/libz.a"] = "library";
    stated.leg["lib/" + triple + "/libz.a"] = triple;
    expect(fatal(bool(dist::describe(root, p, stated))));
    return root;
}

}  // namespace

UTest one_pack_of_all_the_legs{"PackMerge/WritesWhatOnePackOfAllTheLegsWrites", [] {
    const auto native = doc({leg("x86_64-linux-gnu", "libz.a", false)});
    const auto images = images_doc("x86_64");
    auto all = images_doc("x86_64");
    all.legs.insert(all.legs.begin(), native.legs.front());

    const std::string a = emit(native), b = emit(images);
    const auto one = merged({{"native", a}, {"images", b}});
    expect(one == emit(all)) << one << "---\n" << emit(all);
    expect(merged({{"images", b}, {"native", a}}) == one);
}};

// What a package places beside a program is the package's: one line of `[runtime]`, the same in each input.
UTest what_a_package_places{"PackMerge/WhatAPackagePlacesIsStatedOnceAndTheSameInEachInput", [] {
    const std::vector<mcpp::manifest::DeployEntry> licence{{"deploy/licenses/zlib/LICENSE", "licenses/zlib", {}}};
    auto native = doc({leg("x86_64-linux-gnu", "libz.a", false)});
    auto images = images_doc("x86_64");
    const auto without = emit(images);
    native.placed = images.placed = licence;
    auto all = images;
    all.legs.insert(all.legs.begin(), native.legs.front());
    const auto one = merged({{"native", emit(native)}, {"images", emit(images)}});
    expect(one == emit(all)) << one << "---\n" << emit(all);
    expect(one.contains("deploy = [{ from = \"deploy/licenses/zlib/LICENSE\", to = \"licenses/zlib\" }]\n")) << one;
    const auto read = mcpp::manifest::parse_string(one, "mcpp.toml");
    expect(fatal(bool(read))) << read.error().message;
    expect(eq(read->runtimeConfig.linkIntent.deploy.size(), std::size_t{1}));
    const auto refused = refusal({{"native", emit(native)}, {"images", without}});
    expect(refused.contains("place different files beside a program ([runtime] deploy)")) << refused;
}};

UTest two_architectures_of_images{"PackMerge/ImagesOfTwoArchitecturesShareOneInterface", [] {
    const auto text = merged({{"x", emit(images_doc("x86_64"))}, {"a", emit(images_doc("aarch64"))}});
    expect(text.starts_with("# Generated by")) << text;
    const auto at = text.find("[distribution.legs.\"aarch64-openkal\"]");
    expect(at != std::string::npos && at < text.find("[distribution.legs.\"x86_64-openkal\"]")) << text;
    expect(text.find("[distribution.interface]") == text.rfind("[distribution.interface]")) << text;
}};

UTest what_cannot_be_united{"PackMerge/WhatDiffersIsRefusedByName", [] {
    const auto native = doc({leg("x86_64-linux-gnu", "libz.a", false)});
    const auto a = emit(native);
    const auto says = [&](const PackageDoc& other, std::string_view what) {
        const auto why = refusal({{"one", a}, {"two", emit(other)}});
        expect(why.find(what) != std::string::npos) << what << " in: " << why;
    };
    auto other = native;
    other.legs.front().digest = "fnv1a:other";
    says(other, "facts of lib/x86_64-linux-gnu/libz.a");
    other = native;
    other.legs.front().ranges = {"glibc >=2.34"};
    says(other, "facts of the leg x86_64-linux-gnu");
    other = native;
    other.interfaceDigests = {{"include", "fnv1a:3333333333333333"}};
    says(other, "interfaces (include)");
    other = native;
    other.version = "1.5";
    says(other, "package");
    other = native;
    other.features = {"gz"};
    says(other, "[distribution]");
    other = native;
    other.builtBy = "2027.1.1.1";
    says(other, "different mcpp versions");
    // One leg described twice states one set of dependencies.
    other = native;
    other.legs.front().dependencies = {{"compat.base", "\"1.0.0\""}};
    says(other, "other dependencies of");
}};

PackageLeg with_dependencies(PackageLeg l, std::vector<std::pair<std::string, std::string>> named) {
    for (auto const& [name, version] : named) {
        l.dependencies.push_back({name, "\"" + version + "\""});
        l.builtWith.push_back(name + "@" + version);
    }
    return l;
}

// `[target.'cfg(env = "musl")'.dependencies]` of a source: the musl leg has one dependency
// more. What every leg has is stated once; the rest is stated for the leg's target, in
// whichever order the legs were built.
UTest dependencies_of_one_leg{"PackMerge/WhatOnlySomeLegsHaveIsStatedForTheirTargets", [] {
    const auto gnu = with_dependencies(leg("x86_64-linux-gnu", "libz.a", false), {{"compat.base", "1.0.0"}});
    const auto musl = with_dependencies(leg("x86_64-linux-musl", "libz.a", false),
                                        {{"compat.base", "1.0.0"}, {"compat.helper", "2.0.0"}});
    const std::string table =
        "[target.'cfg(all(arch = \"x86_64\", os = \"linux\", env = \"musl\"))'.dependencies]\n"
        "compat.helper = \"2.0.0\"\n";
    for (auto const& legs : {std::vector{gnu, musl}, std::vector{musl, gnu}}) {
        const auto text = emit(doc(legs));
        expect(text.contains("[dependencies]\ncompat.base = \"1.0.0\"\n\n")) << text;
        expect(text.contains(table)) << text;
        expect(text.find(".dependencies]") == text.rfind(".dependencies]")) << text;
        expect(text.contains("dependencies  = [\"compat.base@1.0.0\"]")) << text;
        const auto at = text.find("[distribution.legs.\"x86_64-linux-musl\"]");
        expect(fatal(at != std::string::npos)) << text;
        expect(text.substr(at).contains("dependencies = [\"compat.helper@2.0.0\"]")) << text;
        auto m = mcpp::manifest::parse_string(text);
        expect(fatal(m.has_value())) << text;
        auto const* leg_ = m->distribution.leg("x86_64-linux-musl");
        expect(fatal(leg_ != nullptr));
        expect(leg_->dependencies == std::vector<std::string>{"compat.helper@2.0.0"});
        expect(m->distribution.dependencies == std::vector<std::string>{"compat.base@1.0.0"});
    }
    // Two packs of one leg each are one pack of both, whatever they are named in.
    const auto one = emit(doc({gnu, musl}));
    const auto a = emit(doc({gnu})), b = emit(doc({musl}));
    expect(merged({{"gnu", a}, {"musl", b}}) == one) << merged({{"gnu", a}, {"musl", b}}) << "---\n" << one;
    expect(merged({{"musl", b}, {"gnu", a}}) == one);
}};

// Another requirement of one name in another leg is stated for each.
UTest another_requirement_in_another_leg{"PackMerge/AnotherRequirementIsStatedForEachTarget", [] {
    const auto gnu = with_dependencies(leg("x86_64-linux-gnu", "libz.a", false), {{"compat.base", "1.0.0"}});
    const auto musl = with_dependencies(leg("x86_64-linux-musl", "libz.a", false), {{"compat.base", "2.0.0"}});
    const auto text = emit(doc({gnu, musl}));
    expect(!text.contains("\n[dependencies]\n")) << text;
    expect(text.contains("env = \"gnu\"))'.dependencies]\ncompat.base = \"1.0.0\"\n")) << text;
    expect(text.contains("env = \"musl\"))'.dependencies]\ncompat.base = \"2.0.0\"\n")) << text;
    expect(text.contains("dependencies  = []")) << text;
    expect(merged({{"gnu", emit(doc({gnu}))}, {"musl", emit(doc({musl}))}}) == text);
}};

// Two C++ libraries for one triple: each leg searches its own shared library, and no
// condition on a layer selects a dependency, so their target has one table.
UTest two_cxx_libraries{"PackMerge/TwoCxxLibrariesSearchTheirOwnDirectories", [] {
    std::vector<PackageLeg> legs;
    for (auto const& [dir, abi] : {std::pair{"libstdcxx", "libstdc++"}, {"libcxx", "libc++"}}) {
        auto a = leg("x86_64-linux-gnu", "libz.a", false);
        auto b = leg("x86_64-linux-gnu", "libz.so", true, true);
        for (auto* l : {&a, &b}) {
            l->dir = std::string("x86_64-linux-gnu/") + dir;
            l->cxxAbi = abi;
        }
        legs.push_back(with_dependencies(a, {{"compat.base", "1.0.0"}}));
        legs.push_back(with_dependencies(b, {{"compat.base", "1.0.0"}}));
    }
    const auto text = emit(doc(legs));
    for (std::string dir : {"libstdcxx", "libcxx"})
        expect(text.contains("runtime_search_dirs = [\"lib/x86_64-linux-gnu/" + dir + "/shared\"]")) << text;
    // The list of every target keeps both, for an mcpp that reads no other.
    expect(text.contains("[runtime]\nruntime_search_dirs = [\"lib/x86_64-linux-gnu/libstdcxx/shared\", "
                         "\"lib/x86_64-linux-gnu/libcxx/shared\"]")) << text;
    expect(text.contains("[dependencies]\ncompat.base = \"1.0.0\"\n")) << text;
    expect(!text.contains(".dependencies]")) << text;
}};

UTest the_packages_themselves{"PackMerge/LibraryPackagesShareWhatEveryLegShares", [] {
    const auto t = mcpplibs::mtest::temp_dir();
    const auto a = library_package(t / "a" / "zlib-1.4", "x86_64-linux-gnu",
                                   doc({leg("x86_64-linux-gnu", "libz.a", false)}));
    const auto b = library_package(t / "b" / "zlib-1.4", "x86_64-openkal",
                                   doc({leg("x86_64-openkal", "libz.a", false)}));
    const auto merge = [&](std::vector<fs::path> inputs, const fs::path& out) {
        dist::MergeRequest req;
        req.inputs = std::move(inputs);
        req.format = "dir";
        req.output = out;
        auto r = dist::merge(req);
        if (auto&& failed = expect(fatal(bool(r))); !failed) failed << r.error();
        return *r;
    };
    const auto one = merge({a, b}, t / "one" / "zlib-1.4");
    const auto two = merge({b, a}, t / "two" / "zlib-1.4");
    for (std::string_view file : {"mcpp.toml", "mcpp-package.json"})
        expect(slurp(one / file) == slurp(two / file)) << file << "\n" << slurp(one / file) << slurp(two / file);
    auto pkg = dist::read(one);
    expect(fatal(bool(pkg)));
    for (auto const& f : pkg->files)
        expect(f.leg.empty() == !f.path.starts_with("lib/")) << f.path << " " << f.leg;
    // Both the system's library and the images serve this system.
    expect(std::ranges::contains(pkg->runsOnSelf, "linux-x86_64"));
    expect(std::ranges::contains(pkg->runsOnWith["okrun"], "linux-x86_64"));

    write(b / "include" / "z.h", "int y;\n");
    auto changed = dist::read(b);
    expect(fatal(bool(changed)));
    expect(fatal(bool(dist::describe(b, *changed, {}))));
    dist::MergeRequest req;
    req.inputs = {a, b};
    req.output = t / "refused";
    auto r = dist::merge(req);
    expect(fatal(!r));
    expect(r.error().find("two different interfaces: 'include/z.h'") != std::string::npos) << r.error();
}};

UTest a_library_package_says_what_its_source_says{"PackMerge/ALibraryPackageSaysWhatItsSourceSays", [] {
    PackageDoc d;
    d.name = "kit";
    d.version = "1.0";
    expect(!emit(d).contains("description"));
    d.about = {"A \"kit\".", "MIT", "https://example.org/kit"};
    const auto text = emit(d);
    expect(text.contains("description = \"A \\\"kit\\\".\"\nlicense   = \"MIT\"\nrepo      = \"https://example.org/kit\"\n\n[build]")) << text;
}};
