#include <dirent.h>
#include <sys/wait.h>
#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdio>
#include <cstdlib>
#endif
#include <ctdb/storage_api.hpp>
#include "allocation_probe.hpp"
using Nodes = ctdb::sql::create_table<"CREATE TABLE nodes (id BIGINT PRIMARY KEY, parent BIGINT NOT NULL REFERENCES nodes(id), text TEXT NOT NULL)", 64>;
using Schema = ctdb::sql::catalog<Nodes>;
using DB = ctdb::transactional_database<Schema, 128, 400>;
unsigned failures{};
#define CHECK(...) do { if (!(__VA_ARGS__)) { ++failures; std::print(stderr, "line {}: {}\n", __LINE__,#__VA_ARGS__); } } while (false)
bool fail_write{}, fail_rename{};
int fail_sync_after = -1, crash_sync_after = -1;
int crash_rename{};
DB* compact_before_lock{};
extern "C" int __real_flock(int, int);
extern "C" int __wrap_flock(int fd, int operation) {
    if (compact_before_lock) { auto* db = compact_before_lock; compact_before_lock = nullptr; CHECK(db->compact()); }
    return __real_flock(fd, operation);
}
extern "C" ssize_t __real_pwrite(int, void const*, size_t, off_t);
extern "C" ssize_t __wrap_pwrite(int fd, void const* p, size_t n, off_t offset) {
    // Deliberately disturb the shared cursor; engine I/O must ignore it.
    if (::lseek(fd, 777, SEEK_SET) < 0) return -1;
    if (fail_write) { fail_write = false; errno = ENOSPC; return -1; }
    return __real_pwrite(fd, p, n, offset);
}
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd) {
    if (fail_sync_after == 0) { fail_sync_after = -1; errno = EIO; return -1; }
    if (fail_sync_after > 0) --fail_sync_after;
    auto result = __real_fsync(fd);
    if (crash_sync_after == 0) ::_exit(result == 0 ? 71 : 99);
    if (crash_sync_after > 0) --crash_sync_after;
    return result;
}
extern "C" int __real_renameat(int, char const*, int, char const*);
extern "C" int __wrap_renameat(int a, char const* b, int c, char const* d) {
    if (fail_rename) { fail_rename = false; errno = EIO; return -1; }
    if (crash_rename == 1) ::_exit(72);
    auto result = __real_renameat(a, b, c, d);
    if (crash_rename == 2) ::_exit(result == 0 ? 73 : 99);
    return result;
}
off_t size(char const* path) { struct stat s{}; CHECK(::stat(path, &s) == 0); return s.st_size; }
void verify(DB const& db) {
    CHECK(db.get_table<"nodes">().size() == 300);
    CHECK(db.get_table<"nodes">().with_key(1, [](auto row) { CHECK(row.parent == 2); CHECK(row.text == "latest"); }));
    CHECK(db.get_table<"nodes">().with_key(2, [](auto row) { CHECK(row.parent == 1); }));
}
int main(int argc, char** argv) {
    if (argc == 3) {
        static DB child; CHECK(child.open(argv[2])); verify(child);
        std::string_view mode = argv[1];
        if (mode == "verify") return failures ? 1 : 0;
        if (mode == "file_sync") crash_sync_after = 0;
        if (mode == "before_rename") crash_rename = 1;
        if (mode == "after_rename") crash_rename = 2;
        if (mode == "directory_sync") crash_sync_after = 1;
        (void)child.compact(); return 99;
    }
    char directory[] = "/dev/shm/ctdb-compaction-XXXXXX"; CHECK(::mkdtemp(directory));
    std::array<char, 256> path{}, bad{};
    CHECK(ctdb::detail::disk::c_string(path, {directory, "/main.wal"}));
    CHECK(ctdb::detail::disk::c_string(bad, {directory, "/cut.wal"}));
    static DB db, other;
    {
        allocation_probe::scope measured;
        CHECK(db.compact().error() == ctdb::storage_error::not_open);
        CHECK(db.create(path.data())); CHECK(db.compact()); CHECK(db.close()); CHECK(db.open(path.data()));
        CHECK(db.committed_sequence() == 0); CHECK(db.get_table<"nodes">().size() == 0);
        for (int i = 1; i <= 300; ++i) {
            CHECK(db.begin()); CHECK(db.insert<"nodes">({i, i == 1 ? 1 : i - 1, "abcdefghijklmnopqrstuvwxyz0123456789"})); CHECK(db.commit());
        }
        CHECK(db.begin()); CHECK(db.replace<"nodes">(1, {1, 2, "latest"})); CHECK(db.commit());
        auto sequence = db.committed_sequence(); auto before = size(path.data());
        CHECK(db.begin()); CHECK(db.compact().error() == ctdb::storage_error::transaction_active); CHECK(db.rollback());
        db.get_table<"nodes">().with_key(1, [&](auto) { CHECK(db.compact().error() == ctdb::storage_error::readers_active); });
        fail_write = true; CHECK(db.compact().error() == ctdb::storage_error::io); CHECK(size(path.data()) == before);
        fail_sync_after = 0; CHECK(db.compact().error() == ctdb::storage_error::io); CHECK(size(path.data()) == before);
        fail_rename = true; CHECK(db.compact().error() == ctdb::storage_error::io); CHECK(size(path.data()) == before);
        CHECK(!db.needs_recovery());
        CHECK(db.compact()); CHECK(size(path.data()) < before); CHECK(db.committed_sequence() == sequence);
        verify(db); CHECK(other.open(path.data()).error() == ctdb::storage_error::locked);
        // Simulate an opener paused after opening the old file, before taking its lock.
        compact_before_lock = &db;
        CHECK(other.open(path.data()).error() == ctdb::storage_error::io);
        CHECK(other.open(path.data()).error() == ctdb::storage_error::locked);
        CHECK(db.close()); CHECK(db.open(path.data())); verify(db); CHECK(db.committed_sequence() == sequence);
        CHECK(db.begin()); CHECK(db.replace<"nodes">(1, {1, 2, "latest"})); CHECK(db.commit());
        CHECK(db.committed_sequence() == sequence + 1); CHECK(db.close()); CHECK(db.open(path.data())); verify(db);
        fail_sync_after = 1; CHECK(db.compact().error() == ctdb::storage_error::durability_uncertain);
        CHECK(db.needs_recovery()); CHECK(db.begin().error() == ctdb::storage_error::recovery_required);
        CHECK(db.compact().error() == ctdb::storage_error::recovery_required);
        CHECK(other.open(path.data()).error() == ctdb::storage_error::locked);
        CHECK(db.close()); CHECK(db.open(path.data())); verify(db); CHECK(db.committed_sequence() == sequence + 1);
        CHECK(db.close());
    }
    CHECK(allocation_probe::observed.cpp_allocations == 0 && allocation_probe::observed.c_allocations == 0 && allocation_probe::observed.deallocations == 0);
    for (auto mode : {"file_sync", "before_rename", "after_rename", "directory_sync", "verify"}) {
        auto pid = ::fork(); CHECK(pid >= 0);
        if (pid == 0) { ::execl(argv[0], argv[0], mode, path.data(), nullptr); ::_exit(99); }
        int status{}; CHECK(::waitpid(pid, &status, 0) == pid);
        int expected = std::string_view(mode) == "verify" ? 0 : std::string_view(mode) == "before_rename" ? 72 : std::string_view(mode) == "after_rename" ? 73 : 71;
        CHECK(WIFEXITED(status) && WEXITSTATUS(status) == expected);
        CHECK(db.open(path.data())); verify(db); CHECK(db.close());
    }
    // A compacted base is indispensable: truncation/corruption must never turn it into an empty WAL.
    std::array<unsigned char, 32768> data{};
    int fd = ::open(path.data(), O_RDONLY); CHECK(fd >= 0); auto n = ::read(fd, data.data(), data.size()); ::close(fd);
    CHECK(n > 128 && n < static_cast<ssize_t>(data.size()));
    for (auto prefix : {ssize_t(0), ssize_t(32), ssize_t(49), n - 1}) {
        fd = ::open(bad.data(), O_WRONLY | O_CREAT | O_TRUNC, 0600); CHECK(fd >= 0);
        CHECK(::write(fd, data.data(), prefix) == prefix); ::close(fd);
        CHECK(!db.open(bad.data())); verify(db); CHECK(size(bad.data()) == prefix);
    }
    data[70] ^= 1;
    fd = ::open(bad.data(), O_WRONLY | O_TRUNC); CHECK(fd >= 0); CHECK(::write(fd, data.data(), n) == n); ::close(fd);
    CHECK(!db.open(bad.data())); verify(db);
    // Crash-before-publication can leave temporary files. Remove only this isolated test directory's files.
    auto* entries = ::opendir(directory); CHECK(entries);
    while (auto* entry = ::readdir(entries)) {
        if (std::string_view(entry->d_name) == "." || std::string_view(entry->d_name) == "..") continue;
        CHECK(::unlinkat(::dirfd(entries), entry->d_name, 0) == 0);
    }
    ::closedir(entries); CHECK(::rmdir(directory) == 0);
    std::print("WAL compaction: zero measured allocations; {}\n", failures ? "FAILED" : "passed");
    return failures ? 1 : 0;
}
