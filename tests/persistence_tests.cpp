#include <sys/wait.h>
#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdio>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"

using Parents = ctdb::sql::create_table<"CREATE TABLE parents (id BIGINT PRIMARY KEY, text TEXT NOT NULL, enabled BOOLEAN NOT NULL, amount INTEGER NOT NULL)", 64>;
using Children = ctdb::sql::create_table<"CREATE TABLE children (id BIGINT PRIMARY KEY, parent BIGINT NOT NULL REFERENCES parents(id))">;
using Schema = ctdb::sql::catalog<Children, Parents>; // Child first tests deferred restore validation.
using DB = ctdb::persistent_database<Schema, 4, 400>;
unsigned failures{};
#define CHECK(...) do { if (!(__VA_ARGS__)) { ++failures; std::print(stderr, "line {}: {}\n", __LINE__,#__VA_ARGS__); } } while (false)
// Deterministic I/O faults at the persistence boundary.
int fail_sync = -1;
bool fail_write{}, short_write{}, interrupt_write{}, fail_rename{};
bool fail_read{}, short_read{}, interrupt_read{};
extern "C" ssize_t __real_pread(int, void*, size_t, off_t);
extern "C" ssize_t __wrap_pread(int fd, void* p, size_t n, off_t offset) {
    // Deliberately disturb the shared cursor; engine I/O must ignore it.
    if (::lseek(fd, 777, SEEK_SET) < 0) return -1;
    if (fail_read) { fail_read = false; errno = EIO; return -1; }
    if (interrupt_read) { interrupt_read = false; errno = EINTR; return -1; }
    return __real_pread(fd, p, short_read && n > 3 ? 3 : n, offset);
}
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd) {
    if (fail_sync == 0) { fail_sync = -1; errno = EIO; return -1; }
    if (fail_sync > 0) --fail_sync;
    return __real_fsync(fd);
}
extern "C" ssize_t __real_pwrite(int, void const*, size_t, off_t);
extern "C" ssize_t __wrap_pwrite(int fd, void const* p, size_t n, off_t offset) {
    // Deliberately disturb the shared cursor; engine I/O must ignore it.
    if (::lseek(fd, 777, SEEK_SET) < 0) return -1;
    if (fail_write) { fail_write = false; errno = ENOSPC; return -1; }
    if (interrupt_write) { interrupt_write = false; errno = EINTR; return -1; }
    return __real_pwrite(fd, p, short_write && n > 3 ? 3 : n, offset);
}
extern "C" int __real_renameat(int, char const*, int, char const*);
extern "C" int __wrap_renameat(int a, char const* b, int c, char const* d) {
    if (fail_rename) { fail_rename = false; errno = EIO; return -1; }
    return __real_renameat(a, b, c, d);
}
std::array<unsigned char, 65536> bytes{};
std::size_t read_file(char const* path) {
    int fd = ::open(path, O_RDONLY); CHECK(fd >= 0);
    auto n = ::read(fd, bytes.data(), bytes.size()); CHECK(n > 0); ::close(fd);
    return n > 0 ? n : 0;
}
void write_file(char const* path, std::size_t size, bool checksum = false) {
    if (checksum) {
        std::uint64_t hash = ctdb::detail::disk::basis;
        for (std::size_t i = 0; i < size - 8; ++i) ctdb::detail::disk::hash_byte(hash, bytes[i]);
        for (unsigned i = 0; i < 8; ++i) bytes[size - 8 + i] = hash >> (i * 8);
    }
    int fd = ::open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600); CHECK(fd >= 0);
    CHECK(::write(fd, bytes.data(), size) == static_cast<ssize_t>(size)); ::close(fd);
}
void verify(DB const& db) {
    CHECK(db.get_table<"parents">().size() == 2);
    CHECK(db.get_table<"children">().size() == 2);
    CHECK(db.get_table<"parents">().with_key(-1, [&](auto row) {
        CHECK(row.text == std::string_view("a\0b", 3)); CHECK(row.enabled); CHECK(row.amount == -2147483647 - 1);
    }));
    using Q = ctdb::sql::query<"SELECT c.id FROM children c JOIN parents p ON c.parent = p.id WHERE p.enabled = TRUE", Schema>;
    unsigned seen = 0;
    Q{}.for_each(db.view(), [&](auto) { ++seen; }); CHECK(seen == 1);
}
int main(int argc, char** argv) {
    if (argc == 3) { static DB reopened; CHECK(reopened.restore(argv[2])); verify(reopened); return failures ? 1 : 0; }
    char directory[] = "/dev/shm/ctdb-persistence-XXXXXX"; CHECK(::mkdtemp(directory));
    std::array<char, 256> path{}, bad{};
    CHECK(ctdb::detail::disk::c_string(path, {directory, "/data.ctdb"}));
    CHECK(ctdb::detail::disk::c_string(bad, {directory, "/bad.ctdb"}));
    static DB db, restored;
    {
        allocation_probe::scope allocations;
        CHECK(db.insert<"parents">({-1, std::string_view("a\0b", 3), true, -2147483647 - 1}));
        CHECK(db.insert<"parents">({2, "second", false, 2147483647}));
        CHECK(db.insert<"children">({1, -1})); CHECK(db.insert<"children">({2, 2}));
        short_write = true; interrupt_write = true;
        CHECK(db.checkpoint(path.data())); short_write = false;
        short_read = true; interrupt_read = true;
        CHECK(restored.restore(path.data())); short_read = false; verify(restored);
        CHECK(restored.erase<"parents">(-1).error() == ctdb::error::referenced_row);
        CHECK(restored.replace<"parents">(2, {2, "unsaved", true, 0}));
        CHECK(restored.restore(path.data())); verify(restored);
        CHECK(restored.restore("/no-such-ctdb-directory/data").error() == ctdb::storage_error::io);
        CHECK(restored.checkpoint("").error() == ctdb::storage_error::invalid_path);
        restored.get_table<"parents">().for_each([&](auto) {
            CHECK(restored.restore(path.data()).error() == ctdb::storage_error::readers_active);
            CHECK(restored.checkpoint(path.data()).error() == ctdb::storage_error::readers_active);
        });
        // Failed writes/sync/rename retain the previous checkpoint.
        CHECK(db.replace<"parents">(2, {2, "changed", true, 0}));
        fail_write = true; CHECK(db.checkpoint(path.data()).error() == ctdb::storage_error::io);
        fail_sync = 0; CHECK(db.checkpoint(path.data()).error() == ctdb::storage_error::io);
        fail_rename = true; CHECK(db.checkpoint(path.data()).error() == ctdb::storage_error::io);
        CHECK(restored.restore(path.data())); verify(restored);
        CHECK(db.replace<"parents">(2, {2, "second", false, 2147483647}));
        fail_sync = 1;
        CHECK(db.checkpoint(path.data()).error() == ctdb::storage_error::durability_uncertain);
        CHECK(db.checkpoint(path.data()));
        fail_read = true; CHECK(restored.restore(path.data()).error() == ctdb::storage_error::io);
        verify(restored);
        // Truncation, corruption, appended garbage and structurally valid bad constraints.
        auto size = read_file(path.data());
        for (auto length : {std::size_t(0), std::size_t(20), size - 1}) {
            write_file(bad.data(), length); CHECK(!restored.restore(bad.data())); verify(restored);
        }
        bytes[size] = 7; write_file(bad.data(), size + 1); CHECK(!restored.restore(bad.data()));
        read_file(path.data()); bytes[size - 1] ^= 1; write_file(bad.data(), size); CHECK(!restored.restore(bad.data()));
        read_file(path.data()); bytes[0] ^= 1; write_file(bad.data(), size); CHECK(restored.restore(bad.data()).error() == ctdb::storage_error::invalid_format);
        read_file(path.data()); bytes[16] ^= 1; write_file(bad.data(), size); CHECK(restored.restore(bad.data()).error() == ctdb::storage_error::schema_mismatch);
        read_file(path.data()); bytes[56] = 1; write_file(bad.data(), size, true); CHECK(restored.restore(bad.data()).error() == ctdb::storage_error::constraint_violation);
        read_file(path.data()); for (unsigned i = 0; i < 8; ++i) bytes[48 + i] = 0;
        write_file(bad.data(), size, true); CHECK(restored.restore(bad.data()).error() == ctdb::storage_error::constraint_violation);
        read_file(path.data()); bytes[88] = 65; write_file(bad.data(), size, true);
        CHECK(restored.restore(bad.data()).error() == ctdb::storage_error::corrupt_data);
        read_file(path.data()); bytes[99] = 2; write_file(bad.data(), size, true);
        CHECK(restored.restore(bad.data()).error() == ctdb::storage_error::corrupt_data);
        verify(restored);
        ctdb::persistent_database<Schema, 1, 2> small;
        CHECK(small.restore(path.data()).error() == ctdb::storage_error::capacity);
        using Nodes = ctdb::sql::create_table<"CREATE TABLE nodes (id BIGINT PRIMARY KEY, parent BIGINT NOT NULL REFERENCES nodes(id))">;
        ctdb::persistent_database<ctdb::sql::catalog<Nodes>, 3> cycle;
        CHECK(cycle.checkpoint(bad.data())); CHECK(cycle.restore(bad.data()));
        CHECK(cycle.insert<"nodes">({1, 1})); CHECK(cycle.insert<"nodes">({2, 1}));
        CHECK(cycle.replace<"nodes">(1, {1, 2}));
        CHECK(cycle.checkpoint(bad.data())); CHECK(cycle.restore(bad.data()));
        CHECK(cycle.erase<"nodes">(1).error() == ctdb::error::referenced_row);
        // Force buffered I/O across multiple blocks; indexes rebuilt after tombstones.
        for (int i = 3; i < 390; ++i) CHECK(db.insert<"parents">({i, "abcdefghijklmnopqrstuvwxyz0123456789", true, i}));
        CHECK(db.erase<"parents">(10)); CHECK(db.checkpoint(bad.data())); CHECK(restored.restore(bad.data()));
        CHECK(restored.get_table<"parents">().size() == 388);
        CHECK(!restored.get_table<"parents">().contains(10));
        CHECK(restored.get_table<"parents">().contains(389));
    }
    CHECK(allocation_probe::observed.cpp_allocations == 0);
    CHECK(allocation_probe::observed.c_allocations == 0);
    CHECK(allocation_probe::observed.deallocations == 0);
    // Fresh process, no inherited C++ table objects after exec.
    auto child = ::fork(); CHECK(child >= 0);
    if (child == 0) { ::execl(argv[0], argv[0], "--restore", path.data(), nullptr); ::_exit(127); }
    int status{}; CHECK(::waitpid(child, &status, 0) == child); CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    ::unlink(path.data()); ::unlink(bad.data()); CHECK(::rmdir(directory) == 0);
    std::print("Persistence: new={} C allocation={} free/delete={}; {}\n", allocation_probe::observed.cpp_allocations,allocation_probe::observed.c_allocations,allocation_probe::observed.deallocations,failures ? "FAILED" : "passed");
    return failures ? 1 : 0;
}
