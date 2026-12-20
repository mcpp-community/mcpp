// An assignable macro is one value per program (design 2026-12-08, mcpp#1066).
// The library declares it; an edge writes a value; equality is the only merge.
// The resolved word is one `-D` on the library's own compile. An interface macro
// whose word is not its default is also on the consumer's compile.
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

bool failed(const e2e::outcome& r) { return r.started && r.status != 0; }

const s::options cdb{.env = {{"MCPP_COMPILE_COMMANDS", "compile_commands.json"}}};

// The condition matches on every host, so the registry key is exercised wherever
// the case passes. The patched default is the declared one: the rendered word
// stays `16U`, and an interface macro at its default is not published.
std::string buf_manifest(std::string_view scope) {
    return std::format(R"([package]
name    = "buf"
version = "0.1.0"

[defines.BUF]
type    = "integer"
default = 16
suffix  = "U"
min     = 1
max     = 256
scope   = "{0}"

[target.'cfg(any(os = "linux", os = "macos", os = "windows"))'.defines.BUF]
default = 16

[targets.buf]
kind = "lib"
)", scope);
}

void write_buf(const fs::path& dir, std::string_view scope) {
    s::project buf{dir, {{"src/buf.cppm",
                          "export module buf;\nexport int buf_value() { return BUF; }\n"}}};
    buf.write("mcpp.toml", buf_manifest(scope));
}

bool has_word(const std::vector<std::string>& words, std::string_view needle) {
    return std::ranges::any_of(words, [&](const std::string& w) {
        return w.find(needle) != std::string::npos;
    });
}

std::vector<std::string> command_of(const s::project& p, std::string_view suffix) {
    auto words = s::cdb_arguments(p.at("compile_commands.json"), suffix);
    expect(fatal(words.has_value())) << "no compile command ends with " << suffix;
    return words.value_or(std::vector<std::string>{});
}

e2e::outcome run_built(const s::project& p) {
    const auto bin = p.artifact(s::exe("app"));
    expect(fatal(bin.has_value())) << "no app binary";
    return s::run(*bin);
}

std::string app_manifest(std::string_view edges) {
    return std::format(R"([package]
name    = "app"
version = "0.1.0"

[dependencies]
{}
[targets.app]
kind = "bin"
main = "src/main.cpp"
)", edges);
}

E2E assignable{"assignable", s::home_fixture, [] {
    "default word stays on the library"_test = [] {
        // Nobody writes the macro. The library is compiled with its default,
        // suffix included; the consumer's command does not carry it.
        const auto tmp = s::case_dir();
        write_buf(tmp / "buf", "interface");
        s::project app{tmp / "app", {{"mcpp.toml", app_manifest("buf = { path = \"../buf\" }\n")},
                                     {"src/main.cpp", R"(import buf;
#ifdef BUF
#error "an interface macro at its default reached the consumer"
#endif
int main() { return buf_value() == 16 ? 0 : 1; }
)"}}};
        expect(fatal(e2e::succeeded(app.mcpp({"build"}, cdb)))) << "default build failed";
        expect(has_word(command_of(app, "buf.cppm"), "BUF=16U")) << "the library was not compiled with BUF=16U";
        expect(!has_word(command_of(app, "main.cpp"), "BUF=")) << "the default was published to the consumer";
        expect(e2e::succeeded(run_built(app))) << "the library did not observe its default";
        auto why = app.mcpp({"why", "defines"});
        expect(fatal(e2e::succeeded(why))) << s::text(why);
        expect(e2e::contains(s::text(why), "mcpplibs.buf BUF = 16U  (default)")) << s::text(why);
    };

    "one edge assigns the word"_test = [] {
        // The root writes an integer other than the default. The library and
        // the consumer are compiled with the same word, and the program
        // returns it: a macro does not cross a module boundary, so the
        // library exports the value.
        const auto tmp = s::case_dir();
        write_buf(tmp / "buf", "interface");
        s::project app{tmp / "app",
                       {{"mcpp.toml", app_manifest("buf = { path = \"../buf\", defines = { BUF = 64 } }\n")},
                        {"src/main.cpp", R"(import std;
import buf;
#ifndef BUF
#error "the assigned word did not reach the consumer"
#endif
int main() {
    std::println("{} {}", BUF, buf_value());
    return 0;
}
)"}}};
        expect(fatal(e2e::succeeded(app.mcpp({"build"}, cdb)))) << "assigned build failed";
        expect(has_word(command_of(app, "buf.cppm"), "BUF=64U")) << "the library was not compiled with BUF=64U";
        expect(has_word(command_of(app, "main.cpp"), "BUF=64U")) << "the consumer was not compiled with BUF=64U";
        auto ran = run_built(app);
        expect(fatal(e2e::succeeded(ran))) << s::text(ran);
        expect(eq(s::last_line(ran.out), "64 64")) << ran.out;
    };

    "a private macro stays on the library"_test = [] {
        const auto tmp = s::case_dir();
        write_buf(tmp / "buf", "private");
        s::project app{tmp / "app",
                       {{"mcpp.toml", app_manifest("buf = { path = \"../buf\", defines = { BUF = 64 } }\n")},
                        {"src/main.cpp", R"(import buf;
#ifdef BUF
#error "a private macro reached the consumer"
#endif
int main() { return buf_value() == 64 ? 0 : 1; }
)"}}};
        expect(fatal(e2e::succeeded(app.mcpp({"build"}, cdb)))) << "private build failed";
        expect(has_word(command_of(app, "buf.cppm"), "BUF=64U")) << "the library was not compiled with BUF=64U";
        expect(!has_word(command_of(app, "main.cpp"), "BUF=")) << "a private macro was published";
        expect(e2e::succeeded(run_built(app))) << "the library did not observe the private assignment";
    };

    "an enum and a string value reach the compile line"_test = [] {
        // A string and an enum value are rendered as their text, and the enum
        // accepts a declared value only. The library and the consumer are
        // compiled with both words, and the program prints them.
        const auto tmp = s::case_dir();
        s::project buf{tmp / "buf", {{"src/buf.cppm",
                         "export module buf;\nexport int mode() { return MODE; }\n"
                         "export int limit() { return LIMIT; }\n"}}};
        buf.write("mcpp.toml", R"([package]
name    = "buf"
version = "0.1.0"

[defines.MODE]
type    = "enum"
default = "1"
values  = ["1", "2", "4"]

[defines.LIMIT]
type    = "string"
default = "1000"

[targets.buf]
kind = "lib"
)");
        s::project app{tmp / "app",
                       {{"mcpp.toml", app_manifest(
                             "buf = { path = \"../buf\", defines = { MODE = \"2\", LIMIT = \"4096\" } }\n")},
                        {"src/main.cpp", R"(import std;
import buf;
int main() {
    std::println("{} {} {} {}", MODE, LIMIT, mode(), limit());
    return 0;
}
)"}}};
        auto built = app.mcpp({"build"}, cdb);
        expect(fatal(e2e::succeeded(built))) << s::text(built);
        expect(has_word(command_of(app, "buf.cppm"), "MODE=2")) << "the library was not compiled with MODE=2";
        expect(has_word(command_of(app, "buf.cppm"), "LIMIT=4096")) << "the library was not compiled with LIMIT=4096";
        expect(has_word(command_of(app, "main.cpp"), "MODE=2")) << "the enum value was not published to the consumer";
        expect(has_word(command_of(app, "main.cpp"), "LIMIT=4096")) << "the string value was not published to the consumer";
        auto ran = run_built(app);
        expect(fatal(e2e::succeeded(ran))) << s::text(ran);
        expect(eq(s::last_line(ran.out), "2 4096 2 4096")) << ran.out;

        app.write("mcpp.toml", app_manifest(
                     "buf = { path = \"../buf\", defines = { MODE = \"3\" } }\n"));
        e2e::expect_diagnostic("\\[define-value\\]");
        auto value = app.mcpp({"build"});
        expect(fatal(failed(value))) << s::text(value);
        expect(e2e::contains(s::text(value),
                             "[define-value] app writes MODE = \"3\" for mcpplibs.buf, and it is not one of the declared values"))
            << s::text(value);
    };

    "defines on a build-dependency edge take no part and are said"_test[s::elf] = [] {
        // A library a build program imports is compiled with its declared
        // defaults: the edge of a build table takes no part in the merge. The
        // table is checked as any edge's is, and the build says it has no effect.
        const auto tmp = s::case_dir();
        write_buf(tmp / "buf", "interface");
        const auto manifest = [](std::string_view defines) {
            return std::format(R"([package]
name    = "app"
version = "0.1.0"

[build-dependencies]
buf = {{ path = "../buf", defines = {{ {} }} }}

[targets.app]
kind = "bin"
main = "src/main.cpp"
)", defines);
        };
        s::project app{tmp / "app",
                       {{"mcpp.toml", manifest("BUF = 64")},
                        {"src/main.cpp", "#include <cstdio>\nint main() { std::printf(\"V=%d\\n\", V); }\n"},
                        {"build.mcpp", R"cpp(import std;
import mcpp;
import buf;
int main() {
    mcpp::cxxflag(std::format("-DV={}", buf_value()).c_str());
    return 0;
}
)cpp"}}};
        e2e::expect_diagnostic("takes no part in the merge");
        auto built = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(built))) << s::text(built);
        expect(e2e::contains(s::text(built),
                             "app writes defines for mcpplibs.buf on an edge of a build table, "
                             "and that edge takes no part")) << s::text(built);
        auto ran = run_built(app);
        expect(fatal(e2e::succeeded(ran))) << s::text(ran);
        expect(eq(s::last_line(ran.out), "V=16")) << ran.out;

        app.write("mcpp.toml", manifest("NOPE = 1"));
        e2e::expect_diagnostic("\\[define-unknown\\]");
        auto unknown = app.mcpp({"build"});
        expect(fatal(failed(unknown))) << s::text(unknown);
        expect(e2e::contains(s::text(unknown), "[define-unknown] app writes NOPE for mcpplibs.buf"))
            << s::text(unknown);
    };

    "two requests without a decision are refused"_test = [] {
        // Two packages between the root and the library ask for different
        // values. Neither is a decision. The refusal names both.
        const auto tmp = s::case_dir();
        write_buf(tmp / "buf", "interface");
        struct Mid { const char* name; int value; };
        for (auto mid : {Mid{"left", 32}, Mid{"right", 64}}) {
            const auto name = mid.name;
            const auto value = mid.value;
            s::project lib{tmp / name, {{"src/mid.cppm", std::format(
                                            "export module {};\nexport int {}_v() {{ return 1; }}\n", name, name)}}};
            lib.write("mcpp.toml", std::format(R"([package]
name    = "{0}"
version = "0.1.0"

[dependencies]
buf = {{ path = "../buf", defines = {{ BUF = {1} }} }}

[targets.{0}]
kind = "lib"
)", name, value));
        }
        s::project app{tmp / "app", {{"mcpp.toml", app_manifest(
                                          "left  = { path = \"../left\" }\nright = { path = \"../right\" }\n")},
                                     {"src/main.cpp", "int main() { return 0; }\n"}}};
        e2e::expect_diagnostic("\\[define-conflict\\]");
        auto built = app.mcpp({"build"});
        expect(fatal(failed(built))) << s::text(built);
        const auto text = s::text(built);
        const bool left_first = text.contains(
            "[define-conflict] BUF is requested as 32 by mcpplibs.left and 64 by mcpplibs.right, and the root did not decide");
        const bool right_first = text.contains(
            "[define-conflict] BUF is requested as 64 by mcpplibs.right and 32 by mcpplibs.left, and the root did not decide");
        expect(left_first || right_first) << text;
    };

    "the root decision wins over a request"_test = [] {
        const auto tmp = s::case_dir();
        write_buf(tmp / "buf", "interface");
        s::project{tmp / "mid", {{"mcpp.toml", R"([package]
name    = "mid"
version = "0.1.0"

[dependencies]
buf = { path = "../buf", defines = { BUF = 64 } }

[targets.mid]
kind = "lib"
)"},
                                 {"src/mid.cppm", "export module mid;\nexport int mid_v() { return 1; }\n"}}};
        s::project app{tmp / "app",
                       {{"mcpp.toml", app_manifest(
                             "buf = { path = \"../buf\", defines = { BUF = 32 } }\nmid = { path = \"../mid\" }\n")},
                        {"src/main.cpp", R"(import std;
import buf;
int main() {
    std::println("{}", buf_value());
    return 0;
}
)"}}};
        auto built = app.mcpp({"build"}, cdb);
        expect(fatal(e2e::succeeded(built))) << s::text(built);
        expect(e2e::contains(s::text(built), "mcpplibs.mid requests BUF = 64, and app decides 32"))
            << s::text(built);
        expect(has_word(command_of(app, "buf.cppm"), "BUF=32U")) << "the decision was not the library's word";
        expect(has_word(command_of(app, "main.cpp"), "BUF=32U")) << "the decision was not published";
        auto ran = run_built(app);
        expect(fatal(e2e::succeeded(ran))) << s::text(ran);
        expect(eq(s::last_line(ran.out), "32")) << ran.out;
        auto why = app.mcpp({"why", "defines"});
        expect(e2e::contains(s::text(why), "mcpplibs.buf BUF = 32U  (decision)")) << s::text(why);
    };

    "a workspace decision and a member decision differ"_test = [] {
        const auto tmp = s::case_dir();
        write_buf(tmp / "buf", "interface");
        s::project ws{tmp / "ws", {{"mcpp.toml", R"([workspace]
members = ["app"]

[workspace.package]
version = "0.1.0"

[workspace.dependencies]
buf = { path = "../buf", defines = { BUF = 8 } }
)"},
                                {"app/mcpp.toml", R"([package]
name = "app"

[dependencies]
buf = { workspace = true, defines = { BUF = 16 } }

[targets.app]
kind = "bin"
main = "src/main.cpp"
)"},
                                {"app/src/main.cpp", "import buf;\nint main() { return buf_value(); }\n"}}};
        e2e::expect_diagnostic("\\[define-decision\\]");
        auto built = ws.mcpp({"build", "-p", "app"});
        expect(fatal(failed(built))) << s::text(built);
        expect(e2e::contains(s::text(built),
                             "[define-decision] BUF is decided as 8 by [workspace.dependencies] and 16 by app"))
            << s::text(built);
    };

    "a fixed macro is not an assignable one"_test = [] {
        s::project plain{{"mcpp.toml", R"([package]
name    = "plain"
version = "0.1.0"

[build]
c_standard = "c11"
defines    = ["OLD=1"]

[targets.plain]
kind = "bin"
main = "src/main.c"
)"},
                         {"src/main.c", "#if OLD != 1\n#error \"OLD was not defined\"\n#endif\nint main(void) { return 0; }\n"}};
        expect(fatal(e2e::succeeded(plain.mcpp({"build"}, cdb)))) << "fixed-macro build failed";
        expect(has_word(command_of(plain, "main.c"), "OLD=1")) << "OLD=1 missing from the compile";
        auto why = plain.mcpp({"why", "defines"});
        expect(e2e::contains(s::text(why), "(no assignable macro)")) << s::text(why);
    };

    "a macro whose default is false is undefined until an edge writes it"_test = [] {
        // mcpp#1096: `default = false` puts "undefined" in the macro's domain. Nobody writes
        // it: no -D on the library or the consumer. An edge writes a value: the library and the
        // consumer (interface) are compiled with it. A macro whose default is a value is always
        // defined, so `false` for it is refused.
        const auto tmp = s::case_dir();
        s::project lib{tmp / "cfgh", {{"src/cfgh.cppm", R"(export module cfgh;
export int configured() {
#ifdef USER_CONFIG
    return 1;
#else
    return 0;
#endif
}
)"}}};
        lib.write("mcpp.toml", R"([package]
name    = "cfgh"
version = "0.1.0"

[defines.USER_CONFIG]
type    = "string"
default = false
scope   = "interface"

[targets.cfgh]
kind = "lib"
)");
        const auto main = R"(import cfgh;
int main() {
#ifdef USER_CONFIG
    return configured() == 1 ? 0 : 1;
#else
    return configured() == 0 ? 0 : 1;
#endif
}
)";
        s::project app{tmp / "app", {{"mcpp.toml", app_manifest("cfgh = { path = \"../cfgh\" }\n")},
                                     {"src/main.cpp", main}}};
        expect(fatal(e2e::succeeded(app.mcpp({"build"}, cdb)))) << "the undefined default did not build";
        expect(!has_word(command_of(app, "cfgh.cppm"), "USER_CONFIG")) << "an undefined macro was defined";
        expect(!has_word(command_of(app, "main.cpp"), "USER_CONFIG")) << "an undefined macro was published";
        expect(e2e::succeeded(run_built(app))) << "the library observed a definition";
        auto why = app.mcpp({"why", "defines"});
        expect(fatal(e2e::succeeded(why))) << s::text(why);
        expect(e2e::contains(s::text(why), "mcpplibs.cfgh USER_CONFIG = false  (default)")) << s::text(why);

        app.write("mcpp.toml", app_manifest("cfgh = { path = \"../cfgh\", defines = { USER_CONFIG = \"custom\" } }\n"));
        expect(fatal(e2e::succeeded(app.mcpp({"build"}, cdb)))) << "the written value did not build";
        expect(has_word(command_of(app, "cfgh.cppm"), "USER_CONFIG=custom")) << "the library missed the value";
        expect(has_word(command_of(app, "main.cpp"), "USER_CONFIG=custom")) << "the consumer missed the value";
        expect(e2e::succeeded(run_built(app))) << "the library did not observe the definition";

        write_buf(tmp / "buf", "interface");
        s::project refused{tmp / "refused", {{"src/main.cpp", "int main() { return 0; }\n"}}};
        refused.write("mcpp.toml", app_manifest("buf = { path = \"../buf\", defines = { BUF = false } }\n"));
        e2e::expect_diagnostic("\\[define-value\\]");
        auto value = refused.mcpp({"build"});
        expect(fatal(failed(value))) << s::text(value);
        expect(e2e::contains(s::text(value), "[define-value] app writes BUF = false for mcpplibs.buf, and its "
                                             "default is a value, so it is always defined"))
            << s::text(value);
    };

    "an unknown macro, a value outside its range, and a type the package cannot own"_test = [] {
        const auto tmp = s::case_dir();
        write_buf(tmp / "buf", "interface");
        s::project app{tmp / "app", {{"src/main.cpp", "int main() { return 0; }\n"}}};
        app.write("mcpp.toml", app_manifest("buf = { path = \"../buf\", defines = { NOPE = 1 } }\n"));
        e2e::expect_diagnostic("\\[define-unknown\\]");
        auto unknown = app.mcpp({"build"});
        expect(fatal(failed(unknown))) << s::text(unknown);
        expect(e2e::contains(s::text(unknown),
                             "[define-unknown] app writes NOPE for mcpplibs.buf, which does not declare it"))
            << s::text(unknown);

        app.write("mcpp.toml", app_manifest("buf = { path = \"../buf\", defines = { BUF = 999 } }\n"));
        e2e::expect_diagnostic("\\[define-value\\]");
        auto value = app.mcpp({"build"});
        expect(fatal(failed(value))) << s::text(value);
        expect(e2e::contains(s::text(value),
                             "[define-value] app writes BUF = 999 for mcpplibs.buf, and it is above max"))
            << s::text(value);

        s::project owned{tmp / "owned", {{"mcpp.toml", R"([package]
name    = "owned"
version = "0.1.0"

[defines.BUF]
type    = "bool"
default = 1

[targets.owned]
kind = "bin"
main = "src/main.cpp"
)"},
                                       {"src/main.cpp", "int main() { return 0; }\n"}}};
        e2e::expect_diagnostic("\\[define-owner\\]");
        auto owner = owned.mcpp({"build"});
        expect(fatal(failed(owner))) << s::text(owner);
        expect(e2e::contains(s::text(owner),
                             "[defines.BUF] type is integer, string or enum [define-owner]"))
            << s::text(owner);
    };
}};

}  // namespace
