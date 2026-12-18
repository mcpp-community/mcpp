// mcpp.build.hermetic — turn the sandbox self-containment promise into an
// executable assertion.
//
// A sandbox toolchain that cannot resolve its CRT startup objects
// (Scrt1.o/crti.o/crtn.o) or dynamic linker inside the sandbox does one of
// two things, both silent until now: on hosts WITH a system toolchain the
// driver falls back to the host's /lib (host contamination — the build goes
// green while linking a C runtime the sandbox never promised), and on hosts
// WITHOUT one it passes bare CRT names that the linker cannot open (issue
// #195). This check dry-runs the driver (`-###`) with the exact link flags
// the build will use and asserts every CRT object + the dynamic linker
// resolve under an allowed sandbox prefix — converting both failure modes
// into one actionable diagnostic at build time.
//
// Scope: Linux, sandbox toolchains only (a compiler outside the xpkgs
// registry — `[toolchain] system`, a PATH compiler — is the user's explicit
// choice of the host world and is skipped). Escape hatches for users who
// genuinely want host linking: `[build] allow_host_libs = true` or
// MCPP_ALLOW_HOST_LIBS=1 (downgrade to a verbose note).

export module mcpp.build.hermetic;

import std;
import mcpp.toolchain.model;
import mcpp.build.roots;

export namespace mcpp::build {

// Verify the link is hermetic. `ldflagsNinja` is the ninja-escaped ldflags
// string from flags.cppm (un-escaped internally). Returns an error message
// naming the leaked/bare paths, or empty success. `outputDir` caches the
// verdict per flag-set so unchanged builds don't re-spawn the driver.
//
// `isolatedGraphLink` marks an ELF link over a graph-supplied C library that
// carries the empty graph sysroot (#696). On such a link every `-L` directory
// must lie in the store, in the build directory, or in one of `graphRoots` (a
// package may add a package-relative `-L`, and a path dependency's root can be
// anywhere): the C library comes from the graph, so a host library directory
// would answer a `-l` the graph does not.
// `roots` is the build's table (SPEC-020 §8): its build directory, its stores
// and, for an isolated graph link, its packages.
std::expected<void, std::string> verify_hermetic_link(
    const mcpp::toolchain::Toolchain& tc,
    const std::string& ldflagsNinja,
    const std::vector<mcpp::build::roots::Root>& roots,
    bool allowHostLibs,
    bool isolatedGraphLink = false);

} // namespace mcpp::build

module :private;

import mcpp.log;
import mcpplibs.os.platform;
import mcpplibs.os.fs;
import mcpp.build.command_line;
import mcpp.run;
import mcpp.provider;
import mcpp.provider.select;
import mcpp.toolchain.fingerprint;
import mcpp.toolchain.triple;
import mcpp.invocation;
import mcpp.libs.path_identity;

namespace mcpp::build {

namespace {

// Reverse flags.cppm's escape_path (space/'$'/':' are prefixed with '$').
std::string unescape_ninja(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '$' && i + 1 < s.size()) { out.push_back(s[++i]); continue; }
        out.push_back(s[i]);
    }
    return out;
}

bool is_crt_object(std::string_view base) {
    static constexpr std::array<std::string_view, 7> kCrt = {
        "Scrt1.o", "crt1.o", "gcrt1.o", "rcrt1.o", "Mcrt1.o", "crti.o", "crtn.o",
    };
    for (auto c : kCrt)
        if (base == c) return true;
    return base.starts_with("crtbegin") || base.starts_with("crtend")
        || base.find("clang_rt.crt") != std::string_view::npos;
}

// Whether the name `p` lies within one of `prefixes`, by its components
// (SPEC-020 §4.3): the driver's answer is a name, as it spelled it.
bool under_any(const std::filesystem::path& p,
               const std::vector<std::filesystem::path>& prefixes) {
    const auto name = p.lexically_normal();
    return std::ranges::any_of(prefixes, [&](const std::filesystem::path& pre) {
        return !pre.empty() && mcpplibs::os::fs::within(name, pre.lexically_normal());
    });
}

// Split a `-###` output line into tokens; the driver quotes each argument
// with double quotes.
std::vector<std::string> tokenize(std::string_view out) {
    std::vector<std::string> toks;
    std::string cur;
    bool inQuote = false;
    for (char c : out) {
        if (c == '"') {
            if (inQuote) { toks.push_back(cur); cur.clear(); }
            inQuote = !inQuote;
            continue;
        }
        if (inQuote) cur.push_back(c);
        else if (!std::isspace(static_cast<unsigned char>(c))) cur.push_back(c);
        else if (!cur.empty()) { toks.push_back(cur); cur.clear(); }
    }
    if (!cur.empty()) toks.push_back(cur);
    return toks;
}

// THE WORDS OF EACH RESPONSE FILE THE FLAGS NAME, IN ITS PLACE. A response
// file on the driver's command line makes it hand the linker its arguments in
// a response file of its own, which `-###` names and does not write: the
// dynamic linker and the runtime objects were not seen, and a link that names
// its archives in one (`link_flag("@<file>")`) was refused as taking the
// system's C library.
std::string expand_response_files(const std::string& flags) {
    std::string out;
    for (auto const& word : mcpp::build::command_line::shell_words(flags)) {
        std::vector<std::string> expanded { word };
        if (word.size() > 1 && word.front() == '@') {
            std::ifstream in(word.substr(1), std::ios::binary);
            if (in) {
                const std::string text { std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
                expanded = mcpp::build::command_line::response_file_words(text);
            }
        }
        for (auto const& w : expanded) {
            out += ' ';
            out += mcpp::build::command_line::quote(w);
        }
    }
    return out;
}

}  // namespace

std::expected<void, std::string> verify_hermetic_link(
    const mcpp::toolchain::Toolchain& tc,
    const std::string& ldflagsNinja,
    const std::vector<mcpp::build::roots::Root>& roots,
    bool allowHostLibs,
    bool isolatedGraphLink)
{
    if (!(mcpplibs::os::host() == mcpplibs::os::platform::linux)) return {};
    namespace rt = mcpp::build::roots;
    const auto outputs = rt::paths(roots, rt::Kind::output);
    const auto outputDir = outputs.empty() ? std::filesystem::path{} : outputs.front();
    const auto graphRoots = rt::paths(roots, rt::Kind::package);

    // Provider toolchains only: the compiler must live in a store. A
    // host/system compiler is the user's explicit opt-in to the host world.
    auto store = mcpp::provider::store_of(tc.binaryPath);
    if (!store) return {};
    std::vector<std::filesystem::path> allowed;
    allowed.push_back(*store);
    // A toolchain borrowed from an upstream is a link entry (design
    // 2026-10-16 §8). A clang driver reports its resource directory through
    // the path it was started by (`-no-canonical-prefixes`, SPEC-020 §9),
    // which lies in this store; gcc resolves its own path and reports its
    // runtime (crtbegin.o) through the store the link leads to, which is
    // allowed too (measured: e2e layers/201 under a home that borrows gcc).
    if (auto upstream = mcpp::provider::store_of(mcpp::libs::path_identity::resolved(tc.binaryPath)))
        allowed.push_back(*upstream);
    // Every store of the build, and its stated base, as the table names them.
    for (auto const& s : rt::paths(roots, rt::Kind::store)) allowed.push_back(s);
    for (auto const& b : rt::paths(roots, rt::Kind::base)) allowed.push_back(b);
    // The toolchain's own facts: a base it carries unstated, the sysroot it is paired with.
    if (!tc.base.root.empty()) allowed.push_back(tc.base.root);
    if (!tc.pairedSysroot.empty()) allowed.push_back(tc.pairedSysroot);

    if (auto e = mcpp::invocation::get("MCPP_ALLOW_HOST_LIBS"); e && e->front() != '0')
        allowHostLibs = true;

    auto ldflags = unescape_ninja(ldflagsNinja);

    // Verdict cache: same driver + flags ⇒ same resolution; skip the spawn.
    auto marker = outputDir / ".mcpp-hermetic-ok";
    std::string rootsKey;
    if (isolatedGraphLink)
        for (auto const& r : graphRoots) rootsKey += "\x1e" + r.generic_string();
    auto key = mcpp::toolchain::hash_string(
        tc.binaryPath.string() + "\x1f" + ldflags
        + "\x1f" + (allowHostLibs ? "1" : "0")
        + "\x1f" + (isolatedGraphLink ? "graph" : "payload") + rootsKey);
    {
        std::ifstream is(marker);
        std::string prev;
        if (is && std::getline(is, prev) && prev == key) return {};
    }

    auto cmd = std::format("{} {} -### -x c++ /dev/null -o /dev/null 2>&1",
                           mcpp::build::command_line::quote(tc.binaryPath.string()),
                           expand_response_files(ldflags));
    // The flags are the link's as ninja runs them, text a shell reads.
    auto r = mcpp::run::capture_shell(cmd);
    if (r.exit_code != 0) {
        // The dry-run itself failing is a link-configuration problem the real
        // link will also hit; don't duplicate the diagnosis here.
        mcpp::log::verbose("hermetic", std::format(
            "-### dry-run failed (rc={}) — skipping hermeticity check", r.exit_code));
        return {};
    }

    std::vector<std::string> leaks;
    auto check = [&](std::string_view value, bool bareIsLeak = true) {
        std::filesystem::path p{std::string(value)};
        if (!p.is_absolute()) {
            if (bareIsLeak)
                leaks.push_back(std::format(
                    "{} (bare name — the linker cannot resolve it)", std::string(value)));
        } else if (!under_any(p, allowed)) {
            leaks.push_back(std::format("{} (outside the sandbox)", std::string(value)));
        }
    };
    auto toks = tokenize(r.output);
    // The dynamic linker may appear more than once (the driver emits its
    // built-in default, then the -Wl override follows); the LAST occurrence
    // on the linker command line wins, so only that one is checked.
    std::string effectiveLoader;
    for (std::size_t i = 0; i < toks.size(); ++i) {
        std::string_view t = toks[i];
        if (t == "-dynamic-linker" && i + 1 < toks.size()) {
            effectiveLoader = toks[++i];
            continue;
        }
        if (t.starts_with("--dynamic-linker=")) {
            effectiveLoader = std::string(t.substr(17));
            continue;
        }
        auto base = std::filesystem::path(std::string(t)).filename().string();
        if (is_crt_object(base)) check(t);
    }
    // THE LOADER OF A TARGET THAT BRINGS ITS OWN SYSROOT IS A PATH ON THE
    // TARGET, NOT ON THIS MACHINE.
    //
    // Every other path this function inspects is resolved by the linker here
    // and must therefore sit inside a payload. The dynamic linker is the one
    // that is not: it is recorded in the artefact and read by the DEVICE at
    // load time. Android's is `/system/bin/linker64` by ABI -- it cannot be
    // inside a payload, and an artefact naming a payload path there would be
    // the defect rather than the proof.
    //
    // Measured: with the crt objects and libc++ correctly resolving inside the
    // NDK, this was the single remaining "leak" and the build stopped on it.
    // The message was accurate about what it saw and wrong about what it meant,
    // which is the harder kind: it named a real path outside the sandbox and
    // invited the reader to reinstall a glibc payload that has nothing to do
    // with it.
    if (auto tt = mcpp::toolchain::triple::parse(tc.targetTriple);
        tt && (!tt->loads_on_host() || tt->c_library_by_platform())) {
        mcpp::log::verbose("hermetic", std::format(
            "target {} is not loaded by this machine; its loader ({}) is a path on "
            "the target and is not checked against the sandbox",
            tc.targetTriple, effectiveLoader));
    } else if (!effectiveLoader.empty()) {
        check(effectiveLoader);
    }

    // AN ISOLATED GRAPH LINK SEARCHES NO HOST DIRECTORY (#696).
    //
    // The CRT objects and the loader above are what the driver adds for a C
    // library it believes the host provides; on a graph link there are none,
    // and until the empty graph sysroot the library search directories were
    // the host's all the same. Every `-L` of the linker invocation is held to
    // the store, the build directory and the graph's own package roots, so a
    // later change to the link line that brings a host directory back fails
    // here instead of linking the host's objects in silence.
    std::vector<std::string> searchLeaks;
    if (isolatedGraphLink) {
        std::vector<std::filesystem::path> graphAllowed = allowed;
        graphAllowed.push_back(outputDir);
        for (auto const& r : graphRoots) graphAllowed.push_back(r);
        auto checkDir = [&](std::string_view dir) {
            std::filesystem::path p{std::string(dir)};
            if (p.is_absolute() && !under_any(p, graphAllowed))
                searchLeaks.push_back(std::string(dir));
        };
        for (std::size_t i = 0; i < toks.size(); ++i) {
            std::string_view t = toks[i];
            if (t == "-L" && i + 1 < toks.size()) { checkDir(toks[++i]); continue; }
            if (t.starts_with("-L") && t.size() > 2) checkDir(t.substr(2));
        }
    }
    if (!searchLeaks.empty()) {
        std::string list;
        for (auto& l : searchLeaks) list += "\n         " + l;
        auto msg = std::format(
            "hermetic link check failed — this link takes its C library from the "
            "dependency graph, and its linker would search directories outside "
            "the store, the build directory and the graph's packages:{}\n"
            "       A library found there would answer a `-l` the graph does not "
            "supply (mcpp#696).\n"
            "       To deliberately link against host libraries set "
            "[build] allow_host_libs = true (or MCPP_ALLOW_HOST_LIBS=1).",
            list);
        if (!allowHostLibs) return std::unexpected(msg);
        mcpp::log::verbose("hermetic", "allow_host_libs set — " + msg);
    }

    if (!leaks.empty()) {
        std::string list;
        for (auto& l : leaks) list += "\n         " + l;
        auto msg = std::format(
            "hermetic link check failed — the sandbox toolchain resolves its C "
            "runtime outside the sandbox:{}\n"
            "       allowed prefixes: {}\n"
            "       This usually means the glibc payload is missing or the "
            "toolchain install is incomplete (try `mcpp toolchain install` again).\n"
            "       To deliberately link against host libraries set "
            "[build] allow_host_libs = true (or MCPP_ALLOW_HOST_LIBS=1).",
            list, allowed.front().string());
        if (!allowHostLibs) return std::unexpected(msg);
        mcpp::log::verbose("hermetic", "allow_host_libs set — " + msg);
    }

    std::error_code ec;
    std::filesystem::create_directories(outputDir, ec);
    std::ofstream os(marker);
    os << key << "\n";
    return {};
}

} // namespace mcpp::build
