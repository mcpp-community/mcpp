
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
    std::string digest() { return mcpp::build::source_tree_digest(root, cache); }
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
    const auto digest = [&] { return mcpp::build::source_tree_digest(package, cache, named); };
    const auto alone = mcpp::build::source_tree_digest(package, cache);
    const auto a = digest();
    expect(ne(a, alone));
    expect(eq(digest(), a)) << "nothing changed";
    // A name inside the tree is the tree's file, read once.
    expect(eq(mcpp::build::source_tree_digest(package, cache, std::array{package / "main.cpp", package}), alone));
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
