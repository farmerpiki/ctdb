#include <sys/wait.h>
#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#endif
#include <ctdb/storage_api.hpp>
#include "allocation_probe.hpp"
using T = ctdb::sql::create_table<"CREATE TABLE items (id BIGINT PRIMARY KEY, value TEXT NOT NULL)",64>;
using Schema = ctdb::sql::catalog<T>;
using DB = ctdb::transactional_database<Schema,32768,400>;
#define CHECK(...) do { if (!(__VA_ARGS__)) { std::print(stderr, "line {}: {} errno={}\n", __LINE__,#__VA_ARGS__,errno); std::exit(1); } } while(false)
struct FaultIO : ctdb::storage_io {
    int budget=-1, fail_sync_after=-1, crash_sync_after=-1;
    bool interrupt{}, short_write{};
    ssize_t write_at(int fd, void const* p, std::size_t n, off_t offset) noexcept override {
        if (interrupt) {interrupt=false;errno=EINTR;return -1;}
        if (budget==0) {budget=-1;errno=ENOSPC;return -1;}
        if (budget>0) n=std::min(n,static_cast<std::size_t>(budget));
        if (short_write) n=std::min(n,std::size_t(3));
        auto result=::pwrite(fd,p,n,offset);
        if(result>0 && budget>0) budget-=result;
        return result;
    }
    int sync(int fd,bool directory) noexcept override {
        if(fail_sync_after==0){fail_sync_after=-1;errno=EIO;return -1;}
        if(fail_sync_after>0)--fail_sync_after;
        int result=directory ? ::fsync(fd) : ::fdatasync(fd);
        if(crash_sync_after==0)::_exit(result==0?73:74);
        if(crash_sync_after>0)--crash_sync_after;
        return result;
    }
};
void value(DB const& db, std::string_view expected) {
    CHECK(db.get_table<"items">().with_key(1,[&](auto row){CHECK(row.value==expected);}));
}
void replace(DB& db,std::string_view text) {CHECK(db.begin());CHECK(db.replace<"items">(1,{1,text}));CHECK(db.commit());}
void put(char const* path, unsigned char const* bytes,std::size_t size) {
    int fd=::open(path,O_CREAT|O_TRUNC|O_WRONLY,0600);CHECK(fd>=0);
    std::size_t sent{};while(sent<size){auto n=::write(fd,bytes+sent,size-sent);CHECK(n>0);sent+=n;}CHECK(::close(fd)==0);
}
int main(int argc,char** argv) {
    if(argc==3) {
        FaultIO io; DB child(io,{.preallocate_bytes=4096});CHECK(child.open(argv[2]));
        if(std::string_view(argv[1])=="commit") {
            CHECK(child.begin());CHECK(child.replace<"items">(1,{1,"after crash"}));io.crash_sync_after=0;(void)child.commit();
        } else {io.crash_sync_after=std::string_view(argv[1])=="compact_file"?0:1;(void)child.compact();}
        return 99;
    }
    char directory[]="/dev/shm/ctdb-preallocate-XXXXXX";CHECK(::mkdtemp(directory));
    char path[256],copy[256];CHECK(ctdb::detail::disk::c_string(path, {directory, "/main.wal"}));CHECK(ctdb::detail::disk::c_string(copy, {directory, "/copy.wal"}));
    FaultIO io; DB db(io,{.preallocate_bytes=4096});
    std::uint64_t first{},last{};
    {
        allocation_probe::scope measured;
        CHECK(db.create(path));CHECK(db.preallocated_wal());CHECK(db.wal_bytes()==32);CHECK(db.wal_file_bytes()==4096);
        CHECK(db.begin());CHECK(db.insert<"items">({1,"first"}));io.interrupt=true;io.short_write=true;CHECK(db.commit());io.short_write=false;
        first=db.wal_bytes();CHECK(db.wal_file_bytes()==4096);
        CHECK(db.begin());CHECK(db.replace<"items">(1,{1,"discard"}));CHECK(db.rollback());value(db,"first");
        replace(db,"second, longer text");last=db.wal_bytes();CHECK(last>first);CHECK(db.close());
        CHECK(db.open(path));value(db,"second, longer text");CHECK(db.wal_bytes()==last);CHECK(db.wal_file_bytes()==4096);CHECK(db.close());
        CHECK(allocation_probe::observed.cpp_allocations==0);CHECK(allocation_probe::observed.c_allocations==0);
    }
    std::array<unsigned char,4096> original{};
    int fd=::open(path,O_RDONLY);CHECK(fd>=0);CHECK(::read(fd,original.data(),original.size())==4096);::close(fd);
    // Every physical byte prefix of a final frame, including half an encoded byte.
    for(auto prefix=first;prefix<last;++prefix) {
        auto cut=original;std::fill(cut.begin()+prefix,cut.end(),0);put(copy,cut.data(),cut.size());
        DB reader({.preallocate_bytes=4096});CHECK(reader.open(copy));value(reader,"first");CHECK(reader.wal_bytes()==first);CHECK(reader.wal_file_bytes()==4096);
        // A shorter replacement must not resurrect the erased suffix.
        replace(reader,"x");CHECK(reader.close());CHECK(reader.open(copy));value(reader,"x");CHECK(reader.close());
    }
    // Zeros in the middle, valid-symbol checksum corruption, and invalid symbols fail closed.
    for(unsigned char corrupt : {static_cast<unsigned char>(0),static_cast<unsigned char>(17),static_cast<unsigned char>(original[first+70]==1?2:1)}) {
        auto bad=original;bad[first+70]=corrupt;put(copy,bad.data(),bad.size());
        DB reader;CHECK(reader.open(copy).error()==ctdb::storage_error::corrupt_data);
    }
    // A nonzero byte hidden deep in unused capacity must not be silently ignored.
    auto bad=original;bad.back()=1;put(copy,bad.data(),bad.size());
    {DB reader;CHECK(reader.open(copy).error()==ctdb::storage_error::corrupt_data);}
    CHECK(db.open(path));
    for(int prefix : {0,1,5,35,80}) {
        CHECK(db.begin());CHECK(db.replace<"items">(1,{1,"failed"}));io.budget=prefix;
        CHECK(db.commit().error()==ctdb::storage_error::durability_uncertain);CHECK(db.needs_recovery());CHECK(!db.begin());value(db,"second, longer text");
        CHECK(db.close());CHECK(db.open(path));value(db,"second, longer text");
    }
    CHECK(db.begin());CHECK(db.replace<"items">(1,{1,"ambiguous"}));io.fail_sync_after=0;
    CHECK(db.commit().error()==ctdb::storage_error::durability_uncertain);CHECK(db.close());CHECK(db.open(path));value(db,"ambiguous");
    // Cross several reservation boundaries and preserve state through compaction.
    for(int i=0;i<100;++i)replace(db,"grown");
    CHECK(db.wal_file_bytes()>4096);auto history=db.wal_bytes();auto sequence=db.committed_sequence();
    CHECK(db.compact());CHECK(db.wal_bytes()<history);CHECK(db.wal_file_bytes()==4096);CHECK(db.committed_sequence()==sequence);
    CHECK(db.close());CHECK(db.open(path));value(db,"grown");replace(db,"after compact");
    io.budget=512;CHECK(db.compact().error()==ctdb::storage_error::io);CHECK(!db.needs_recovery());value(db,"after compact");
    io.fail_sync_after=0;CHECK(db.compact().error()==ctdb::storage_error::io);CHECK(!db.needs_recovery());value(db,"after compact");
    io.fail_sync_after=1;CHECK(db.compact().error()==ctdb::storage_error::durability_uncertain);CHECK(db.needs_recovery());CHECK(db.close());CHECK(db.open(path));value(db,"after compact");CHECK(db.close());
    for(char const* mode : {"commit","compact_file","compact_directory"}) {
        auto pid=::fork();CHECK(pid>=0);if(pid==0){::execl(argv[0],argv[0],mode,path,nullptr);::_exit(127);}
        int status{};CHECK(::waitpid(pid,&status,0)==pid);CHECK(WIFEXITED(status)&&WEXITSTATUS(status)==73);
        CHECK(db.open(path));value(db,"after crash");CHECK(db.close());
    }
    // Multi-buffer frame and a compacted baseline larger than one chunk.
    CHECK(::unlink(copy)==0);
    {DB large(io,{.preallocate_bytes=4096});CHECK(large.create(copy));CHECK(large.begin());
     for(int i=0;i<300;++i)CHECK(large.insert<"items">({i,"abcdefghijklmnopqrstuvwxyz0123456789"}));
     CHECK(large.commit());CHECK(large.wal_file_bytes()>4096);CHECK(large.close());CHECK(large.open(copy));CHECK(large.get_table<"items">().size()==300);
     CHECK(large.compact());CHECK(large.close());CHECK(large.open(copy));CHECK(large.get_table<"items">().size()==300);CHECK(large.close());}
    // Fail during growth, before writing a new frame; old state stays recoverable.
    CHECK(::unlink(copy)==0);
    {DB small(io,{.preallocate_bytes=128});CHECK(small.create(copy));CHECK(small.begin());CHECK(small.insert<"items">({1,"new"}));io.budget=3;
     CHECK(small.commit().error()==ctdb::storage_error::durability_uncertain);CHECK(small.close());CHECK(small.open(copy));CHECK(small.get_table<"items">().size()==0);
     CHECK(small.begin());CHECK(small.insert<"items">({1,"new"}));CHECK(small.commit());CHECK(small.close());CHECK(small.open(copy));value(small,"new");}
    CHECK(::unlink(copy)==0);
    {DB small(io,{.preallocate_bytes=256});CHECK(small.create(copy));CHECK(small.begin());CHECK(small.insert<"items">({1,"retained"}));CHECK(small.commit());
     CHECK(small.begin());CHECK(small.replace<"items">(1,{1,"new"}));io.budget=3;
     CHECK(small.commit().error()==ctdb::storage_error::durability_uncertain);CHECK(small.close());CHECK(small.open(copy));value(small,"retained");}
    ::unlink(path);::unlink(copy);
    // A crash before rename may leave a private orphan temp file; remove test dir only.
    CHECK(std::filesystem::remove_all(directory)>0);
    std::print("Preallocation: prefix recovery, growth, corruption, compaction, crash and zero-allocation checks passed\n");
}
