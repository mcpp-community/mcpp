// The lock every release of mcpp takes on Linux and macOS: flock(2).
module;
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

module mcpp.home.files;

import std;

namespace mcpp::home::native {

namespace {
// What to do about a file that cannot be locked, by the system's reason.
std::string remedy_for(int err, const std::filesystem::path& file) {
    const auto dir = file.parent_path().string();
    switch (err) {
    case EACCES: case EPERM:
        return std::format("this user cannot create or write files in {}: give it write access, or point "
                           "MCPP_HOME (or the project) at a directory it owns", dir);
    case EROFS:
        return std::format("{} is on a read-only file system: point MCPP_HOME (or the project) at a "
                           "writable directory", dir);
    case ENOLCK: case EINVAL: case EOPNOTSUPP:
        return std::format("the file system of {} does not support file locks: point MCPP_HOME (or the "
                           "project) at a directory on a local file system", dir);
    case EMFILE: case ENFILE:
        return "the process has no file descriptor left: raise the limit (`ulimit -n`) or run fewer jobs";
    default:
        return std::format("check that {} exists and this user can write it", dir);
    }
}
}  // namespace

Attempt lock_file(const std::filesystem::path& file, bool shared) {
    const int fd = ::open(file.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0644);
    if (fd < 0) {
        const int err = errno;
        return {.reason = std::strerror(err), .remedy = remedy_for(err, file)};
    }
    if (::flock(fd, (shared ? LOCK_SH : LOCK_EX) | LOCK_NB) != 0) {
        const int err = errno;
        ::close(fd);
        // EWOULDBLOCK is the one answer that means another process holds it.
        if (err == EWOULDBLOCK || err == EAGAIN) return {.held = true};
        if (err == EINTR) return {.transient = true, .reason = std::strerror(err)};
        return {.reason = std::strerror(err), .remedy = remedy_for(err, file)};
    }
    return {.handle = fd};
}

void unlock_file(std::intptr_t handle) {
    ::flock(static_cast<int>(handle), LOCK_UN);
    ::close(static_cast<int>(handle));
}

std::string holder_listing(const std::filesystem::path& file) {
    return std::format("lsof {}", file.string());
}

}  // namespace mcpp::home::native
