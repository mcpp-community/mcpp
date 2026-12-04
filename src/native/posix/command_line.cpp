// The command line a POSIX host starts a program with.
module mcpp.build.command_line;

import std;

namespace mcpp::build::command_line {

// One argument may hold at most 128 KiB (MAX_ARG_STRLEN on Linux); the list as a
// whole takes far more, so a batch of this size leaves room for the environment.
std::size_t host_line_limit() { return 131072; }

}  // namespace mcpp::build::command_line
