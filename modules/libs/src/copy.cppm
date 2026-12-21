// mcpp.libs.copy -- the engine's copies, through mcpplibs.os (design 2026-12-21 D4).
//
// A copy keeps whether the file may be started and replaces an existing file by a
// rename (mcpplibs.os 0.4.19 `fs::copy_file`). The standard library's copy carries a
// POSIX mode, which the released ok image does not keep: a packed loader could not be
// started there, and a copy over a previous package failed with ENOSYS (mcpp#1113).
// The engine copies and marks programs through here; `.github/tools/check_host_calls.sh`
// refuses the standard library's copies and mode edits elsewhere. The condition is a
// std::error_code because the callers report one beside the paths they name.
export module mcpp.libs.copy;

import std;

export namespace mcpp::libs::copy {

// `from' onto `to', replacing what is there by a rename; `to''s time is the copy's.
std::error_code file(const std::filesystem::path& from, const std::filesystem::path& to);

// `from''s entries beneath `to', which is made when absent: directories made, files
// copied as `file' copies them, links made again (`followLinks' false) or followed.
std::error_code tree(const std::filesystem::path& from, const std::filesystem::path& to,
                     bool followLinks = false);

// A file the engine placed, made one that may be started where the volume records it
// (elsewhere nothing to do). A mode word is not what the image's C library sets: a
// `permissions' call that replaces the mode with 0755 is refused there (ENOSYS).
std::error_code mark_executable(const std::filesystem::path& file);

} // namespace mcpp::libs::copy

module :private;

import mcpplibs.os.error;
import mcpplibs.os.fs;

namespace mcpp::libs::copy {

namespace {
std::error_code code_of(const mcpplibs::os::error& e) {
    using mcpplibs::os::errc;
    switch (e.code) {
    case errc::not_found:     return std::make_error_code(std::errc::no_such_file_or_directory);
    case errc::exists:        return std::make_error_code(std::errc::file_exists);
    case errc::permission:    return std::make_error_code(std::errc::permission_denied);
    case errc::is_directory:  return std::make_error_code(std::errc::is_a_directory);
    case errc::not_directory: return std::make_error_code(std::errc::not_a_directory);
    case errc::no_space:      return std::make_error_code(std::errc::no_space_on_device);
    case errc::not_supported: return std::make_error_code(std::errc::not_supported);
    case errc::invalid:       return std::make_error_code(std::errc::invalid_argument);
    default:                  return std::make_error_code(std::errc::io_error);
    }
}
} // namespace

std::error_code file(const std::filesystem::path& from, const std::filesystem::path& to) {
    const auto copied = mcpplibs::os::fs::copy_file(from, to);
    return copied ? std::error_code{} : code_of(copied.error());
}

std::error_code tree(const std::filesystem::path& from, const std::filesystem::path& to, bool followLinks) {
    const auto copied = mcpplibs::os::fs::copy_tree(from, to, { .replace = true, .follow_links = followLinks });
    return copied ? std::error_code{} : code_of(copied.error());
}

std::error_code mark_executable(const std::filesystem::path& file) {
    const auto marked = mcpplibs::os::fs::set_executable(file, true);
    if (marked || marked.error().code == mcpplibs::os::errc::not_supported) return {};
    return code_of(marked.error());
}

} // namespace mcpp::libs::copy
