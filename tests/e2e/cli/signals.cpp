// mcpp and signals: no build process outlives a signalled mcpp, a closed reader ends mcpp by
// SIGPIPE and no program it starts inherits the signal ignored, a killed build does not race the
// next one (formerly tests/e2e/340, 941, 1016).
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

// mcpp `args` in `dir`, held by its pid; its streams as `sp` says.
s::process start(std::vector<std::string> args, const fs::path& dir, s::spawn sp = {}) {
    auto c = s::mcpp_command(std::move(args), dir);
    sp.argv = c.argv;
    sp.cwd = dir;
    sp.env.insert(sp.env.begin(), c.env.begin(), c.env.end());
    return s::process::start(std::move(sp));
}

// The commands of a build of the project in `dir`: each runs in the build directory.
std::vector<std::string> commands_of(const fs::path& dir) {
    std::vector<std::string> out;
    for (const auto& p : s::processes())
        if (p.cwd.string().starts_with((dir / "target").string())) out.push_back(std::format("{} {}", p.name, p.pid));
    return out;
}

void sleep_ms(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds{ms}); }

E2E signals{"signals", s::home_fixture, [] {
    "340 no orphan survives a killed mcpp"_test[s::gcc][s::unix_shell] = [] {
        // A serial build is compiling when mcpp alone is sent SIGTERM; ten seconds later no command
        // of the build is alive.
        s::project p({{"src/main.cpp", "int main() { return 0; }\n"},
                      {"mcpp.toml", "[package]\nname    = \"orphan\"\nversion = \"0.1.0\"\n\n[build]\nsources = [\"src/*.cpp\"]\n"}});
        for (int i = 0; i < 60; ++i)
            p.write(std::format("src/u{}.cpp", i), std::format(R"(#include <vector>
#include <string>
#include <map>
#include <set>
#include <algorithm>
template<int N> struct T_{0} {{ static int v(){{ return N + T_{0}<N-1>::v(); }} }};
template<> struct T_{0}<0> {{ static int v(){{ return 0; }} }};
int f{0}() {{
  std::map<std::string, std::vector<std::pair<int,std::string>>> m;
  std::set<std::string> s;
  for (int k = 0; k < 800; ++k) {{ m[std::to_string(k)].push_back({{k, std::to_string(k*2)}}); s.insert(std::to_string(k*3)); }}
  std::vector<std::string> keys;
  for (auto& kv : m) keys.push_back(kv.first);
  std::sort(keys.begin(), keys.end());
  return (int)m.size() + T_{0}<400>::v() + (int)keys.size() + (int)s.size();
}}
)", i));
        const auto work = p.dir();
        auto mcpp = start({"build", "--jobs", "1"}, work, {.out = s::stream::null, .err = s::stream::null});
        bool seen = false;
        // A plan is made first, on a machine that runs other cases: fifteen seconds were not enough there.
        for (int i = 0; i < 480 && !seen; ++i) {
            seen = !commands_of(work).empty();
            if (!seen) sleep_ms(250);
        }
        if (!seen) mcpp.signal(s::sig::kill);
        expect(fatal(seen)) << "no command of the build was seen: this test measured nothing";
        sleep_ms(2000);
        mcpp.signal(s::sig::terminate);
        (void)mcpp.wait();
        sleep_ms(8000);
        const auto left = commands_of(work);
        expect(left.empty()) << "a command survived a killed mcpp: " << left;
    };

    "1203 an ended build leaves no half of a step"_test[s::gcc][s::unix_shell] = [] {
        // SPEC-011 §5: what an interrupted step had begun to write is removed before mcpp ends, by
        // SIGINT and by SIGTERM, which are what the caller reads; the next build makes it.
        const std::string build = R"cpp(import mcpp;
#include <string>
int main() {
    const std::string root = mcpp::manifest_dir();
    const std::string out  = std::string(mcpp::out_dir()) + "/res.bin";
    mcpp::action a;
    a.id   = "half";
    a.role = "source";
    a.arg((root + "/gen.sh").c_str()).arg(root.c_str()).arg(out.c_str()).input((root + "/gen.sh").c_str()).output(out.c_str()).submit();
    mcpp::deploy(out.c_str(), "res");
    return 0;
}
)cpp";
        s::project p({{"mcpp.toml", "[package]\nname = \"half\"\nversion = \"0.1.0\"\n\n[targets.half]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"},
                      {"src/main.cpp", "int main() { return 0; }\n"},
                      {"build.mcpp", build}});
        s::write_executable(p.at("gen.sh"), "#!/bin/sh\necho half > \"$2\"\necho \"$2\" > \"$1/begun\"\n[ -e \"$1/go\" ] || tail -f /dev/null\necho whole >> \"$2\"\n");
        for (const auto sig : {s::sig::interrupt, s::sig::terminate}) {
            p.remove("begun");
            auto mcpp = start({"build"}, p.dir(), {.out = s::stream::null, .err = s::stream::null});
            for (int i = 0; i < 1200 && !p.exists("begun"); ++i) sleep_ms(100);
            if (!p.exists("begun")) mcpp.signal(s::sig::kill);
            expect(fatal(p.exists("begun"))) << "the step never began: this test measured nothing";
            sleep_ms(200);
            const fs::path half = s::last_line(p.read("begun"));
            expect(fatal(fs::exists(half))) << half.string();
            mcpp.signal(sig);
            (void)mcpp.wait();
            expect(eq(mcpp.ended_by(), sig));
            expect(!fs::exists(half)) << "half of the step's output was left: " << half.string();
        }
        p.write("go", "");
        auto r = p.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(eq(s::read_file(fs::path(s::last_line(p.read("begun")))), std::string("half\nwhole\n")));
    };

    "941 a closed reader ends mcpp and no child inherits the ignore"_test[s::gcc][s::unix_shell][s::python3] = [] {
        // A: a program `mcpp run` starts begins with SIGPIPE at its default; B: `mcpp --help`, a
        // sheet, a JSON envelope and the protocol document, whose standard output has no reader,
        // end by SIGPIPE, not by an exception or an exit.
        // mcpp itself starts with SIGPIPE at its default.
        s::project p({{"mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"},
                      {"src/main.cpp", R"(#include <signal.h>
#include <stdio.h>
int main() {
    struct sigaction now {};
    sigaction(SIGPIPE, nullptr, &now);
    puts(now.sa_handler == SIG_IGN ? "pipe=ignored" : "pipe=default");
    return 0;
}
)"}});
        auto r = p.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "the program does not build\n" << s::text(r);
        auto run = start({"run"}, p.dir(), {.out = s::stream::pipe, .err = s::stream::file, .err_file = p.at("run.err")});
        const int code = run.wait();
        expect(fatal(code == 0 && e2e::contains(run.piped(), "pipe=default")))
            << "A: the program mcpp ran began with SIGPIPE ignored\n" << run.piped() << s::read_file(p.at("run.err"));
        // Each text over 256 bytes leaves in one write: libstdc++ 16's std::print on musl, the
        // release's C library, wrote its buffer again after the refused write and ended in
        // std::terminate (2026.12.6.1, mcpp#1027). libc++'s throws `ferror`'s value as the code, and the
        // release form, built with it, answered `cache list` with an internal error (2026.12.29.1).
        for (const std::vector<std::string> args : {std::vector<std::string>{"--help"}, {"--agent-skill-doc"},
                                                    {"build", "--agent-skill-doc"}, {"self", "env", "--format", "json"},
                                                    {"--protocol-version"}, {"cache", "list"}}) {
            auto closed = start(args, p.dir(), {.out = s::stream::closed, .err = s::stream::file, .err_file = p.at("pipe.err")});
            (void)closed.wait();
            const auto err = s::read_file(p.at("pipe.err"));
            expect(fatal(closed.ended_by() == s::sig::pipe && s::lacks(err, "terminate")))
                << "B: mcpp " << args.front() << " did not end by SIGPIPE when its reader was gone (signal "
                << closed.ended_by() << ")\n" << err;
        }
    };

    "1016 a killed build does not race the next one"_test[s::gcc] = [] {
        // Under both schedules, twelve rounds: a build whose mcpp is killed (SIGKILL) while a
        // second build waits; the waiting build succeeds, the next does nothing, the program runs.
        for (std::string_view schedule : {"default", "split"}) {
            s::project p(s::case_dir() / schedule, {});
            std::string manifest = "[package]\nname = \"kg\"\nversion = \"0.1.0\"\nstandard = \"c++23\"\n[toolchain]\ndefault = \"gcc@16.1.0\"\n";
            if (schedule == "split") manifest += "[build]\nbmi_schedule = \"on\"\n";
            p.write("mcpp.toml", manifest);
            std::string main_cpp = "import std;\n";
            for (int i = 1; i <= 24; ++i) {
                p.write(std::format("src/m{}.cppm", i), std::format("export module m{0};\nimport std;\nexport int f{0}(){{ std::vector<int> v({0}); return (int)v.size(); }}\n", i));
                main_cpp += std::format("import m{};\n", i);
            }
            p.write("src/main.cpp", main_cpp + "int main(){ std::println(\"{}\", f1()+f24()); }\n");
            auto r = p.mcpp({"build"});
            expect(fatal(e2e::succeeded(r))) << s::text(r);
            for (int round = 1; round <= 12; ++round) {
                p.remove("target");
                auto a = start({"build"}, p.dir(), {.out = s::stream::null, .err = s::stream::null});
                sleep_ms(200);
                auto b = start({"build"}, p.dir());
                sleep_ms(700);
                a.signal(s::sig::kill);
                (void)a.wait();
                const int b_rc = b.wait();
                expect(fatal(b_rc == 0)) << schedule << " round " << round << ": the build after the killed one failed\n" << b.piped();
                r = p.mcpp({"build"});
                expect(fatal(e2e::succeeded(r))) << s::text(r);
                expect(fatal(s::lacks(s::text(r), "Compiling"))) << schedule << " round " << round << ": the following build compiled again\n" << s::text(r);
                const auto out = s::last_line(p.mcpp({"run"}).out);
                expect(fatal(out == "25")) << schedule << " round " << round << ": the program printed '" << out << "'";
            }
        }
    };
}};

}  // namespace
