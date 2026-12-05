// The lock every release of mcpp takes on Windows: LockFileEx on the first byte.
module;
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

module mcpp.home.files;

import std;

namespace mcpp::home::native {

namespace {
std::string system_text(DWORD err) {
    char* text = nullptr;
    const DWORD n = FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                   FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, err, 0,
                                   reinterpret_cast<char*>(&text), 0, nullptr);
    std::string out = n && text ? std::string(text, n) : std::format("system error {}", err);
    if (text) LocalFree(text);
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r' || out.back() == '.')) out.pop_back();
    return out;
}
std::string remedy_for(DWORD err, const std::filesystem::path& file) {
    const auto dir = file.parent_path().string();
    switch (err) {
    case ERROR_ACCESS_DENIED:
        return std::format("this user cannot create or write files in {}: give it write access, or point "
                           "MCPP_HOME (or the project) at a directory it owns", dir);
    case ERROR_WRITE_PROTECT:
        return std::format("{} is on a read-only volume: point MCPP_HOME (or the project) at a writable "
                           "directory", dir);
    case ERROR_NOT_SUPPORTED: case ERROR_INVALID_FUNCTION:
        return std::format("the file system of {} does not support file locks: point MCPP_HOME (or the "
                           "project) at a directory on a local volume", dir);
    case ERROR_TOO_MANY_OPEN_FILES:
        return "the process has no handle left: run fewer jobs";
    default:
        return std::format("check that {} exists and this user can write it", dir);
    }
}
}  // namespace

Attempt lock_file(const std::filesystem::path& file, bool shared) {
    HANDLE h = CreateFileW(file.wstring().c_str(), GENERIC_READ | GENERIC_WRITE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        // Refused for a moment while another program renames over the file or
        // a scanner holds it: retried by the caller, as a read is.
        const bool transient = err == ERROR_SHARING_VIOLATION || err == ERROR_ACCESS_DENIED;
        return {.transient = transient, .reason = system_text(err), .remedy = remedy_for(err, file)};
    }
    OVERLAPPED ov = {};
    const DWORD flags = (shared ? 0 : LOCKFILE_EXCLUSIVE_LOCK) | LOCKFILE_FAIL_IMMEDIATELY;
    if (!LockFileEx(h, flags, 0, 1, 0, &ov)) {
        const DWORD err = GetLastError();
        CloseHandle(h);
        // The answers that mean another process holds the byte.
        if (err == ERROR_LOCK_VIOLATION || err == ERROR_IO_PENDING) return {.held = true};
        return {.reason = system_text(err), .remedy = remedy_for(err, file)};
    }
    return {.handle = reinterpret_cast<std::intptr_t>(h)};
}

void unlock_file(std::intptr_t handle) {
    OVERLAPPED ov = {};
    UnlockFileEx(reinterpret_cast<HANDLE>(handle), 0, 1, 0, &ov);
    CloseHandle(reinterpret_cast<HANDLE>(handle));
}

std::string holder_listing(const std::filesystem::path& file) {
    return std::format("handle.exe {} (Sysinternals), or Resource Monitor's \"Associated Handles\"",
                       file.string());
}

}  // namespace mcpp::home::native
