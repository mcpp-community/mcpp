// The command line a Windows host starts a program with.
module mcpp.build.command_line;

import std;

namespace mcpp::build::command_line {

// CreateProcess and cmd.exe take 32 767 characters, the program's name included;
// the rest is room for what the caller adds before the words.
std::size_t host_line_limit() { return 30000; }

}  // namespace mcpp::build::command_line
