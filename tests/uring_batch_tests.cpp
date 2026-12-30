#include <fcntl.h>
#include <sys/resource.h>
#include <csignal>
#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdio>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#ifdef CTDB_USE_MODULES
import ctdb.uring;
#else
#include <ctdb/uring_batch.hpp>
#endif
#include "allocation_probe.hpp"
#define CHECK(...) do { if (!(__VA_ARGS__)) { std::print(stderr, "line {}: {} errno={}\n", __LINE__,#__VA_ARGS__,errno); std::exit(1); } } while(false)
using T=ctdb::sql::create_table<"CREATE TABLE items (id BIGINT PRIMARY KEY, value BIGINT NOT NULL)">;
using DB=ctdb::transactional_database<ctdb::sql::catalog<T>,4096,16>;
using Service=ctdb::group_commit<DB,8,3>;
struct Fault : ctdb::storage_io {
    ctdb::uring_batch_io<8>& ring;
    int writes{},barriers{};
    bool batching{};
    explicit Fault(ctdb::uring_batch_io<8>& io):ring(io){}
    void begin_batch() noexcept override { batching=true; ring.begin_batch(); }
    int end_batch() noexcept override { batching=false; return ring.end_batch(); }
    ssize_t write_at(int fd,void const* p,size_t n,off_t offset) noexcept override {
        // A real asynchronous CQE error in the middle of otherwise valid frames.
        if(batching && ++writes==2) fd=-1;
        return ring.write_at(fd,p,n,offset);
    }
    int sync(int fd,bool directory) noexcept override { if(!directory)++barriers;return ring.sync(fd,directory); }
};
ctdb::status insert(std::int64_t const& id,Service::transaction& tx) noexcept {return tx.insert<"items">(T::row_type{id,id});}
int main(){
    char path[]="/dev/shm/ctdb-uring-batch-XXXXXX";
    int fd=::mkstemp(path);CHECK(fd>=0);
    ctdb::uring_batch_io<4,256> io; CHECK(io.initialize()==0);CHECK(io.initialize()==-EALREADY);
    std::array<unsigned char,256> bytes{}, actual{};
    CHECK(::lseek(fd,37,SEEK_SET)==37);
    {
        allocation_probe::scope scope;
        io.begin_batch();
        for(unsigned i=0;i<12;++i){bytes.fill(i+1);CHECK(io.write_at(fd,bytes.data(),bytes.size(),i*256)==256);}
        bytes.fill(99); // Queued operations own copies, never this caller buffer.
        CHECK(io.end_batch()==0);CHECK(io.sync(fd,false)==0);
        CHECK(io.peak_outstanding_writes()==4);
        CHECK(allocation_probe::observed.cpp_allocations==0);CHECK(allocation_probe::observed.c_allocations==0);
    }
    for(unsigned i=0;i<12;++i){CHECK(::pread(fd,actual.data(),actual.size(),i*256)==256);for(auto byte:actual)CHECK(byte==i+1);}
    CHECK(::lseek(fd,0,SEEK_CUR)==37);
    // Serialize overlapping zero-fill and payload, even if both are queued.
    io.begin_batch();bytes.fill(0);CHECK(io.write_at(fd,bytes.data(),256,0)==256);
    bytes.fill(21);CHECK(io.write_at(fd,bytes.data(),256,512)==256); // Independent work between dependency and successor.
    bytes.fill(42);CHECK(io.write_at(fd,bytes.data(),256,0)==256);CHECK(io.end_batch()==0);
    CHECK(io.linked_dependencies()==1);CHECK(io.reordered_links()==1);CHECK(io.dependency_waits()==0);
    CHECK(::pread(fd,actual.data(),256,0)==256);CHECK(actual==bytes);
    // Reordering must preserve an existing linked pair between the new pair.
    io.begin_batch();bytes.fill(0);CHECK(io.write_at(fd,bytes.data(),256,0)==256);
    CHECK(io.write_at(fd,bytes.data(),256,512)==256);
    bytes.fill(42);CHECK(io.write_at(fd,bytes.data(),256,512)==256);
    CHECK(io.write_at(fd,bytes.data(),256,0)==256);CHECK(io.end_batch()==0);
    CHECK(io.linked_dependencies()==3);CHECK(io.reordered_links()==2);
    CHECK(::pread(fd,actual.data(),256,0)==256);CHECK(actual==bytes);
    CHECK(::pread(fd,actual.data(),256,512)==256);CHECK(actual==bytes);
    // A fan-in waits for its two overlapping producers, with unrelated work free.
    io.begin_batch();bytes.fill(0);CHECK(io.write_at(fd,bytes.data(),128,0)==128);
    CHECK(io.write_at(fd,bytes.data(),128,128)==128);
    CHECK(io.write_at(fd,bytes.data(),256,512)==256);
    bytes.fill(42);CHECK(io.write_at(fd,bytes.data(),256,0)==256);CHECK(io.end_batch()==0);
    CHECK(io.dependency_waits()==1);
    CHECK(::pread(fd,actual.data(),256,0)==256);CHECK(actual==bytes);
    io.begin_batch();CHECK(io.write_at(-1,bytes.data(),256,0)==256);CHECK(io.write_at(fd,bytes.data(),256,256)==256);
    CHECK(io.end_batch()==-1&&errno==EBADF);
    io.begin_batch();CHECK(io.write_at(fd,bytes.data(),256,0)==256);CHECK(io.end_batch()==0);CHECK(io.sync(fd,false)==0);
    // Partial CQE followed by a failed remainder; drain and reuse safely.
    CHECK(::ftruncate(fd,0)==0);
    rlimit original{},limited{};CHECK(::getrlimit(RLIMIT_FSIZE,&original)==0);limited=original;limited.rlim_cur=128;
    auto previous=std::signal(SIGXFSZ,SIG_IGN);CHECK(previous!=SIG_ERR);CHECK(::setrlimit(RLIMIT_FSIZE,&limited)==0);
    io.begin_batch();CHECK(io.write_at(fd,bytes.data(),256,0)==256);
    CHECK(io.write_at(fd,bytes.data(),256,0)==256); // Short parent cancels its linked child.
    CHECK(io.end_batch()==-1&&errno==EFBIG);
    CHECK(::setrlimit(RLIMIT_FSIZE,&original)==0);std::signal(SIGXFSZ,previous);
    io.begin_batch();CHECK(io.write_at(fd,bytes.data()+128,128,128)==128);CHECK(io.end_batch()==0);CHECK(io.sync(fd,false)==0);
    CHECK(::pread(fd,actual.data(),256,0)==256);CHECK(actual==bytes);
    CHECK(::close(fd)==0);CHECK(::unlink(path)==0);
    for(bool preallocated:{false,true}){
        ctdb::uring_batch_io<8> ring;CHECK(ring.initialize()==0);Fault fault(ring);
        {
            Service service(fault,{.preallocate_bytes=preallocated?65536u:0u});CHECK(service.create(path));fault.barriers=0;
            std::int64_t ids[]{1,2,3};Service::request a(std::cw<insert>,ids[0]),b(std::cw<insert>,ids[1]),c(std::cw<insert>,ids[2]);
            CHECK(service.submit(a));CHECK(service.submit(b));CHECK(service.submit(c));service.stop();service.run();
            CHECK(a.wait().storage.error()==ctdb::storage_error::durability_uncertain);
            CHECK(b.wait().storage.error()==ctdb::storage_error::durability_uncertain);
            CHECK(c.wait().storage.error()==ctdb::storage_error::durability_uncertain);
            CHECK(fault.barriers==0); // Never sync/acknowledge a failed write group.
        }
        DB recovered;auto result=recovered.open(path);
        // Strict existing recovery refuses an interior hole followed by data.
        // It must not silently discard/replay a potentially corrupted transaction.
        CHECK(!result&&result.error()==ctdb::storage_error::corrupt_data);
        CHECK(::unlink(path)==0);
    }
}
