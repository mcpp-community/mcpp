// What a topic sheet shows is what mcpp does (design 2026-12-28 §5.2, V10): the examples are taken from
// `mcpp --agent-skill-doc <topic>` as it is printed, put in a project, and built. A the build program of
// `plugins`, with the generator it names; B the workspace, the test and the keys of `project`; C the keys
// of `openkal`.
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

// The fenced blocks of `language` in the sheet of `topic`, in order.
std::vector<std::string> blocks(std::string_view topic, std::string_view language) {
    const auto sheet = s::mcpp({"--agent-skill-doc", std::string(topic)}, s::case_dir());
    expect(fatal(e2e::succeeded(sheet))) << s::text(sheet);
    std::vector<std::string> out;
    std::istringstream in(sheet.out);
    bool inside = false;
    for (std::string line; std::getline(in, line);) {
        if (inside && line == "```") { inside = false; continue; }
        if (inside) { out.back() += line + "\n"; continue; }
        if (line != std::format("```{}", language)) continue;
        inside = true;
        out.emplace_back();
    }
    return out;
}
// The one block that holds `word`.
std::string block(std::string_view topic, std::string_view language, std::string_view word) {
    for (auto& b : blocks(topic, language))
        if (b.contains(word)) return b;
    expect(fatal(false)) << "the sheet of `" << topic << "` shows no " << language << " with " << word;
    return {};
}

void ok(const e2e::outcome& r, std::string_view what) { expect(fatal(e2e::succeeded(r))) << what << "\n" << s::text(r); }

E2E sheets{"sheets", s::home_fixture, [] {
    "the build program of the plugins sheet builds"_test = [] {
        const auto work = s::case_dir();
        // The generator the example names: it writes a definition from the schema.
        s::project idl(work / "idl", {
            {"mcpp.toml", "[package]\nnamespace = \"acme\"\nname = \"idl\"\nversion = \"0.1.0\"\n\n[targets.idlc]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"},
            {"src/main.cpp", "#include <fstream>\n#include <string>\nint main(int argc, char** argv) {\n    if (argc != 3) return 2;\n"
                             "    std::ifstream in(argv[1]);\n    std::string word;\n    in >> word;\n"
                             "    std::ofstream(argv[2]) << \"int api() { return \" << word << \"; }\\n\";\n}\n"}});
        s::project app(work / "app", {
            {"mcpp.toml", "[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n[build-dependencies]\nacme.idl = { path = \"../idl\", tools = [\"idlc\"] }\n"},
            {"schema/api.json", "42\n"},
            {"src/main.cpp", "#include <cstdio>\n#ifndef HAS_API\n#error the define did not reach the unit\n#endif\n"
                             "int api();\nint main() { std::printf(\"api %d\\n\", api()); }\n"}});
        app.write("build.mcpp", block("plugins", "cpp", "mcpp::dep_bin"));
        ok(app.mcpp({"build"}), "A");
        const auto r = app.mcpp({"run"});
        expect(e2e::succeeded(r) && e2e::contains(s::text(r), "api 42")) << "A\n" << s::text(r);
        app.write("schema/api.json", "43\n");
        expect(e2e::contains(s::text(app.mcpp({"run"})), "api 43")) << "A: the step did not run for its changed input";
    };

    "the workspace and the test of the project sheet build"_test = [] {
        const auto work = s::case_dir();
        s::project ws(work / "ws", {
            {"apps/hello/mcpp.toml", "[package]\nname = \"hello\"\nversion = \"0.1.0\"\n\n[dependencies]\nacme.net = { path = \"../../modules/net\" }\n"},
            {"apps/hello/src/main.cpp", "import std;\nimport acme.net.io;\nint main() { std::println(\"port {}\", acme::net::parse(\"a:80\").port); }\n"},
            {"modules/net/mcpp.toml", "[package]\nnamespace = \"acme\"\nname = \"net\"\nversion = \"0.1.0\"\n\n[targets.net]\nkind = \"lib\"\n\n"
                                      "[dev-dependencies]\nmcpplibs.mtest.workspace = true\n"},
            {"modules/net/src/net.cppm", "export module acme.net;\nexport import acme.net.io;\n"},
            {"modules/net/src/net/io.cppm", "export module acme.net.io;\nimport std;\nexport namespace acme::net {\nstruct address { std::string host; int port = 0; };\n"
                                            "address parse(std::string_view text);\n}\nmodule :private;\nnamespace acme::net {\naddress parse(std::string_view text) {\n"
                                            "    const auto at = text.rfind(':');\n    address out{std::string(text.substr(0, at))};\n"
                                            "    std::from_chars(text.data() + at + 1, text.data() + text.size(), out.port);\n    return out;\n}\n}\n"}});
        ws.write("mcpp.toml", block("project", "toml", "[workspace]"));
        ws.write("modules/net/tests/unit/parse.cpp", block("project", "cpp", "UTest parse"));
        ok(ws.mcpp({"build", "--workspace"}), "B: the workspace");
        expect(!s::glob(ws.at("target"), "*/dev/bin/hello/" + s::exe("hello")).empty()) << "B: the sheet names another place for the products of a member";
        const auto r = ws.mcpp({"test", "-p", "net"});
        expect(e2e::succeeded(r) && e2e::contains(s::text(r), "1 passed; 0 failed")) << "B: the test\n" << s::text(r);
    };

    "the keys of the openkal sheet are read"_test = [] {
        s::project p{{"src/main.cpp", "int main() { return 0; }\n"},
                     {"src/os/windows/none.cppm", "export module keys.none;\n"}};
        p.write("mcpp.toml", "[package]\nname = \"keys\"\nversion = \"0.1.0\"\n\n" + block("openkal", "toml", "[pack]"));
        ok(p.mcpp({"build", "--strict"}), "C");
    };
}};

}  // namespace
