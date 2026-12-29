
import std;
import mcpplibs.mtest;
import mcpp.build.source_digest;

using namespace mcpplibs::mtest;

// THE CONTENT DIGEST OF A SOURCE TREE, RE-READ ONLY WHERE A STAT MOVED
// (mcpp#797, R6). A build program depends on every source of the packages in
// its graph, an included header among them.

namespace {
struct Tree {
    std::filesystem::path root, cache;
    Tree() : root(std::filesystem::temp_directory_path()
                  / std::format("mcpp-digest-{}", std::random_device{}())) {
        std::filesystem::create_directories(root / "src");
        cache = root.string() + ".tsv";
    }
    ~Tree() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
        std::filesystem::remove(cache, ec);
    }
    void write(std::string_view rel, std::string_view text) {
        std::filesystem::create_directories((root / rel).parent_path());
        std::ofstream(root / rel, std::ios::binary | std::ios::trunc) << text;
    }
    std::string digest() { return mcpp::build::source_tree_digest(root, cache).content; }
};
}  // namespace

UTest an_edited_header_changes_it{"SourceDigest/AnEditedHeaderChangesIt", [] {
    Tree t;
    t.write("src/lib.cppm", "module;\n#include \"v.h\"\nexport module lib;\n");
    t.write("src/v.h", "#define V 1\n");
    const auto a = t.digest();
    expect(eq(t.digest(), a)) << "a tree that did not change keeps its digest";
    t.write("src/v.h", "#define V 2\n");
    expect(ne(t.digest(), a));
}};

UTest a_touch_without_an_edit_keeps_it{"SourceDigest/ATouchWithoutAnEditKeepsIt", [] {
    Tree t;
    t.write("src/v.h", "#define V 1\n");
    const auto a = t.digest();
    std::filesystem::last_write_time(t.root / "src/v.h",
        std::filesystem::last_write_time(t.root / "src/v.h") + std::chrono::seconds(5));
    expect(eq(t.digest(), a));
}};

UTest build_output_and_nested_packages_are_not_part_of_it{"SourceDigest/BuildOutputAndNestedPackagesAreNotPartOfIt", [] {
    Tree t;
    t.write("src/v.h", "#define V 1\n");
    const auto a = t.digest();
    t.write("target/obj/x.o", "binary");
    t.write(".git/HEAD", "ref");
    t.write("member/mcpp.toml", "[package]\n");
    t.write("member/src/m.cppm", "export module m;\n");
    t.write(".mcpp/stamp", "x");
    t.write("compile_commands.json", "[]");
    expect(eq(t.digest(), a)) << "build output, .git, .mcpp, the compile database and a nested package";
}};

// A CONTENT, NOT A TIME (mcpp#974): the tool store and the dependency cache key
// a `path` package by this digest, so an edit and its reversal return to the
// first key, and a copy of the same sources elsewhere -- another checkout, a
// later CI run -- has it as well.
UTest an_edit_and_its_reversal_return_to_the_first_digest{"SourceDigest/AnEditAndItsReversalReturnToTheFirstDigest", [] {
    Tree t;
    t.write("src/gen.cpp", "int main() { return 41; }\n");
    const auto before = t.digest();
    t.write("src/gen.cpp", "int main() { return 42; } // edited\n");
    expect(ne(t.digest(), before));
    t.write("src/gen.cpp", "int main() { return 41; }\n");
    expect(eq(t.digest(), before));
    Tree copy;
    copy.write("src/gen.cpp", "int main() { return 41; }\n");
    expect(eq(copy.digest(), before)) << "the same sources in another directory";
}};

UTest an_added_or_removed_file_changes_it{"SourceDigest/AnAddedOrRemovedFileChangesIt", [] {
    Tree t;
    t.write("src/a.cppm", "export module a;\n");
    const auto a = t.digest();
    t.write("src/b.cppm", "export module b;\n");
    const auto b = t.digest();
    expect(ne(b, a));
    std::filesystem::remove(t.root / "src/b.cppm");
    expect(eq(t.digest(), a));
}};

// WHAT THE MANIFEST NAMES IS THE PACKAGE'S, WHEREVER IT LIES (mcpp#1169): a source outside the package's directory, one
// in a directory that is another package's, and a directory of headers beside it.
UTest what_the_manifest_names_beyond_the_tree_is_part_of_it{"SourceDigest/WhatTheManifestNamesBeyondTheTreeIsPartOfIt", [] {
    Tree t;
    const auto package = t.root / "tools/gen";
    const auto cache = t.root / "rows.tsv";
    t.write("tools/gen/main.cpp", "int main() {}\n");
    t.write("tools/gen/inner/mcpp.toml", "[package]\n");
    t.write("tools/gen/inner/part.cpp", "int part() { return 1; }\n");
    t.write("shared/value.cpp", "int value() { return 1; }\n");
    t.write("include/value.h", "#define V 1\n");
    const std::vector<std::filesystem::path> named{package / "main.cpp", package / "inner/part.cpp",
                                                   package / "../../shared/value.cpp", package / "../../include"};
    const auto digest = [&] { return mcpp::build::source_tree_digest(package, cache, named).content; };
    const auto alone = mcpp::build::source_tree_digest(package, cache).content;
    const auto a = digest();
    expect(ne(a, alone));
    expect(eq(digest(), a)) << "nothing changed";
    // A name inside the tree is the tree's file, read once.
    expect(eq(mcpp::build::source_tree_digest(package, cache, std::array{package / "main.cpp", package}).content, alone));
    for (const auto& [file, text, first] : std::vector<std::array<std::string_view, 3>>{
             {"shared/value.cpp", "int value() { return 2; }\n", "int value() { return 1; }\n"},
             {"tools/gen/inner/part.cpp", "int part() { return 2; }\n", "int part() { return 1; }\n"},
             {"include/value.h", "#define V 2\n", "#define V 1\n"}}) {
        t.write(file, text);
        expect(ne(digest(), a)) << file;
        t.write(file, first);
        expect(eq(digest(), a)) << file << " is as it was";
    }
    t.write("include/more.h", "");
    expect(ne(digest(), a)) << "a header added to the directory";
}};

// A LINK TO A DIRECTORY BELOW A DIRECTORY OF HEADERS is followed, as a compiler follows it (mcpp#1174); one elsewhere in
// the package is not: it may lead to anything.
UTest a_link_below_a_directory_of_headers_is_followed{"SourceDigest/ALinkBelowADirectoryOfHeadersIsFollowed", [] {
    Tree t;
    const auto package = t.root / "tools/gen", cache = t.root / "rows.tsv";
    t.write("tools/gen/main.cpp", "int main() {}\n");
    t.write("tools/gen/inc/own.h", "#define OWN 1\n");
    t.write("shared/value.h", "#define V 1\n");
    t.write("wide/data.h", "#define D 1\n");
    std::error_code ec;
    std::filesystem::create_directory_symlink("../../../shared", package / "inc/shared", ec);
    if (ec) skip("this account makes no links");
    std::filesystem::create_directory_symlink("../../wide", package / "wide", ec);
    std::filesystem::create_directory_symlink("../../shared", package / "headers", ec);   // the directory itself a link
    std::filesystem::create_directory_symlink(".", t.root / "shared/back", ec);           // to what the walk is in
    const std::vector<std::filesystem::path> named{package / "inc", package / "headers"};
    const auto digest = [&] { return mcpp::build::source_tree_digest(package, cache, named).content; };
    const auto a = digest();
    expect(eq(digest(), a)) << "nothing changed";
    t.write("wide/data.h", "#define D 2\n");
    expect(eq(digest(), a)) << "a link no manifest names was followed";
    t.write("shared/value.h", "#define V 2\n");
    expect(ne(digest(), a)) << "a header behind the link";
    t.write("shared/value.h", "#define V 1\n");
    expect(eq(digest(), a)) << "as it was";
}};

// THE SHAPE: every file by name, and by content each that is no C or C++ source or header (mcpp#1174).
UTest the_shape_leaves_out_what_a_compile_states{"SourceDigest/TheShapeLeavesOutWhatACompileStates", [] {
    Tree t;
    const auto shape = [&] { return mcpp::build::source_tree_digest(t.root, t.cache).shape; };
    t.write("mcpp.toml", "[package]\n");
    t.write("src/a.cppm", "export module a;\n");
    t.write("src/v.h", "#define V 1\n");
    t.write("src/table.inc", "1, 2\n");
    const auto first = shape();
    t.write("src/a.cppm", "export module a; // edited\n");
    t.write("src/v.h", "#define V 2\n");
    expect(eq(shape(), first)) << "the content of a source and of a header";
    t.write("src/w.h", "");
    expect(ne(shape(), first)) << "a header added: an include may find it first";
    std::filesystem::remove(t.root / "src/w.h");
    expect(eq(shape(), first));
    for (const std::string_view file : {"src/table.inc", "mcpp.toml"}) {
        std::string was;
        { std::ifstream in(t.root / file, std::ios::binary); was.assign(std::istreambuf_iterator<char>(in), {}); }
        t.write(file, was + "# edited\n");
        expect(ne(shape(), first)) << file << " may be read by any step";
        t.write(file, was);
    }
}};
