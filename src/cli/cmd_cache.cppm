// mcpp.cli.cmd_cache — CLI parsing + routing for the `mcpp cache` family.
// Implementations live in mcpp.bmi_cache.maintenance.

export module mcpp.cli.cmd_cache;

import std;
import mcpplibs.cmdline;

namespace mcpp::cli {

export int cmd_cache_dir(const mcpplibs::cmdline::ParsedArgs& /*parsed*/);

export int cmd_cache_list(const mcpplibs::cmdline::ParsedArgs& parsed);

export int cmd_cache_info(const mcpplibs::cmdline::ParsedArgs& parsed);

export int cmd_cache_prune(const mcpplibs::cmdline::ParsedArgs& parsed);

// THE CACHE, THEN THE STORE (design 2026-11-22 §3.11). The store's payloads
// are collected by the provider, whose one implementation keeps what anything
// references; mcpp's part is its roots: with `--older-than`, the roots of
// payloads no build used for that long are removed first.
export int cmd_cache_gc(const mcpplibs::cmdline::ParsedArgs& parsed);

export int cmd_cache_clean(const mcpplibs::cmdline::ParsedArgs& parsed);

export int cmd_cache_verify(const mcpplibs::cmdline::ParsedArgs& /*parsed*/);

export int cmd_cache_stats(const mcpplibs::cmdline::ParsedArgs& parsed);

export int cmd_cache_explain(const mcpplibs::cmdline::ParsedArgs& parsed);

export int cmd_cache_dedup(const mcpplibs::cmdline::ParsedArgs& parsed);

export int cmd_cache_compress(const mcpplibs::cmdline::ParsedArgs& parsed);

} // namespace mcpp::cli

module :private;

import mcpplibs.mwrap.libc;
import mcpp.bmi_cache.maintenance;
import mcpp.config;
import mcpp.provider.roots;
import mcpp.ui;
import mcpp.wire;
import nlohmann.json;

namespace libc = mcpplibs::mwrap::libc::macros;

namespace mcpp::cli {

int cmd_cache_dir(const mcpplibs::cmdline::ParsedArgs& /*parsed*/) {
    return mcpp::bmi_cache::cache_dir();
}

namespace {

// A format a command cannot print, stated once for the commands that take `--format`.
bool unsupported_format_error(const std::string& format) {
    if (mcpp::wire::parse_format(format)) return false;
    std::println(libc::stderr(), "error: {}", mcpp::wire::unsupported_format(format));
    return true;
}

}  // namespace

int cmd_cache_list(const mcpplibs::cmdline::ParsedArgs& parsed) {
    const auto sort = parsed.option_or_empty("sort").value();
    if (!sort.empty() && sort != "size" && sort != "used" && sort != "package" && sort != "key") {
        mcpp::ui::error("bad --sort value '" + sort + "' (expected size | used | package | key)");
        return 2;
    }
    const auto kind = parsed.option_or_empty("kind").value();
    // `--format json` is enveloped; `--json` keeps the payload it shipped
    // with (`{root, entries}` at the top level, which this repo's own e2e
    // asserts). Spelling compatibility is not payload compatibility, and
    // wrapping the old spelling would break every consumer that already
    // reads it.
    if (auto f = parsed.value("format")) {
        if (unsupported_format_error(*f)) return 2;
        mcpp::wire::emit({
            .kind = "mcpp.cache",
            .data = mcpp::bmi_cache::cache_list_json(sort, kind),
        });
        return 0;
    }
    return mcpp::bmi_cache::cache_list(parsed.is_flag_set("json"), sort, kind);
}

int cmd_cache_info(const mcpplibs::cmdline::ParsedArgs& parsed) {
    std::string needle = parsed.positional(0);
    if (needle.empty()) {
        mcpp::ui::error("usage: mcpp cache info <pkg>@<ver>");
        return 2;
    }
    return mcpp::bmi_cache::cache_info(needle);
}

int cmd_cache_prune(const mcpplibs::cmdline::ParsedArgs& parsed) {
    return mcpp::bmi_cache::cache_prune(parsed.option_or_empty("older-than").value());
}

int cmd_cache_gc(const mcpplibs::cmdline::ParsedArgs& parsed) {
    const bool dryRun = parsed.is_flag_set("dry-run");
    const auto olderThan = parsed.option_or_empty("older-than").value();
    if (int rc = mcpp::bmi_cache::cache_gc(parsed.option_or_empty("max-size").value(), olderThan, dryRun); rc != 0)
        return rc;
    if (!olderThan.empty()) {
        const auto secs = mcpp::bmi_cache::parse_duration(olderThan).value_or(0);
        for (const auto& r : mcpp::provider::roots::expire(secs, dryRun))
            mcpp::ui::status(dryRun ? "Would release" : "Released",
                             std::format("the store's root {} (last used {})", r.name,
                                         mcpp::bmi_cache::age_text(r.lastUse)));
    }
    if (const auto left = mcpp::provider::roots::sweep(dryRun))
        mcpp::ui::status(dryRun ? "Would release" : "Released",
                         std::format("{} name(s) that interrupted builds left beside the store's roots", left));
    // Read only: a home whose provider was never set up has no store to
    // collect, and collecting is no reason to set one up.
    auto cfg = mcpp::config::load_or_init(/*quiet=*/true, {}, {}, mcpp::config::Initialization::ReadOnly);
    if (!cfg) {
        mcpp::ui::error(cfg.error().message);
        return 1;
    }
    // A home's roots before its first collection: without them, the provider
    // would remove every payload a build of this home uses.
    if (!cfg->reused && !mcpp::provider::roots::seed()) {
        mcpp::ui::error("the store is not collected: its roots could not be registered (see the warning above)");
        return 1;
    }
    return mcpp::config::collect_store(*cfg, dryRun);
}

int cmd_cache_clean(const mcpplibs::cmdline::ParsedArgs& parsed) {
    return mcpp::bmi_cache::cache_clean(parsed.is_flag_set("deps"),
                                        parsed.is_flag_set("std"),
                                        parsed.is_flag_set("tools"),
                                        parsed.is_flag_set("all"),
                                        parsed.is_flag_set("legacy"));
}

int cmd_cache_verify(const mcpplibs::cmdline::ParsedArgs& /*parsed*/) {
    return mcpp::bmi_cache::cache_verify();
}

int cmd_cache_stats(const mcpplibs::cmdline::ParsedArgs& parsed) {
    int top = 10;
    const std::string topArg = parsed.option_or_empty("top").value();
    if (!topArg.empty()) {
        try {
            std::size_t used = 0;
            top = std::stoi(topArg, &used);
            if (used != topArg.size() || top < 0) throw std::invalid_argument("top");
        } catch (...) {
            mcpp::ui::error("bad --top value '" + topArg + "' (expected a non-negative integer)");
            return 2;
        }
    }
    if (auto f = parsed.value("format")) {
        if (unsupported_format_error(*f)) return 2;
        auto stats = mcpp::bmi_cache::cache_stats_json(top);
        if (!stats) {
            mcpp::ui::error(stats.error());
            return 1;
        }
        mcpp::wire::emit({
            .kind = "mcpp.cache",
            .data = std::move(*stats),
        });
        return 0;
    }
    return mcpp::bmi_cache::cache_stats(parsed.is_flag_set("json"), top);
}

int cmd_cache_explain(const mcpplibs::cmdline::ParsedArgs& parsed) {
    const std::string needle = parsed.positional(0);
    if (needle.empty()) {
        mcpp::ui::error("usage: mcpp cache explain <key | pkg@ver>");
        return 2;
    }
    return mcpp::bmi_cache::cache_explain(needle);
}

int cmd_cache_dedup(const mcpplibs::cmdline::ParsedArgs& parsed) {
    return mcpp::bmi_cache::cache_dedup(parsed.is_flag_set("dry-run"));
}

int cmd_cache_compress(const mcpplibs::cmdline::ParsedArgs& parsed) {
    return mcpp::bmi_cache::cache_compress(parsed.option_or_empty("older-than").value(),
                                           parsed.is_flag_set("dry-run"));
}

} // namespace mcpp::cli

