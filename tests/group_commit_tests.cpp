#ifndef CTDB_USE_MODULES
#include <print>
#include <thread>
#include <cstdio>
#include <cstdlib>
#include <semaphore>
#include <optional>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#ifdef CTDB_TEST_URING
#ifdef CTDB_USE_MODULES
import ctdb.uring;
#else
#include <ctdb/uring_batch.hpp>
#endif
#endif
using Table = ctdb::sql::create_table<"CREATE TABLE accounts (id BIGINT PRIMARY KEY, balance BIGINT NOT NULL)">;
using DB = ctdb::transactional_database<ctdb::sql::catalog<Table>, 4096, 64>;
using Service = ctdb::group_commit<DB, 8, 3>;
unsigned failures{};
#define CHECK(...) do { if (!(__VA_ARGS__)) { ++failures; std::print(stderr, "line {}: {}\n", __LINE__,#__VA_ARGS__); } } while(false)
struct IO : ctdb::storage_io {
    ctdb::posix_data_io base;
    unsigned barriers{};
    bool gate{}, fail{};
    int write_budget=-1;
    std::binary_semaphore entered{0}, release{0};
    ssize_t write_at(int fd, void const* p, size_t n, off_t off) noexcept override { if(write_budget==0){errno=ENOSPC;return -1;} if(write_budget>0)n=std::min(n,static_cast<size_t>(write_budget)); auto result=base.write_at(fd,p,n,off); if(result>0&&write_budget>0)write_budget-=result; return result; }
    int sync(int fd, bool directory) noexcept override {
        if (!directory) { ++barriers; if (gate) { gate=false; entered.release(); release.acquire(); } if (fail) { errno=EIO; return -1; } }
        return base.sync(fd,directory);
    }
};
ctdb::status insert(std::int64_t const& id,Service::transaction& tx) noexcept {
    return tx.insert<"accounts">(Table::row_type{id,id*10});
}
static_assert(std::is_constructible_v<Service::request,decltype(std::cw<insert>),std::int64_t const&>);
static_assert(!std::is_constructible_v<Service::request,decltype(std::cw<insert>),std::string&>);
static_assert(!std::is_constructible_v<Service::request,decltype(std::cw<insert>),std::int64_t&&>);
struct read_once {
    template<class View> std::size_t operator()(View const& view) && noexcept {
        return std::get<0>(view.tables).size();
    }
};
using throwing_callback=ctdb::status(Service::transaction&);
static_assert(!std::is_constructible_v<Service::request,throwing_callback&>);
int main() {
    char dir[]="/dev/shm/ctdb-group-XXXXXX"; CHECK(::mkdtemp(dir));
    std::string path=std::string(dir)+"/wal";
    for (bool preallocate : {false,true}) {
        ::unlink(path.c_str());
        {
            IO io;
            Service service(io, {.preallocate_bytes=preallocate?65536u:0u});
            CHECK(service.create(path)); io.barriers=0; io.gate=true;
            std::int64_t ids[]{1,2,2,3,4,5,6,7,8};
            Service::request a(std::cw<insert>,ids[0]),b(std::cw<insert>,ids[1]),bad(std::cw<insert>,ids[2]),c(std::cw<insert>,ids[3]),d(std::cw<insert>,ids[4]),e(std::cw<insert>,ids[5]),f(std::cw<insert>,ids[6]),g(std::cw<insert>,ids[7]),h(std::cw<insert>,ids[8]);
            CHECK(service.submit(a)); CHECK(service.submit(b)); CHECK(service.submit(bad));
            std::thread worker([&]{service.run();});
            io.entered.acquire();
            CHECK(!a.ready()); CHECK(!b.ready()); CHECK(!bad.ready());
            std::jthread observer1([&]{CHECK(a.wait().sequence==1);});
            std::jthread observer2([&]{CHECK(a.wait().sequence==1);});
            CHECK(service.submit(c)); CHECK(service.submit(d)); CHECK(service.submit(e)); CHECK(service.submit(f)); CHECK(service.submit(g)); CHECK(!service.submit(h)); CHECK(!service.submit(a));
            io.release.release();
            service.stop(); worker.join();
            CHECK(a.wait()); CHECK(b.wait()); CHECK(!bad.wait().record); CHECK(bad.wait().storage);
            CHECK(c.wait()); CHECK(d.wait()); CHECK(e.wait()); CHECK(f.wait()); CHECK(g.wait());
            CHECK(a.wait().sequence==1); CHECK(g.wait().sequence==7); CHECK(io.barriers==3);
            CHECK(!service.submit(h));
        }
        {
            DB reopened; CHECK(reopened.open(path)); CHECK(reopened.committed_sequence()==7); CHECK(reopened.get_table<"accounts">().size()==7);
        }
        ::unlink(path.c_str());
        {
            IO io; Service service(io); CHECK(service.create(path)); io.fail=true;
            std::int64_t one=1,two=2;
            Service::request a(std::cw<insert>,one),b(std::cw<insert>,two);
            CHECK(service.submit(a)); CHECK(service.submit(b));
            std::thread worker([&]{service.run();});
            CHECK(a.wait().storage.error()==ctdb::storage_error::durability_uncertain);
            CHECK(b.wait().storage.error()==ctdb::storage_error::durability_uncertain);
            CHECK(service.submit(b)); CHECK(b.wait().storage.error()==ctdb::storage_error::recovery_required);
            service.stop(); worker.join();
        }
    }
    ::unlink(path.c_str());
    {
        IO io; Service service(io); CHECK(service.create(path));
        std::thread worker([&]{service.run();});
        std::int64_t id=1;
        { Service::request request(std::cw<insert>,id);
          CHECK(service.submit(request)); CHECK(request.wait());
          id=2; CHECK(service.submit(request)); CHECK(request.wait()); }
        // Destroy each request as soon as its completion is visible.
        for(id=3;id<40;++id){ Service::request request(std::cw<insert>,id); CHECK(service.submit(request)); CHECK(request.wait()); }
        for(id=40;id<48;++id){ Service::request request(std::cw<insert>,id); CHECK(service.submit(request));
            while(!request.ready())std::this_thread::yield(); }
        service.stop(); worker.join();
    }
    ::unlink(path.c_str());
    {
        IO io; Service service(io); CHECK(service.create(path));
        std::int64_t one=1,two=2; Service::request a(std::cw<insert>,one),b(std::cw<insert>,two);
        CHECK(service.submit(a)); CHECK(service.submit(b)); service.stop();
        // First frame is 81 bytes; fail partway through the second frame.
        io.write_budget=90;
        { allocation_probe::scope scope; service.run();
          CHECK(allocation_probe::observed.cpp_allocations==0); CHECK(allocation_probe::observed.c_allocations==0); }
        CHECK(a.wait().storage.error()==ctdb::storage_error::durability_uncertain);
        CHECK(b.wait().storage.error()==ctdb::storage_error::durability_uncertain);
    }
    { DB reopened; CHECK(reopened.open(path)); CHECK(reopened.committed_sequence()==1); }
#ifdef CTDB_TEST_URING
    for(bool preallocate:{false,true}) {
        ::unlink(path.c_str());
        { ctdb::uring_io io; CHECK(io.initialize()==0); Service service(io,{.preallocate_bytes=preallocate?65536u:0u}); CHECK(service.create(path));
          std::int64_t one=1,two=2; Service::request a(std::cw<insert>,one),b(std::cw<insert>,two);
          CHECK(service.submit(a)); CHECK(service.submit(b)); service.stop();
          { allocation_probe::scope scope; service.run(); CHECK(allocation_probe::observed.cpp_allocations==0); CHECK(allocation_probe::observed.c_allocations==0); }
          CHECK(a.wait()); CHECK(b.wait()); }
        { DB reopened; CHECK(reopened.open(path)); CHECK(reopened.committed_sequence()==2); }
    }
    for(bool preallocate:{false,true}) {
        ::unlink(path.c_str());
        { ctdb::uring_batch_io<4,64> io; CHECK(io.initialize()==0);
          Service service(io,{.preallocate_bytes=preallocate?128u:0u}); CHECK(service.create(path));
          std::int64_t one=1,two=2,three=3; Service::request a(std::cw<insert>,one),b(std::cw<insert>,two),c(std::cw<insert>,three);
          CHECK(service.submit(a)); CHECK(service.submit(b)); CHECK(service.submit(c)); service.stop();
          { allocation_probe::scope scope; service.run(); CHECK(allocation_probe::observed.cpp_allocations==0); CHECK(allocation_probe::observed.c_allocations==0); }
          CHECK(a.wait()); CHECK(b.wait()); CHECK(c.wait()); CHECK(io.peak_outstanding_writes()>1); }
        { DB reopened; CHECK(reopened.open(path)); CHECK(reopened.committed_sequence()==3); CHECK(reopened.get_table<"accounts">().size()==3);
          for(int id=1;id<=3;++id) CHECK(reopened.get_table<"accounts">().with_key(id,[&](auto row){CHECK(row.balance==id*10);})); }
    }
    ::unlink(path.c_str());
    {
        ctdb::uring_batch_io<32> io; CHECK(io.initialize()==0);
        Service service(io,{.preallocate_bytes=1024,.preallocate_ahead_bytes=1024}); CHECK(service.create(path));
        std::array<std::int64_t,8> ids{}; std::array<std::optional<Service::request>,8> requests;
        for(unsigned i=0;i<8;++i){ids[i]=i+1;requests[i].emplace(std::cw<insert>,ids[i]);CHECK(service.submit(*requests[i]));}
        service.stop(); service.run(); for(auto& request:requests) CHECK(request->wait());
        // Every growth operation is issued after the current group's records,
        // so next-group writes consume already completed/synced initialization.
        CHECK(io.linked_dependencies()==0); CHECK(io.dependency_waits()==0);
    }
    { DB reopened; CHECK(reopened.open(path)); CHECK(reopened.committed_sequence()==8); CHECK(reopened.wal_file_bytes()==3072); }
#endif
    ::unlink(path.c_str());
    {
        IO io; Service service(io); CHECK(service.create(path));
        std::thread worker([&]{service.run();});
        std::array<std::thread,4> producers;
        std::atomic<bool> okay{true};
        for(unsigned p=0;p<4;++p) producers[p]=std::thread([&,p]{
            for(unsigned n=0;n<12;++n){
                std::int64_t id=1+p*12+n; Service::request request(std::cw<insert>,id);
                while(!service.submit(request)) std::this_thread::yield();
                if(!request.wait()) okay=false;
            }
        });
        for(auto& producer:producers) producer.join();
        service.stop(); worker.join(); CHECK(okay);
    }
    { DB reopened; CHECK(reopened.open(path)); CHECK(reopened.committed_sequence()==48); CHECK(reopened.get_table<"accounts">().size()==48); }
    ::unlink(path.c_str());
    {
        IO io; Service service(io,{.preallocate_bytes=1024,.preallocate_ahead_bytes=1024}); CHECK(service.create(path));
        std::int64_t id=1; Service::request request(std::cw<insert>,id); CHECK(service.submit(request)); service.stop();
        io.write_budget=162+100; // Frame succeeds, speculative next-extent initialization fails.
        service.run(); CHECK(request.wait().storage.error()==ctdb::storage_error::durability_uncertain);
    }
    { DB reopened; CHECK(reopened.open(path)); CHECK(reopened.committed_sequence()==1); }
    ::unlink(path.c_str());
    {
        using Insert = ctdb::sql::statement<"INSERT INTO accounts (id,balance) VALUES ($1,10) RETURNING *", ctdb::sql::catalog<Table>>;
        using Update = ctdb::sql::statement<"WITH updated AS (UPDATE accounts AS a SET balance = a.balance + 5 WHERE a.id IN (1) RETURNING *) SELECT * FROM updated", ctdb::sql::catalog<Table>>;
        IO io; Service service(io); CHECK(service.create(path)); io.barriers=0;
        Service::sql_request<Insert,4> a({.p1=1}),duplicate({.p1=1});
        Service::sql_request<Update,4> b({});
        CHECK(service.submit(a)); CHECK(service.submit(duplicate)); CHECK(service.submit(b)); service.stop();
        { allocation_probe::scope scope; service.run(); CHECK(allocation_probe::observed.cpp_allocations==0); CHECK(allocation_probe::observed.c_allocations==0); }
        unsigned rows{};
        CHECK(a.wait([&](auto row){ CHECK(row.id==1&&row.balance==10); ++rows; }));
        CHECK(!duplicate.wait([](auto){ CHECK(false); }).record);
        CHECK(b.wait([&](auto row){ CHECK(row.id==1&&row.balance==15); ++rows; }));
        CHECK(rows==2); CHECK(io.barriers==1);
    }
    ::unlink(path.c_str());
    {
        std::int64_t id=1; Service::request completed(std::cw<insert>,id);
        { IO io; Service service(io); CHECK(service.create(path));
          CHECK(service.submit(completed)); service.stop(); service.run(); }
        CHECK(completed.ready()); CHECK(completed.wait().sequence==1);
    }
    ::unlink(path.c_str());
    {
        IO io; Service service(io); CHECK(service.create(path));
        auto callable=[](Service::transaction& tx) noexcept -> ctdb::status {
            CHECK(tx.read(read_once{})==0);
            return tx.insert<"accounts">(Table::row_type{1,10});
        };
        static_assert(!std::is_constructible_v<Service::request,decltype(callable)&&>);
        Service::request request(callable);
        CHECK(service.submit(request));service.stop();service.run();CHECK(request.wait());
    }
    ::unlink(path.c_str()); ::rmdir(dir);
    return failures?1:0;
}
