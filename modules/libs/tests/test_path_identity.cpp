import std;
import mcpplibs.mtest;
import mcpp.libs.path_identity;

using namespace mcpplibs::mtest;

// SUBSYSTEM-LEVEL: the uses of a path (SPEC-020). An address keeps its spelling; whether two
// paths are one object, or one lies within a directory, is answered without opening any
// ancestor by another spelling; links are followed only where a use asks for it.

namespace pi = mcpp::libs::path_identity;
namespace fs = std::filesystem;

namespace {

int g_undecided = 0;
void count_undecided(std::string_view) { ++g_undecided; }

// A directory of the case, removed when the case ends; empty when this host gives no
// privilege to make a directory link, which the cases below need.
struct Tree {
    fs::path base = fs::temp_directory_path() / std::format("mcpp-path-identity-{:08x}", std::random_device{}());
    bool links = true;
    Tree() {
        fs::create_directories(base / "real" / "x");
        std::error_code ec;
        fs::create_directory_symlink(base / "real", base / "link", ec);
        links = !ec;
    }
    ~Tree() { std::error_code ec; fs::remove_all(base, ec); }
};

}  // namespace

UTest the_given_spelling_keeps_a_link{"PathIdentity/TheGivenSpellingKeepsALink", [] {
    Tree t;
    if (!t.links) skip("no privilege for a directory link here");
    const auto viaLink = t.base / "link" / "." / "x";
    expect(eq(pi::given(viaLink), (t.base / "link" / "x").lexically_normal()));
    // A directory's address carries no trailing separator.
    expect(eq(pi::given(t.base / "real" / "."), (t.base / "real").lexically_normal()));
    expect(eq(pi::key(t.base / "real" / ""), pi::key(t.base / "real")));
    expect(eq(pi::given(t.base / "real" / "x" / ".."), (t.base / "real").lexically_normal()));
    expect(eq(pi::key(viaLink), pi::given(viaLink).generic_string()));
    expect(ne(pi::key(viaLink), pi::key(t.base / "real" / "x")));
}};

UTest a_link_along_the_path_is_followed{"PathIdentity/ALinkAlongThePathIsFollowed", [] {
    Tree t;
    if (!t.links) skip("no privilege for a directory link here");
    expect(eq(pi::resolved(t.base / "link" / "x"), pi::resolved(t.base / "real" / "x")));
    // A relative target is joined to the link's directory.
    std::error_code ec;
    fs::create_directory_symlink(fs::path("real") / "x", t.base / "rel", ec);
    expect(fatal(!ec));
    expect(eq(pi::resolved(t.base / "rel"), pi::resolved(t.base / "real" / "x")));
    // A part that does not exist is appended as spelled.
    expect(eq(pi::resolved(t.base / "link" / "new" / "deeper"),
              pi::resolved(t.base / "real") / "new" / "deeper"));
}};

UTest a_loop_of_links_answers_the_address{"PathIdentity/ALoopOfLinksAnswersTheAddress", [] {
    Tree t;
    if (!t.links) skip("no privilege for a directory link here");
    std::error_code ec;
    fs::create_directory_symlink(t.base / "b", t.base / "a", ec);
    fs::create_directory_symlink(t.base / "a", t.base / "b", ec);
    expect(fatal(!ec));
    expect(eq(pi::resolved(t.base / "a" / "y"), pi::given(t.base / "a" / "y")));
}};

UTest one_object_by_two_spellings{"PathIdentity/OneObjectByTwoSpellings", [] {
    Tree t;
    if (!t.links) skip("no privilege for a directory link here");
    pi::on_undecided(count_undecided);
    g_undecided = 0;
    expect(pi::same(t.base / "link" / "x", t.base / "real" / "x"));
    expect(!pi::same(t.base / "link" / "x", t.base / "real"));
    // A path that does not exist yet is compared beneath the deepest part that does.
    expect(pi::same(t.base / "link" / "new", t.base / "real" / "new"));
    expect(!pi::same(t.base / "link" / "new", t.base / "real" / "other"));
    expect(eq(g_undecided, 0));
}};

UTest a_path_within_a_directory{"PathIdentity/APathWithinADirectory", [] {
    Tree t;
    if (!t.links) skip("no privilege for a directory link here");
    pi::on_undecided(count_undecided);
    g_undecided = 0;
    // By the spellings, by the links followed, and for the directory itself.
    expect(eq(pi::beneath(t.base / "real" / "x", t.base / "real"), std::optional<fs::path>{"x"}));
    expect(eq(pi::beneath(t.base / "link" / "x", t.base / "real"), std::optional<fs::path>{"x"}));
    expect(eq(pi::beneath(t.base / "real", t.base / "link"), std::optional<fs::path>{"."}));
    expect(pi::within(t.base / "link" / "x" / "new", t.base / "real"));
    expect(!pi::within(t.base / "real", t.base / "real" / "x"));
    // A link inside the directory that leads out of it does not lie within it.
    fs::create_directories(t.base / "outside");
    std::error_code ec;
    fs::create_directory_symlink(t.base / "outside", t.base / "real" / "x" / "escape", ec);
    expect(fatal(!ec));
    expect(!pi::within(t.base / "real" / "x" / "escape", t.base / "real"));
    // Nothing lies within a directory that does not exist.
    expect(!pi::within(t.base / "real", t.base / "absent"));
    expect(eq(g_undecided, 0));
}};

UTest a_physical_spelling_is_for_a_diagnostic{"PathIdentity/APhysicalSpellingIsForADiagnostic", [] {
    Tree t;
    if (!t.links) skip("no privilege for a directory link here");
    expect(eq(pi::describe(t.base / "link" / "x"), pi::describe(t.base / "real" / "x")));
    expect(eq(pi::describe(t.base / "absent"), pi::key(t.base / "absent")));
}};

UTest a_path_outside_is_decided_without_a_report{"PathIdentity/APathOutsideIsDecidedWithoutAReport", [] {
    // No link is needed, so this holds on every host: a path outside a directory is answered
    // without a report, on one volume and across two (the working directory and the temporary
    // one are on different drives on a Windows runner). No volume's root is asked for its
    // identity, which a root does not give by its name on Windows.
    const auto base = fs::temp_directory_path() / std::format("mcpp-path-outside-{:08x}", std::random_device{}());
    fs::create_directories(base / "a" / "deep");
    fs::create_directories(base / "b");
    pi::on_undecided(count_undecided);
    g_undecided = 0;
    expect(!pi::within(base / "a" / "deep", base / "b"));
    expect(!pi::within(fs::current_path(), base / "b"));
    expect(!pi::within(base / "a", fs::current_path() / "no-such-directory"));
    expect(eq(g_undecided, 0));
    std::error_code ec;
    fs::remove_all(base, ec);
}};

UTest a_document_path_is_the_way_from_the_directory_it_lives_in{"PathIdentity/ADocumentPathIsTheWayFromTheDirectoryItLivesIn", [] {
    // By names alone: the paths need not exist and no link is followed.
    const fs::path root = fs::path("/") / "w";
    const auto doc = [&](const char* target, const char* base) {
        return pi::document(root / target, root / base);
    };
    expect(eq(doc("a/b/p.patch", "a").value_or("-"), std::string("b/p.patch")));            // below
    expect(eq(doc("a/p.patch", "a/b").value_or("-"), std::string("../p.patch")));           // one up
    expect(eq(doc("p.patch", "a/b/c").value_or("-"), std::string("../../../p.patch")));     // several up
    expect(eq(doc("x/p.patch", "a/b").value_or("-"), std::string("../../x/p.patch")));      // across
    expect(eq(doc("a", "a").value_or("-"), std::string(".")));                              // the directory itself
    // The spellings are addresses first: `.`, `..` and a trailing separator do not change the way.
    expect(eq(pi::document(root / "a" / "." / "b" / ".." / "p.patch", root / "a" / "").value_or("-"),
              std::string("p.patch")));
    // The separator is `/` on every host.
    expect(pi::document(root / "a" / "b" / "p", root).value_or("").find('\\') == std::string::npos);
    // A link is a name like any other: the way is not the link's target.
    Tree t;
    if (t.links)
        expect(eq(pi::document(t.base / "link" / "x", t.base).value_or("-"), std::string("link/x")));
}};

UTest no_way_by_names_is_no_document_path{"PathIdentity/NoWayByNamesIsNoDocumentPath", [] {
    // Two volumes have no common ancestor to go up to; a host with one root has no such pair.
    const fs::path c = "C:\\a\\p.patch";
    if (!c.has_root_name()) skip("this host has one root; two volumes are held on Windows");
    expect(!pi::document(c, fs::path("D:\\b")).has_value());
    expect(eq(pi::document(c, fs::path("C:\\b")).value_or("-"), std::string("../a/p.patch")));
}};

// SPEC-020 §2.5, mcpp#1120: the root a name begins with, by the host's rules. A root is its own
// parent, which is where a walk upward ends; a relative name has no root.
UTest a_root_is_the_hosts_and_its_own_parent{"PathIdentity/ARootIsTheHostsAndItsOwnParent", [] {
    expect(pi::root(fs::path("a/b")).empty());
    const fs::path abs = fs::temp_directory_path() / "a" / "b";
    const auto r = pi::root(abs);
    expect(!r.empty());
    expect(r.parent_path() == r) << r.generic_string() << " is not its own parent";
    expect(abs.generic_string().starts_with(r.generic_string()));
    const fs::path drive = "C:\\a\\b";
    if (!drive.has_root_name()) return;   // a host with one root: the volume's case is Windows'
    expect(eq(pi::root(drive).generic_string(), std::string("C:/")));
    expect(eq(pi::root(fs::path("C:/a")).generic_string(), std::string("C:/")));
}};

// The answers of the standard library's `relative`, of which each asks the links of both paths again.
UTest the_way_between_many_paths_is_the_librarys{"PathIdentity/TheWayBetweenManyPathsIsTheLibrarys", [] {
    Tree t;
    fs::create_directories(t.base / "real-too");
    pi::Relatives ways;
    const std::vector<fs::path> dirs{t.base, t.base / "real", t.base / "link", t.base / "real-too", t.base / "none"};
    const std::vector<fs::path> paths{t.base / "real" / "x", t.base / "real", t.base / "real" / "x" / "new" / "a.cpp",
                                      t.base / "real-too" / "a.cpp", t.base / "link" / "x", t.base / "none" / "b"};
    for (auto const& dir : dirs)
        for (auto const& p : paths) {
            const auto way = fs::relative(p, dir);
            expect(eq(ways.relative(p, dir), way)) << p << " from " << dir;
            const auto beneath = ways.beneath(p, dir);
            expect(eq(beneath.has_value(), *way.begin() != "..")) << p << " beneath " << dir;
            if (beneath) expect(eq(*beneath, way));
        }
}};
