// mcpp — Modular C++ Package Manager & Build Tool
// Entry point — delegates to mcpp.cli command dispatch.

import std;
import mcpp.cli;
import mcpp.ui;
import mcpp.home;
import mcpp.run;
import mcpplibs.os.platform;
import libxlings.worker;

int main(int argc, char* argv[]) {
    // The registry's library starts this program again as the worker of a fenced hook (design
    // 2026-12-18 §5.4, D8): such a start is the library's, before anything of mcpp's runs.
    if (libxlings::worker::claims(argc, argv)) return libxlings::worker::run(argc, argv);

    // Before anything is started or written: the requests to end are taken
    // over by the watcher that ends mcpp in order (design 2026-10-26 §25.5).
    mcpp::run::install();

    // Line-buffer stdout even when it is not a TTY.
    //
    // Without this, progress output is block-buffered and the block SIZE is
    // whatever the platform's libc picked — which is not the same number
    // anywhere: musl (the Linux release linkage) hardcodes BUFSIZ = 1024 and
    // ignores st_blksize, Apple libc takes st_blksize, which for a pipe is
    // 65536, and MSVCRT uses 4096. Measured on one 97-member workspace: the
    // same ~13 KB of status output flushed 13 times on Linux and ZERO times on
    // macOS, so the macOS CI log showed only the test binaries' own output (they
    // are separate processes and flush at their own exit) and not one line of
    // mcpp's. When that run was then killed by the job timeout, the whole buffer
    // went with it — a 45-minute step with no attributable output at all.
    //
    // Lives in mcpp.ui because a non-module TU may not open a global module
    // fragment for <cstdio> (Clang rejects `module;` here; GCC accepted it).
    // ui::flush() covers the same ground for the ui layer on Windows, where
    // MSVCRT silently treats _IOLBF as _IOFBF.
    mcpp::ui::set_line_buffered();
    // The status line's clock and `Finished` count from here (build progress
    // design 2026-09-29, §4.4), and every line, mcpp.log's verbose records
    // included, is written through mcpp.ui from the first one on.
    mcpp::ui::mark_command_start();
    mcpp::ui::init();

    int rc;
    try {
        rc = mcpp::cli::run(argc, argv);
    } catch (const mcpp::home::Error& e) {
        mcpp::ui::error(e.what());
        rc = 4;
    } catch (const std::system_error& e) {
        // A print to a standard output whose reader is gone: mcpp ends as the
        // system ends such a program, in the order an interrupt does (design
        // 2026-10-26 §25.5). libc++ throws `ferror`'s value as the code, so the
        // stream is asked (the release form said "internal: unhandled exception"
        // of `mcpp cache list | head`). Where the system has no such ending, the
        // command says why it ends: it is no defect of mcpp.
        if (e.code() == std::errc::broken_pipe || mcpp::ui::output_closed()) {
            mcpp::run::end_for_closed_output();
            mcpp::ui::error("the reader of mcpp's standard output has ended");
            rc = 1;
        } else {
            mcpp::ui::error(std::format("internal: unhandled exception: {}", e.what()));
            rc = 70;
        }
    } catch (const std::exception& e) {
        // Last-resort boundary: without it an escaped exception is
        // std::terminate — on Windows a silent 0xC0000409 that git-bash
        // reports as a bare exit 127 (mcpp#230 wore that mask). Name the
        // real error and exit with a recognizable internal-error code.
        mcpp::ui::error(std::format("internal: unhandled exception: {}", e.what()));
        rc = 70;   // EX_SOFTWARE
    } catch (...) {
        mcpp::ui::error("internal: unhandled non-standard exception");
        rc = 70;
    }
    // A command that returned early, on an error, may have left its live
    // region on the screen; the shell's prompt must not follow it on the
    // status line.
    mcpp::ui::close_region();
    if (mcpp::ui::output_closed()) mcpp::run::end_for_closed_output();
    // A request to end that the command ran into ends mcpp as it asks; the
    // watcher may still be ending it, and the command's status is not the one
    // a shell is owed.
    mcpp::run::end_if_requested();
    // With statically linked libc++ (the macOS release linkage since
    // 0.0.50), static destruction can SIGABRT on exit — same issue xlings
    // guards against. A CLI tool needs no destructor-based cleanup; skip
    // static dtors entirely. _Exit bypasses atexit handlers too, so flush
    // the standard streams explicitly first.
    if (mcpplibs::os::host() == mcpplibs::os::platform::macos) {
        std::cout.flush();
        std::cerr.flush();
        std::_Exit(rc);
    }
    return rc;
}
