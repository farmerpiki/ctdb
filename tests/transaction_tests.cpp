#include <sys/wait.h>
#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdio>
#include <cstdlib>
#endif
#include <ctdb/storage_api.hpp>
#include "allocation_probe.hpp"

using Parents = ctdb::sql::create_table<"CREATE TABLE parents (id BIGINT PRIMARY KEY, name TEXT NOT NULL)", 64>;
using Children = ctdb::sql::create_table<"CREATE TABLE children (id BIGINT PRIMARY KEY, parent BIGINT NOT NULL REFERENCES parents(id))">;
using Schema = ctdb::sql::catalog<Parents, Children>;
using DB = ctdb::transactional_database<Schema, 32768, 400, 8>;
using Count = ctdb::sql::query<"SELECT COUNT(*) AS n FROM parents", Schema>;
unsigned failures{};
#define CHECK(...) do { if (!(__VA_ARGS__)) { ++failures; std::print(stderr, "line {}: {}\n", __LINE__,#__VA_ARGS__); } } while (false)
bool fail_sync{}, fail_read{}, interrupt_read{}, short_read{}, short_write{}, interrupt_write{}, die_sync{};
int fail_sync_after = -1;
unsigned sync_calls{};
int write_budget = -1;
int die_write = -1;
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd) {
    ++sync_calls;
    if (fail_sync_after == 0) { fail_sync_after = -1; errno = EIO; return -1; }
    if (fail_sync_after > 0) --fail_sync_after;
    if (fail_sync) { fail_sync = false; errno = EIO; return -1; }
    int result = __real_fsync(fd);
    if (die_sync) ::_exit(result == 0 ? 73 : 74);
    return result;
}
extern "C" ssize_t __real_pwrite(int, void const*, size_t, off_t);
extern "C" ssize_t __wrap_pwrite(int fd, void const* p, size_t n, off_t offset) {
    // Deliberately disturb the shared cursor; engine I/O must ignore it.
    if (::lseek(fd, 777, SEEK_SET) < 0) return -1;
    if (die_write >= 0) { (void)__real_pwrite(fd, p, std::min(n, static_cast<size_t>(die_write)), offset); ::_exit(72); }
    if (interrupt_write) { interrupt_write = false; errno = EINTR; return -1; }
    if (write_budget == 0) { write_budget = -1; errno = ENOSPC; return -1; }
    if (write_budget > 0) n = std::min(n, static_cast<size_t>(write_budget));
    auto written = __real_pwrite(fd, p, short_write ? std::min(n, size_t(3)) : n, offset);
    if (written > 0 && write_budget > 0) write_budget -= written;
    return written;
}
extern "C" ssize_t __real_pread(int, void*, size_t, off_t);
extern "C" ssize_t __wrap_pread(int fd, void* p, size_t n, off_t offset) {
    // Deliberately disturb the shared cursor; engine I/O must ignore it.
    if (::lseek(fd, 777, SEEK_SET) < 0) return -1;
    if (fail_read) { fail_read = false; errno = EIO; return -1; }
    if (interrupt_read) { interrupt_read = false; errno = EINTR; return -1; }
    return __real_pread(fd, p, short_read ? std::min(n, size_t(3)) : n, offset);
}
std::int64_t count(auto const& view) {
    std::int64_t n = -1;
    CHECK(Count{}.execute(view, [&](auto row) { n = row.n; })); return n;
}
off_t file_size(char const* path) { struct stat s{}; CHECK(::stat(path, &s) == 0); return s.st_size; }
void child_process(char const* executable, char const* mode, char const* path, int expected) {
    auto pid = ::fork(); CHECK(pid >= 0);
    if (pid == 0) { ::execl(executable, executable, mode, path, nullptr); ::_exit(127); }
    int status{}; CHECK(::waitpid(pid, &status, 0) == pid);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == expected);
}
void zero_edit_rollback(char const* path) {
    ctdb::transactional_database<Schema, 4096, 8, 8> db;
    CHECK(db.create(path)); CHECK(db.begin());
    CHECK(db.insert<"parents">({11, "removed"}));
    CHECK(db.insert<"parents">({12, "retained"})); CHECK(db.commit());
    CHECK(db.begin()); CHECK(db.erase<"parents">(11)); CHECK(db.commit());
    auto address = [&] {
        char const* result{};
        CHECK(db.get_table<"parents">().with_key(12, [&](auto row) { result = row.name.data(); }));
        return result;
    };
    auto reject = [&](auto attempt) {
        CHECK(db.begin()); auto const before = address();
        attempt(); CHECK(db.transaction_bytes() == 0); CHECK(db.rollback());
        CHECK(db.begin()); CHECK(address() == before); CHECK(db.rollback());
    };
    // Cloning compacts the survivor into the earlier hole. Comparing its inline
    // storage address detects that work deterministically, without a timing test.
    reject([] {});
    reject([&] { CHECK(db.insert<"parents">({12, "duplicate"}).error() == ctdb::error::duplicate_key); });
    reject([&] { CHECK(db.replace<"parents">(99, {99, "missing"}).error() == ctdb::error::not_found); });
    reject([&] { CHECK(db.insert<"children">({11, 99}).error() == ctdb::error::foreign_key_violation); });
    CHECK(db.begin()); CHECK(db.replace<"parents">(12, {12, "edited"}));
    CHECK(db.transaction_bytes() != 0); CHECK(db.rollback());
    CHECK(db.get_table<"parents">().with_key(12, [](auto row) { CHECK(row.name == "retained"); }));
    CHECK(db.close()); CHECK(::unlink(path) == 0);
    ctdb::transactional_database<Schema, 17, 8, 8> tiny;
    CHECK(tiny.create(path)); CHECK(tiny.begin());
    CHECK(tiny.insert<"parents">({1, "first"}).error() == ctdb::error::transaction_capacity);
    CHECK(tiny.transaction_bytes() == 0); CHECK(tiny.rollback());
    CHECK(tiny.begin()); CHECK(tiny.commit()); CHECK(count(tiny.view()) == 0);
    CHECK(tiny.close()); CHECK(::unlink(path) == 0);
}
int main(int argc, char** argv) {
    if (argc == 3) {
        static DB child;
        CHECK(child.open(argv[2]));
        if (std::string_view(argv[1]) == "verify") {
            CHECK(count(child.view()) == 1); CHECK(child.get_table<"children">().size() == 1);
            CHECK(child.get_table<"parents">().with_key(1, [](auto row) { CHECK(row.name == "changed"); }));
            return failures ? 1 : 0;
        }
        CHECK(child.begin()); CHECK(child.insert<"parents">({99, "crash"}));
        if (std::string_view(argv[1]) == "uncommitted") ::_exit(failures ? 1 : 71);
        if (std::string_view(argv[1]) == "midwrite") die_write = 35;
        if (std::string_view(argv[1]) == "synced") die_sync = true;
        (void)child.commit(); return 99;
    }
    char directory[] = "/dev/shm/ctdb-transactions-XXXXXX"; CHECK(::mkdtemp(directory));
    std::array<char, 256> path{}, bad{};
    CHECK(ctdb::detail::disk::c_string(path, {directory, "/data.wal"}));
    CHECK(ctdb::detail::disk::c_string(bad, {directory, "/bad.wal"}));
    static DB db, contender;
    {
        allocation_probe::scope measured;
        zero_edit_rollback(bad.data());
        CHECK(db.begin().error() == ctdb::storage_error::not_open);
        CHECK(db.insert<"parents">({1, "first"}).error() == ctdb::error::transaction_required);
        CHECK(db.create(path.data()));
        CHECK(db.create(path.data()).error() == ctdb::storage_error::already_open);
        CHECK(contender.open(path.data()).error() == ctdb::storage_error::locked);
        CHECK(db.begin()); CHECK(db.begin().error() == ctdb::storage_error::transaction_active);
        CHECK(db.insert<"parents">({1, "first"})); CHECK(db.insert<"children">({10, 1}));
        CHECK(count(db.view()) == 1); CHECK(count(db.committed_view()) == 0);
        CHECK(db.insert<"children">({11, 7}).error() == ctdb::error::foreign_key_violation);
        CHECK(db.erase<"parents">(1).error() == ctdb::error::referenced_row);
        db.get_table<"parents">().for_each([&](auto) {
            CHECK(db.commit().error() == ctdb::storage_error::readers_active);
            CHECK(db.rollback().error() == ctdb::storage_error::readers_active);
            CHECK(db.close().error() == ctdb::storage_error::readers_active);
            CHECK(db.insert<"parents">({2, "guarded"}).error() == ctdb::error::readers_active);
        });
        short_write = true; interrupt_write = true;
        CHECK(db.commit()); short_write = false;
        CHECK(db.committed_sequence() == 1); CHECK(count(db.committed_view()) == 1);
        auto first_size = file_size(path.data());
        CHECK(db.begin()); CHECK(db.replace<"parents">(1, {1, "aborted"}));
        CHECK(db.erase<"children">(10)); CHECK(db.erase<"parents">(1));
        CHECK(db.rollback()); CHECK(count(db.view()) == 1); CHECK(file_size(path.data()) == first_size);
        CHECK(db.begin()); CHECK(db.commit()); CHECK(file_size(path.data()) == first_size);
        CHECK(db.begin()); CHECK(db.replace<"parents">(1, {1, "changed"})); CHECK(db.commit());
        auto second_size = file_size(path.data()); CHECK(second_size > first_size);
        CHECK(db.close());
        interrupt_read = true; short_read = true; CHECK(db.open(path.data())); short_read = false;
        CHECK(db.committed_sequence() == 2); CHECK(count(db.view()) == 1);
        // Incomplete writes poison the engine, then recovery trims only the incomplete tail.
        for (int prefix : {0, 5, 35}) {
            CHECK(db.begin()); CHECK(db.insert<"parents">({2, "not committed"}));
            write_budget = prefix;
            CHECK(db.commit().error() == ctdb::storage_error::durability_uncertain);
            CHECK(db.needs_recovery()); CHECK(count(db.view()) == 1);
            CHECK(db.begin().error() == ctdb::storage_error::recovery_required);
            CHECK(db.rollback().error() == ctdb::storage_error::recovery_required);
            CHECK(db.insert<"parents">({2, "blocked"}).error() == ctdb::error::recovery_required);
            CHECK(db.close()); CHECK(db.open(path.data()));
            CHECK(count(db.view()) == 1); CHECK(file_size(path.data()) == second_size);
        }
        // A full append with failed sync is ambiguous; reopening may recover that transaction.
        CHECK(db.begin()); CHECK(db.insert<"parents">({2, "uncertain"})); fail_sync = true;
        CHECK(db.commit().error() == ctdb::storage_error::durability_uncertain);
        CHECK(count(db.view()) == 1); CHECK(db.close()); CHECK(db.open(path.data()));
        CHECK(count(db.view()) == 2);
        CHECK(db.begin()); CHECK(db.erase<"parents">(2)); CHECK(db.commit()); CHECK(db.close());
        fail_read = true; CHECK(db.open(path.data()).error() == ctdb::storage_error::io);
        CHECK(count(db.view()) == 1); CHECK(db.open(path.data())); CHECK(db.close());
        // Bounded transaction capacity rejects an edit without changing rows or earlier edits.
        ctdb::transactional_database<Schema, 40, 400, 8> tiny;
        CHECK(tiny.create(bad.data())); CHECK(tiny.begin());
        CHECK(tiny.insert<"parents">({1, "a"})); auto used = tiny.transaction_bytes();
        CHECK(tiny.insert<"parents">({2, "b"}).error() == ctdb::error::transaction_capacity);
        CHECK(tiny.transaction_bytes() == used); CHECK(count(tiny.view()) == 1);
        CHECK(tiny.commit()); CHECK(tiny.close()); ::unlink(bad.data());
        CHECK(tiny.open(path.data()).error() == ctdb::storage_error::log_capacity);
        // More than one I/O buffer in a single atomic transaction.
        CHECK(contender.create(bad.data())); CHECK(contender.begin());
        for (int i = 0; i < 300; ++i) CHECK(contender.insert<"parents">({i, "abcdefghijklmnopqrstuvwxyz0123456789"}));
        CHECK(contender.commit()); CHECK(contender.close()); CHECK(contender.open(bad.data()));
        CHECK(count(contender.view()) == 300); CHECK(contender.close());
        ctdb::transactional_database<Schema, 32768, 1, 1> undersized;
        CHECK(undersized.open(bad.data()).error() == ctdb::storage_error::capacity);
        using Other = ctdb::sql::create_table<"CREATE TABLE other (id BIGINT PRIMARY KEY)">;
        ctdb::transactional_database<ctdb::sql::catalog<Other>, 32768, 1> incompatible;
        CHECK(incompatible.open(bad.data()).error() == ctdb::storage_error::schema_mismatch);
        // Recover a creation that synced its file but failed to sync the directory.
        CHECK(::unlink(bad.data()) == 0); fail_sync_after = 1;
        CHECK(contender.create(bad.data()).error() == ctdb::storage_error::durability_uncertain);
        auto before_syncs = sync_calls;
        CHECK(contender.open(bad.data())); CHECK(sync_calls == before_syncs + 2);
        CHECK(count(contender.view()) == 0); CHECK(contender.close());
    }
    CHECK(allocation_probe::observed.cpp_allocations == 0);
    CHECK(allocation_probe::observed.c_allocations == 0);
    CHECK(allocation_probe::observed.deallocations == 0);
    child_process(argv[0], "verify", path.data(), 0);
    auto stable_size = file_size(path.data());
    child_process(argv[0], "uncommitted", path.data(), 71);
    child_process(argv[0], "verify", path.data(), 0); CHECK(file_size(path.data()) == stable_size);
    child_process(argv[0], "midwrite", path.data(), 72);
    child_process(argv[0], "verify", path.data(), 0); CHECK(file_size(path.data()) == stable_size);
    child_process(argv[0], "synced", path.data(), 73);
    CHECK(db.open(path.data())); CHECK(count(db.view()) == 2); CHECK(db.close());
    // Every byte-prefix of the final transaction recovers only the earlier commits.
    auto complete_size = file_size(path.data());
    std::array<unsigned char, 4096> original{};
    int original_fd = ::open(path.data(), O_RDONLY); CHECK(original_fd >= 0);
    CHECK(complete_size < static_cast<off_t>(original.size()));
    CHECK(::read(original_fd, original.data(), original.size()) == complete_size); ::close(original_fd);
    for (off_t prefix = stable_size; prefix < complete_size; ++prefix) {
        int cut = ::open(bad.data(), O_WRONLY | O_TRUNC); CHECK(cut >= 0);
        CHECK(::write(cut, original.data(), prefix) == prefix); ::close(cut);
        CHECK(contender.open(bad.data())); CHECK(count(contender.view()) == 1);
        CHECK(file_size(bad.data()) == stable_size); CHECK(contender.close());
    }
    // Complete corrupt frames are rejected, never silently discarded or truncated.
    int fd = ::open(path.data(), O_RDWR); CHECK(fd >= 0);
    unsigned char byte{}; CHECK(::pread(fd, &byte, 1, 66) == 1); byte ^= 1;
    CHECK(::pwrite(fd, &byte, 1, 66) == 1); ::close(fd);
    auto corrupt_size = file_size(path.data());
    CHECK(db.open(path.data()).error() == ctdb::storage_error::corrupt_data);
    CHECK(count(db.view()) == 2); CHECK(file_size(path.data()) == corrupt_size);
    ::unlink(path.data()); ::unlink(bad.data()); CHECK(::rmdir(directory) == 0);
    std::print("Transactions: new={} C allocation={} free/delete={}; {}\n", allocation_probe::observed.cpp_allocations,allocation_probe::observed.c_allocations,allocation_probe::observed.deallocations,failures ? "FAILED" : "passed");
    return failures ? 1 : 0;
}
