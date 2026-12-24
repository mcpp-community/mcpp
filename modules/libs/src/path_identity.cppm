// mcpp.libs.path_identity — the uses of a path, each answered by one function (SPEC-020).
//
// A path the user, the environment or the system gives (`MCPP_HOME`, `MCPP_TOOLCHAIN`, an
// argument, the working directory, the runtime directory) is an ADDRESS: it is opened and
// handed to a program as it is spelled, made absolute and lexically normal and no more
// (`given`), and a key built from it is that spelling (`key`). Whether two paths name one
// object, or one lies within a directory, is a question of IDENTITY (`same`, `within`,
// `beneath`): it is answered by the spellings, then by the spellings with their links
// followed, then by the objects' identities, which the system reads through a handle opened
// by the given spelling (mcpplibs.os `identity_of`). No ancestor is opened by any other
// spelling, so a process granted a tree through a drive alias -- an AppContainer whose `Z:`
// names a directory whose ancestors it may not open -- asks these questions as any other
// process does (mcpp#1024). A path whose links are to be followed -- a library's soname
// chain, a link a package carries -- is `resolved`: every symbolic link and junction along it
// is replaced by its target, and the volume's own spelling (a drive alias, a `subst` drive, a
// mapped drive) is kept. The physical spelling of a path serves none of these uses; a
// diagnostic prints it (`describe`). A path written into a file that is committed, copied or
// distributed is a DOCUMENT path (`document`): the reader is in another directory, often on
// another machine, so it is stated relative to the directory the file lives in.
//
// When an identity cannot be read, the question is decided by the spellings, and the
// decision is reported through the handler the program installs (`on_undecided`): this
// package imports nothing of mcpp. `.github/tools/check_path_identity.sh` holds the
// resolutions of a path to its canonical form outside this file at zero.

export module mcpp.libs.path_identity;

import std;

export namespace mcpp::libs::path_identity {

// The address of a given path: absolute, lexically normal, every link and alias kept; a
// directory's address carries no trailing separator (`a/b/.` and `a/b` are one address).
std::filesystem::path given(const std::filesystem::path& p);

// A key built from a path: the UTF-8 text of its address, with `/` separators. Two
// spellings of one object make two keys, which costs one more entry and gives no wrong
// result.
std::string key(const std::filesystem::path& p);

// The address with every symbolic link and junction along it followed, relative targets
// joined to the link's directory; the volume's spelling kept, and a part that does not exist
// appended as it is. A loop of links answers the address itself.
std::filesystem::path resolved(const std::filesystem::path& p);

// Whether `a` and `b` name one object. A part that does not exist yet is compared as
// spelled beneath the deepest part that does.
bool same(const std::filesystem::path& a, const std::filesystem::path& b);

// beneath: where the object `p` reaches lies beneath the object `dir` reaches: the path from `dir`
// to it with links followed (`.` for `dir` itself), or nullopt when it does not lie there.
// A link beneath `dir` that leads out of it is not within it. Whether a NAME lies beneath a
// directory is a question of spelling alone: mcpplibs.os `fs::within`.
std::optional<std::filesystem::path> beneath(const std::filesystem::path& p, const std::filesystem::path& dir);

// Whether the object `p` reaches is the object `dir` reaches or lies beneath it.
bool within(const std::filesystem::path& p, const std::filesystem::path& dir);

// THE WAY FROM ONE PATH TO ANOTHER, ASKED OF MANY: as `std::filesystem::relative`, which follows
// the links of both at every question; here the links of each are followed once, for as long as the
// object lives. A plan asks of every source which of its packages contains it (measured: the plan of
// a project of 1 800 sources and 60 packages read 4.4 million links, a third of its time).
class Relatives {
public:
    // `p` from `base`; empty when there is no way, or the links of either cannot be read.
    std::filesystem::path relative(const std::filesystem::path& p, const std::filesystem::path& base);
    // `p` from `dir` when it lies beneath `dir` (`.` for `dir` itself).
    std::optional<std::filesystem::path> beneath(const std::filesystem::path& p, const std::filesystem::path& dir);

private:
    const std::filesystem::path& physical(const std::filesystem::path& p);   // empty: it cannot be read

    std::unordered_map<std::filesystem::path::string_type, std::filesystem::path> known_;
};

// The identity of the object a path reaches, as the system reads it through a handle: a key
// of a set of objects -- the directories of a walk, files met twice. Not a key of anything
// kept: an index is reused once its file is gone.
struct Object {
    std::uint64_t volume = 0;
    std::uint64_t index = 0;
    auto operator<=>(const Object&) const = default;
};
// nullopt when `p` does not exist or its identity cannot be read.
std::optional<Object> object(const std::filesystem::path& p);

// The spelling a stream is opened by when the name may be long: a native Windows program reaches
// past MAX_PATH with the `\\?\` form; an ok image names the file as the loader's opener reads it
// (a drive and its path, resolved against the volumes it was given), which does not read that form
// (measured: the image's dyndep step failed to open a `.ddi` it had just been told of, spelled
// `\\?\C:\...`), so the address itself stands and the opener's own long-name support serves it.
std::filesystem::path opened(const std::filesystem::path& p);

// The physical spelling of a path, for a diagnostic only; the address when it cannot be read.
std::string describe(const std::filesystem::path& p);

// The root a name begins with, by the host's rules (SPEC-020 §2.5): `D:/` for `D:/a` on Windows,
// `/` for `/a`, empty for a relative name. Not the standard library's `root_path`, which in an ok
// image answers `/` for `D:/a`: the root directory without the volume (mcpp#1120). A walk upward
// needs no root: it ends where a name is its own parent.
std::filesystem::path root(const std::filesystem::path& p);

// A path as a document writes it: the way from the directory `base` to `target`, both taken as
// addresses (`given`), by spelling alone (`.` for `base` itself, `..` for each level up), with
// `/` separators on every host. nullopt when there is no way from one to the other by names:
// two volumes (drives, shares) on Windows. No link is followed: the document names what the
// reader will find by following the same names from `base`.
std::optional<std::string> document(const std::filesystem::path& target, const std::filesystem::path& base);

// The report of a question decided by the spellings because an identity could not be read:
// the question and the node whose identity was not read, as one sentence. One handler for
// the process, installed before any question is asked.
void on_undecided(void (*report)(std::string_view question));

} // namespace mcpp::libs::path_identity

module :private;

import mcpplibs.os.fs;
import mcpplibs.os.platform;

namespace mcpp::libs::path_identity {
namespace {

namespace fs = std::filesystem;
namespace ofs = mcpplibs::os::fs;

std::atomic<void (*)(std::string_view)> g_report{nullptr};

// A loop of links is cut at the bound the POSIX systems use for one lookup.
constexpr int kLinkHops = 40;

std::string text(const fs::path& p) { return ofs::generic_utf8(p); }

void undecided(std::string_view question) {
    if (auto* report = g_report.load(std::memory_order_acquire)) report(question);
}

bool present(const fs::path& p) {
    std::error_code ec;
    return fs::exists(p, ec);
}

// A NAME'S ROOT, PARENT AND COMPONENTS IN THE HOST'S RULES. A native build's standard library
// reads names by the rules of the system it was built for, which is the host's; an ok image's
// is built for one system everywhere: it reads `D:/` as a volume and its root directory, and its
// `root_path` joins the two as POSIX joins names, so `D:/a`'s root is `/` (mcpp#1115 W1: asked
// whether a directory lay within another on Windows, the walk reached `/a/...`, a name without its
// drive; mcpp#1120 measured the join). There they are mcpplibs.os's.
fs::path root_of(const fs::path& p) {
    if constexpr (mcpplibs::os::is_image) return ofs::from_utf8(ofs::root(p));
    else return p.root_path();
}

fs::path parent_of(const fs::path& p) {
    if constexpr (mcpplibs::os::is_image) return ofs::from_utf8(ofs::parent(p));
    else return p.parent_path();
}

std::vector<fs::path> components(const fs::path& p) {
    std::vector<fs::path> out;
    if constexpr (mcpplibs::os::is_image) {
        const auto g = ofs::generic(p);
        std::string_view rest = std::string_view(g).substr(ofs::root(p).size());
        while (!rest.empty()) {
            const auto slash = rest.find('/');
            if (const auto part = rest.substr(0, slash); !part.empty()) out.push_back(ofs::from_utf8(part));
            rest = slash == std::string_view::npos ? std::string_view{} : rest.substr(slash + 1);
        }
    } else {
        for (auto const& c : p.relative_path()) out.push_back(c);
    }
    return out;
}

// The deepest part of `p` that exists, and what follows it.
std::pair<fs::path, fs::path> existing_part(const fs::path& p) {
    fs::path node = p, tail;
    while (!node.empty() && !present(node)) {
        const auto parent = parent_of(node);
        if (parent == node) break;
        tail = tail.empty() ? node.filename() : node.filename() / tail;
        node = parent;
    }
    return {node, tail};
}

}  // namespace

fs::path given(const fs::path& p) {
    if constexpr (mcpplibs::os::is_image) return ofs::from_utf8(ofs::generic(ofs::absolute(p)));
    std::error_code ec;
    auto abs = fs::absolute(p, ec);
    auto out = (ec ? p : abs).lexically_normal();
    // `lexically_normal` keeps a trailing separator (`a/b/.` is `a/b/`), which a tool that
    // reads its own escapes takes for one (llvm-windres: `-IC:\a\b\` is an unterminated
    // escape, measured on windows-2022).
    if (out.has_relative_path() && out.filename().empty()) out = out.parent_path();
    return out;
}

std::string key(const fs::path& p) { return text(given(p)); }

fs::path resolved(const fs::path& p) {
    const auto start = given(p);
    fs::path out = root_of(start);
    std::deque<fs::path> rest;
    for (auto const& c : components(start)) rest.push_back(c);
    int hops = 0;
    while (!rest.empty()) {
        const auto c = std::move(rest.front());
        rest.pop_front();
        if (c.empty() || c == ".") continue;
        if (c == "..") { out = parent_of(out); continue; }
        auto next = out / c;
        auto link = ofs::read_link(next);
        if (!link) {
            out = std::move(next);
            // Nothing beneath a missing part can be a link: the rest is appended as spelled.
            if (link.error().code == mcpplibs::os::errc::not_found)
                for (; !rest.empty(); rest.pop_front()) out /= rest.front();
            continue;
        }
        if (++hops > kLinkHops) return start;
        const auto target = ofs::from_utf8(*link);
        const auto rel = components(target);
        rest.insert(rest.begin(), rel.begin(), rel.end());
        if (const auto top = root_of(target); !top.empty()) out = top;
    }
    if constexpr (mcpplibs::os::is_image) return ofs::from_utf8(ofs::generic(out));
    else return out.lexically_normal();
}

bool same(const fs::path& a, const fs::path& b) {
    const auto ga = given(a), gb = given(b);
    if (ofs::same(ga, gb)) return true;
    const auto ra = resolved(ga), rb = resolved(gb);
    if (ofs::same(ra, rb)) return true;
    const auto [na, ta] = existing_part(ra);
    const auto [nb, tb] = existing_part(rb);
    if (!ofs::same(ta, tb)) return false;
    const auto ia = ofs::identity_of(na), ib = ofs::identity_of(nb);
    if (ia && ib) return *ia == *ib;
    undecided(std::format("whether {} and {} are one object could not be read: {}", text(ga), text(gb),
                          ia ? ib.error().message() : ia.error().message()));
    return false;
}

std::optional<fs::path> beneath(const fs::path& p, const fs::path& dir) {
    // The object, not the name: a link beneath `dir` may lead out of it, so the spellings are
    // compared with their links followed. Whether a NAME lies beneath a directory is
    // mcpplibs.os's lexical `within`.
    const auto gp = given(p), gd = given(dir);
    const auto rp = resolved(gp), rd = resolved(gd);
    if (ofs::within(rp, rd)) return rp.lexically_relative(rd);
    if (!present(rd)) return std::nullopt;
    const auto id = ofs::identity_of(rd);
    std::string unread = id ? std::string{} : id.error().message();
    // A volume's root is not asked for its identity: the system gives none for a root by its
    // name (measured on windows-2022: `asking about D:/: invalid argument`). The root `dir` is
    // spelled on is `dir` only when `dir` is that root, which the spellings answered above. A
    // root spelled otherwise (a drive alias) names `dir` when the entry beneath it on the way
    // to `p` is the entry of that name beneath `dir`.
    fs::path below;
    for (auto at = rp; id && !at.empty(); at = parent_of(at)) {
        if (at == root_of(at) || parent_of(at) == at) {
            const auto twin = rd / below.filename();
            if (!below.empty() && !ofs::same(at, root_of(rd)) && present(twin)) {
                const auto a = ofs::identity_of(below), b = ofs::identity_of(twin);
                if (a && b && *a == *b) return rp.lexically_relative(at);
                if ((!a || !b) && unread.empty()) unread = (a ? b : a).error().message();
            }
            break;
        }
        if (present(at)) {
            const auto here = ofs::identity_of(at);
            if (here && *here == *id) return rp.lexically_relative(at);
            if (!here && unread.empty()) unread = here.error().message();
        }
        below = at;
    }
    if (!unread.empty())
        undecided(std::format("whether {} lies within {} could not be read: {}", text(gp), text(gd), unread));
    return std::nullopt;
}

bool within(const fs::path& p, const fs::path& dir) { return beneath(p, dir).has_value(); }

const fs::path& Relatives::physical(const fs::path& p) {
    const auto [at, asked] = known_.try_emplace(p.native());
    if (asked) {
        std::error_code ec;
        if (auto real = fs::weakly_canonical(p, ec); !ec) at->second = std::move(real);
    }
    return at->second;
}

fs::path Relatives::relative(const fs::path& p, const fs::path& base) {
    const auto &from = physical(base), &to = physical(p);
    return from.empty() || to.empty() ? fs::path{} : to.lexically_relative(from);
}

std::optional<fs::path> Relatives::beneath(const fs::path& p, const fs::path& dir) {
    // By the texts first, which one spelling (the system's) makes comparable: of the many
    // directories asked about, few contain the path.
    const std::basic_string_view<fs::path::value_type> from = physical(dir).native(), to = physical(p).native();
    if (from.empty() || !to.starts_with(from)) return std::nullopt;
    const auto ends = [](auto c) { return c == '/' || c == fs::path::preferred_separator; };
    if (to.size() > from.size() && !ends(from.back()) && !ends(to[from.size()])) return std::nullopt;
    return relative(p, dir);
}

std::optional<Object> object(const fs::path& p) {
    const auto id = ofs::identity_of(given(p));
    if (!id) return std::nullopt;
    return Object{id->volume, id->index};
}

fs::path opened(const fs::path& p) {
    if constexpr (mcpplibs::os::is_image) return p;
    else return ofs::extended(p);
}

std::string describe(const fs::path& p) {
    const auto at = given(p);
    if (!present(at)) return text(at);
    return text(ofs::canonical(at));
}

fs::path root(const fs::path& p) { return root_of(p); }

std::optional<std::string> document(const fs::path& target, const fs::path& base) {
    const auto way = given(target).lexically_relative(given(base));
    if (way.empty()) return std::nullopt;
    return text(way);
}

void on_undecided(void (*report)(std::string_view question)) {
    g_report.store(report, std::memory_order_release);
}

} // namespace mcpp::libs::path_identity
