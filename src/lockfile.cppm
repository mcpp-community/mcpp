// mcpp.lockfile — backward-compat shim. The implementation has moved
// to `mcpp.pm.lock_io` as part of the package-management subsystem
// refactor (PR-R2 in
// `.agents/docs/2026-05-08-pm-subsystem-architecture.md`).
//
// All existing callers continue to use `mcpp::lockfile::Lockfile`,
// `mcpp::lockfile::load`, etc. — the aliases below resolve those to
// the new `mcpp::pm` types. Once `cli.cppm` migrates to `mcpp::pm::`
// directly this shim can be deleted.

export module mcpp.lockfile;

import std;
export import mcpp.pm.lock_io;

export namespace mcpp::lockfile {

using LockedIndex   = mcpp::pm::LockedIndex;
using LockedPackage = mcpp::pm::LockedPackage;
using LockedTarget  = mcpp::pm::LockedTarget;
using LockedToolchain = mcpp::pm::LockedToolchain;
using Lockfile      = mcpp::pm::Lockfile;
using LockError     = mcpp::pm::LockError;

std::expected<Lockfile, LockError>
load(const std::filesystem::path& path);

std::expected<void, LockError>
write(const Lockfile& lock, const std::filesystem::path& path);

std::string serialize(const Lockfile& lock);
std::string compute_hash(const Lockfile& lock);

std::string index_package_digest(std::string_view indexNamespace,
                                        std::string_view name,
                                        std::string_view version);

} // namespace mcpp::lockfile

module :private;

namespace mcpp::lockfile {

std::expected<Lockfile, LockError>
load(const std::filesystem::path& path) {
    return mcpp::pm::load(path);
}

std::expected<void, LockError>
write(const Lockfile& lock, const std::filesystem::path& path) {
    return mcpp::pm::write(lock, path);
}

std::string serialize(const Lockfile& lock)    { return mcpp::pm::serialize(lock); }

std::string compute_hash(const Lockfile& lock) { return mcpp::pm::compute_hash(lock); }

std::string index_package_digest(std::string_view indexNamespace,
                                        std::string_view name,
                                        std::string_view version) {
    return mcpp::pm::index_package_digest(indexNamespace, name, version);
}

} // namespace mcpp::lockfile

