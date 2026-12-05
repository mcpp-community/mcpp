// mcpp.cli.cmd_registry — CLI parsing + routing for search and the
// `mcpp index` family. Implementations live in mcpp.pm.index_management.

export module mcpp.cli.cmd_registry;

import std;
import mcpplibs.cmdline;

namespace mcpp::cli {

export int cmd_search(const mcpplibs::cmdline::ParsedArgs& parsed);

export int cmd_info(const mcpplibs::cmdline::ParsedArgs& parsed);

export int cmd_index_list(const mcpplibs::cmdline::ParsedArgs& parsed);

export int cmd_index_add(const mcpplibs::cmdline::ParsedArgs& parsed);

export int cmd_index_remove(const mcpplibs::cmdline::ParsedArgs& parsed);

export int cmd_index_update(const mcpplibs::cmdline::ParsedArgs& parsed);

export int cmd_index_status(const mcpplibs::cmdline::ParsedArgs& /*parsed*/);

export int cmd_index_pin(const mcpplibs::cmdline::ParsedArgs& parsed);

export int cmd_index_unpin(const mcpplibs::cmdline::ParsedArgs& parsed);

} // namespace mcpp::cli

module :private;

import mcpplibs.mwrap.libc;
import mcpp.pm.index_management;
import mcpp.pm.package_info;
import mcpp.ui;

namespace libc = mcpplibs::mwrap::libc::macros;

namespace mcpp::cli {

// `--format json` or nothing; anything else is a usage error on stderr with
// no document on stdout (docs/50 §3).
std::optional<int> bad_format(const mcpplibs::cmdline::ParsedArgs& parsed, bool& json) {
    json = false;
    if (auto f = parsed.value("format")) {
        if (*f != "json") {
            std::println(libc::stderr(), "error: unsupported --format '{}'; expected: json", *f);
            return 2;
        }
        json = true;
    }
    return std::nullopt;
}

int cmd_search(const mcpplibs::cmdline::ParsedArgs& parsed) {
    bool json = false;
    if (auto rc = bad_format(parsed, json)) return *rc;
    std::string keyword = parsed.positional_count() > 0 ? parsed.positional(0) : std::string{};
    if (keyword.empty() && !json) {
        std::println(libc::stderr(), "error: `mcpp search` requires a keyword (with --format json, none lists every package)");
        return 2;
    }
    return mcpp::pm::search_packages(keyword, parsed.is_flag_set("all-versions"), json);
}

int cmd_info(const mcpplibs::cmdline::ParsedArgs& parsed) {
    bool json = false;
    if (auto rc = bad_format(parsed, json)) return *rc;
    // The argument is required by the command tree, so a missing one is a usage error there.
    if (parsed.value("lines")) {
        mcpp::ui::error("--lines is the length of the package's sheet: mcpp info <package> --agent-skill-doc --lines <n|all>");
        return 2;
    }
    return mcpp::pm::package_info(parsed.positional(0), {.json = json, .fetch = parsed.is_flag_set("fetch")});
}

int cmd_index_list(const mcpplibs::cmdline::ParsedArgs& parsed) {
    bool json = false;
    if (auto rc = bad_format(parsed, json)) return *rc;
    return mcpp::pm::index_list(json);
}

int cmd_index_add(const mcpplibs::cmdline::ParsedArgs& parsed) {
    std::string name = parsed.positional(0);
    std::string url  = parsed.positional(1);
    if (name.empty() || url.empty()) {
        mcpp::ui::error("usage: mcpp index add <name> <url>");
        return 2;
    }
    return mcpp::pm::index_add(name, url);
}

int cmd_index_remove(const mcpplibs::cmdline::ParsedArgs& parsed) {
    std::string name = parsed.positional(0);
    if (name.empty()) {
        mcpp::ui::error("usage: mcpp index remove <name>");
        return 2;
    }
    return mcpp::pm::index_remove(name);
}

int cmd_index_update(const mcpplibs::cmdline::ParsedArgs& parsed) {
    return mcpp::pm::index_update(parsed.positional(0));
}

int cmd_index_status(const mcpplibs::cmdline::ParsedArgs& /*parsed*/) {
    return mcpp::pm::index_status();
}

int cmd_index_pin(const mcpplibs::cmdline::ParsedArgs& parsed) {
    std::string name = parsed.positional(0);
    if (name.empty()) {
        mcpp::ui::error("usage: mcpp index pin <name> [<rev>]");
        return 2;
    }
    return mcpp::pm::index_pin(name, parsed.positional(1));
}

int cmd_index_unpin(const mcpplibs::cmdline::ParsedArgs& parsed) {
    std::string name = parsed.positional(0);
    if (name.empty()) {
        mcpp::ui::error("usage: mcpp index unpin <name>");
        return 2;
    }
    return mcpp::pm::index_unpin(name);
}

} // namespace mcpp::cli

