#include <unistd.h>
#ifndef CTDB_USE_MODULES
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <print>
#include <string>
#endif
#include <ctdb/api.hpp>

using Clock=std::chrono::steady_clock;
using Item=ctdb::sql::create_table<"CREATE TABLE items(id INTEGER PRIMARY KEY, value INTEGER NOT NULL)">;
using Schema=ctdb::sql::catalog<Item>;
using Memory=ctdb::database<Schema,4096>;
using Persistent=ctdb::transactional_database<Schema,262144,4096>;

template<class T> void require(T const& okay) {if(!bool(okay)) {std::println(stderr,"benchmark operation failed");std::abort();}}
template<class F> double measure(F&& operation) {
    auto const start=Clock::now();operation();
    return std::chrono::duration<double,std::nano>(Clock::now()-start).count();
}
template<std::size_t N> void report(char const* workload,char const* engine,std::array<double,N> samples,std::size_t operations) {
    std::ranges::sort(samples);
    std::println("workload={} engine={} median_ns_per_op={:.2f} min_ns_per_op={:.2f} max_ns_per_op={:.2f} ops_per_sec={:.0f}",
        workload,engine,samples[N/2]/operations,samples.front()/operations,samples.back()/operations,
        operations*1e9/samples[N/2]);
}
static Memory memory;
static Persistent persistent(ctdb::wal_options{.preallocate_bytes=8*1024*1024});
static std::uint64_t checksum{};

int main(int argc,char** argv) {
    if(argc!=2) {std::println(stderr,"usage: {} TMPFS_DIRECTORY",argv[0]);return 2;}
    std::string pattern=std::string(argv[1])+"/ctdb-engine-XXXXXX";
    require(::mkdtemp(pattern.data())!=nullptr);
    auto const wal_path=pattern+"/data.wal";
    for(int i=0;i<4096;++i)require(memory.insert<"items">({i,i}));
    require(persistent.create(wal_path));require(persistent.begin());
    for(int i=0;i<4096;++i)require(persistent.insert<"items">({i,i}));
    require(persistent.commit());

    constexpr std::size_t rounds=9,reads=100'000,single_edits=1024,batches=64,batch_size=32;
    std::array<double,rounds> memory_read{},persistent_read{},memory_single{},persistent_single{},memory_batch{},persistent_batch{};
    auto read=[&](auto& db) {
        for(std::size_t i=0;i<reads;++i)
            require(db.template get_table<"items">().with_key(static_cast<int>((i*7919)%4096),[&](auto row){checksum+=row.value;}));
    };
    auto replace=[&](auto& db,std::size_t round,std::size_t index) {
        auto const key=static_cast<int>((index*7919)%4096);
        auto const value=static_cast<int>(round*10'000+index);
        require(db.template replace<"items">(key,{key,value}));
    };
    for(std::size_t round=0;round<rounds+1;++round) {
        auto run_pair=[&](auto& left,auto& right,auto&& memory_work,auto&& persistent_work) {
            double a{},b{};
            if(round%2) {a=measure(memory_work);b=measure(persistent_work);}
            else {b=measure(persistent_work);a=measure(memory_work);}
            if(round) {left[round-1]=a;right[round-1]=b;}
        };
        run_pair(memory_read,persistent_read,[&]{read(memory);},[&]{read(persistent);});
        run_pair(memory_single,persistent_single,
            [&]{for(std::size_t i=0;i<single_edits;++i)replace(memory,round,i);},
            [&]{for(std::size_t i=0;i<single_edits;++i) {
                require(persistent.begin());replace(persistent,round,i);require(persistent.commit());
            }});
        run_pair(memory_batch,persistent_batch,
            [&]{for(std::size_t i=0;i<batches*batch_size;++i)replace(memory,round,i);},
            [&]{for(std::size_t batch=0;batch<batches;++batch) {
                require(persistent.begin());
                for(std::size_t i=batch*batch_size;i<(batch+1)*batch_size;++i)replace(persistent,round,i);
                require(persistent.commit());
            }});
    }
    std::println("rows=4096 rounds={} warmups=1 WAL_preallocation_bytes=8388608 WAL_path={} checksum={}",rounds,wal_path,checksum);
    report("indexed_read","memory",memory_read,reads);
    report("indexed_read","transactional",persistent_read,reads);
    report("single_replace","memory",memory_single,single_edits);
    report("single_replace","transactional",persistent_single,single_edits);
    report("batch32_replace","memory",memory_batch,batches*batch_size);
    report("batch32_replace","transactional",persistent_batch,batches*batch_size);
    require(persistent.close());require(::unlink(wal_path.c_str())==0);require(::rmdir(pattern.c_str())==0);
}
