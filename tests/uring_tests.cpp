#include <sys/wait.h>
#include <sys/resource.h>
#include <csignal>
#ifndef CTDB_USE_MODULES
#include <print>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#endif
#include <ctdb/api.hpp>
#ifdef CTDB_USE_MODULES
import ctdb.uring;
#else
#include <ctdb/uring_batch.hpp>
#endif
#include "allocation_probe.hpp"
using Table = ctdb::sql::create_table<"CREATE TABLE items (id BIGINT PRIMARY KEY, value BIGINT NOT NULL)">;
using Schema = ctdb::sql::catalog<Table>;
using DB = ctdb::transactional_database<Schema, 4096, 16>;
#define CHECK(...) do { if (!(__VA_ARGS__)) { std::print(stderr, "line {}: {} errno={}\n", __LINE__,#__VA_ARGS__,errno); std::exit(1); } } while(false)
struct fault_io final : ctdb::storage_io {
    ctdb::uring_io& ring;
    bool fail_sync{}, crash_after_sync{}, interrupt{}, short_write{};
    explicit fault_io(ctdb::uring_io& value) : ring(value) {}
    ssize_t write_at(int fd, void const* p, std::size_t n, off_t offset) noexcept override {
        if (interrupt) { interrupt = false; errno = EINTR; return -1; }
        return ring.write_at(fd, p, short_write ? std::min(n, std::size_t(3)) : n, offset);
    }
    int sync(int fd, bool directory) noexcept override {
        // Real kernel CQE failure, without invalidating the database's FD.
        if (fail_sync) { fail_sync = false; return ring.sync(-1, directory); }
        int result = ring.sync(fd, directory);
        if (crash_after_sync && !directory) ::_exit(result == 0 ? 73 : 74);
        return result;
    }
};
void failures_and_crash(ctdb::uring_io& ring, char const* path) {
    fault_io io(ring);
    {
        DB db(io); CHECK(db.create(path));
        io.short_write = true; io.interrupt = true;
        CHECK(db.begin()); CHECK(db.insert<"items">({1, 42})); CHECK(db.commit());
        CHECK(db.begin()); CHECK(db.replace<"items">(1,{1,43}));
        io.fail_sync = true;
        auto result = db.commit();
        CHECK(!result && result.error() == ctdb::storage_error::durability_uncertain);
        CHECK(db.needs_recovery()); CHECK(!db.begin());
        CHECK(db.get_table<"items">().with_key(1,[](auto row){ CHECK(row.value == 42); }));
    }
    // No inherited ring is used by the child. It initializes its own after fork.
    auto child = ::fork(); CHECK(child >= 0);
    if (child == 0) {
        ctdb::uring_io child_ring; CHECK(child_ring.initialize() == 0);
        fault_io child_io(child_ring);
        DB db(child_io); CHECK(db.open(path));
        CHECK(db.begin()); CHECK(db.replace<"items">(1,{1,77}));
        child_io.crash_after_sync = true;
        (void)db.commit(); ::_exit(75);
    }
    int status{}; CHECK(::waitpid(child,&status,0)==child);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status)==73);
    { DB db(ring); CHECK(db.open(path));
      CHECK(db.get_table<"items">().with_key(1,[](auto row){ CHECK(row.value==77); })); }
    CHECK(::unlink(path)==0);
}
void exercise(ctdb::storage_io& io, char const* path, char const* label) {
    ::unlink(path);
    std::array<double, 101> timings{};
    {
        DB db(io);
        CHECK(db.create(path));
        allocation_probe::scope tracked;
        CHECK(db.begin()); CHECK(db.insert<"items">({1, 0})); CHECK(db.commit());
        for (int i=0; i<101; ++i) {
            auto start=std::chrono::steady_clock::now();
            CHECK(db.begin()); CHECK(db.replace<"items">(1, {1, i})); CHECK(db.commit());
            timings[i]=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();
        }
        CHECK(db.compact());
        CHECK(db.begin()); CHECK(db.replace<"items">(1,{1,999})); CHECK(db.rollback());
        CHECK(allocation_probe::observed.cpp_allocations == 0);
        CHECK(allocation_probe::observed.c_allocations == 0);
    }
    {
        DB db(io); CHECK(db.open(path));
        CHECK(db.get_table<"items">().with_key(1,[](auto row){ CHECK(row.value == 100); }));
        CHECK(db.begin()); CHECK(db.erase<"items">(1)); CHECK(db.commit());
    }
    { DB db; CHECK(db.open(path)); CHECK(db.get_table<"items">().size() == 0); }
    std::sort(timings.begin(),timings.end());
    std::print("{} median={:.3f} us p95={:.3f} us (101 durable transactions)\n", label,timings[50],timings[95]);
    CHECK(::unlink(path)==0);
}
int main(int argc, char** argv) {
    ctdb::uring_io io;
    CHECK(io.write_at(-1,"x",1,0)==-1 && errno==EBADF);
    int setup=io.initialize();
    if(setup<0) { std::print(stderr, "io_uring setup: {}\n", setup); return 1; }
    CHECK(io.initialize()==-EALREADY);
    CHECK(io.write_at(-1,"x",1,0)==-1 && errno==EBADF);
    CHECK(io.sync(-1,false)==-1 && errno==EBADF);
    CHECK(io.write_sync(-1,"x",1,0)==-1 && errno==EBADF);
    // A terminal CQE error must leave the ring reusable.
    char path[4096];
    char pid[32];auto const encoded=std::to_chars(pid,pid+sizeof(pid),::getpid());
    CHECK(encoded.ec==std::errc{});
    CHECK(ctdb::detail::disk::c_string(path,{argc>1?argv[1]:".","/ctdb-uring-",std::string_view(pid,encoded.ptr),".wal"}));
    // Real short-write CQE followed by link cancellation, then an EFBIG
    // remainder failure. Both completions must be drained before ring reuse.
    int fd=::open(path,O_CREAT|O_EXCL|O_RDWR,0600); CHECK(fd>=0);
    rlimit original{},limited{}; CHECK(::getrlimit(RLIMIT_FSIZE,&original)==0);
    limited=original;limited.rlim_cur=128;
    auto previous=std::signal(SIGXFSZ,SIG_IGN); CHECK(previous!=SIG_ERR);
    CHECK(::setrlimit(RLIMIT_FSIZE,&limited)==0);
    std::array<unsigned char,256> payload{};payload.fill(0x5a);
    CHECK(::lseek(fd,37,SEEK_SET)==37);
    auto short_result=io.write_sync(fd,payload.data(),payload.size(),0);
    CHECK(short_result==-1 && errno==EFBIG);
    CHECK(::lseek(fd,0,SEEK_CUR)==37);
    CHECK(::setrlimit(RLIMIT_FSIZE,&original)==0);std::signal(SIGXFSZ,previous);
    CHECK(io.write_sync(fd,payload.data()+128,128,128)==0);
    std::array<unsigned char,256> actual{};CHECK(::pread(fd,actual.data(),actual.size(),0)==256);CHECK(actual==payload);
    CHECK(::lseek(fd,0,SEEK_CUR)==37);
    CHECK(io.write_at(fd,"x",1,-1)==-1 && errno==EINVAL);
    CHECK(io.write_sync(fd,"x",1,std::numeric_limits<off_t>::max())==-1 && errno==EFBIG);
    CHECK(::close(fd)==0);
    fd=::open(path,O_RDONLY);CHECK(fd>=0);
    CHECK(io.write_sync(fd,"x",1,0)==-1 && errno==EBADF); // Write failure cancels linked barrier.
    CHECK(::close(fd)==0);CHECK(::unlink(path)==0);
    fd=::open("/dev/null",O_WRONLY);CHECK(fd>=0);
    CHECK(io.write_sync(fd,"x",1,0)==-1 && errno==EINVAL); // Completed write, failed barrier.
    CHECK(::close(fd)==0);
    ctdb::posix_data_io posix;
    exercise(posix,path,"POSIX fdatasync");
    exercise(io,path,"io_uring datasync");
    failures_and_crash(io,path);
    // Serialization spans more than one fixed I/O buffer, leaving a final
    // linked write+sync. Verify both file formats through compaction/reopen.
    using Big = ctdb::transactional_database<Schema,65536,1000>;
    for (auto reservation : {std::size_t(0),std::size_t(65536)}) {
        Big db(io,{.preallocate_bytes=reservation});CHECK(db.create(path));CHECK(db.begin());
        for(int i=0;i<1000;++i)CHECK(db.insert<"items">({i,i+7}));
        CHECK(db.commit());CHECK(db.close());CHECK(db.open(path));CHECK(db.get_table<"items">().size()==1000);
        CHECK(db.compact());CHECK(db.close());CHECK(db.open(path));
        CHECK(db.get_table<"items">().with_key(999,[](auto r){CHECK(r.value==1006);}));
        CHECK(db.close());CHECK(::unlink(path)==0);
    }
}
