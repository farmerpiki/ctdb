#include <print>
// Compare DEFAULT with explicit literals through the same mutation executor.
// Volatile WAL on tmpfs: includes pwrite, excludes durability barriers.
#include <ctdb/sql_mutation.hpp>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>
using Table=ctdb::sql::create_table<"CREATE TABLE items (id INTEGER PRIMARY KEY, amount INTEGER NOT NULL DEFAULT 42, active BOOLEAN NOT NULL DEFAULT true, label TEXT NOT NULL DEFAULT 'ready')",32>;
using Schema=ctdb::sql::catalog<Table>;
using DB=ctdb::transactional_database<Schema,16384,128>;
using Defaults=ctdb::sql::statement<"UPDATE items SET amount=DEFAULT,active=DEFAULT,label=DEFAULT WHERE id=$1 RETURNING *",Schema>;
using Explicit=ctdb::sql::statement<"UPDATE items SET amount=42,active=true,label='ready' WHERE id=$1 RETURNING *",Schema>;
struct Volatile:ctdb::storage_io {
    ssize_t write_at(int fd,void const* p,std::size_t n,off_t off) noexcept override{return ::pwrite(fd,p,n,off);}
    int sync(int,bool) noexcept override{return 0;}
};
void check(bool ok){if(!ok)std::abort();}
int main(){
    using Clock=std::chrono::steady_clock;
    char dir[]="/dev/shm/ctdb-default-bench-XXXXXX";check(::mkdtemp(dir));
    const auto path=std::string(dir)+"/wal";Volatile io;DB db(io,ctdb::wal_options{.preallocate_bytes=16*1024*1024});
    check(bool(db.create(path)));check(bool(db.begin()));
    for(int i=0;i<128;++i)check(bool(db.insert<"items">({i,0,false,"old"})));
    check(bool(db.commit()));
    Defaults::workspace<1> defaults;Explicit::workspace<1> explicit_values;
    std::uint64_t checksum{};
    auto result=[&](auto row){check(row.amount==42 && row.active && row.label=="ready");checksum+=row.id+row.amount;};
    for(int repeat=0;repeat<3;++repeat){
        std::vector<double> times[2];for(auto& v:times)v.reserve(10001);
        for(int trial=0;trial<10101;++trial)for(int offset=0;offset<2;++offset){
            const int method=(trial+offset)%2,id=trial%128;
            const auto start=Clock::now();
            if(method==0)check(bool(Defaults{}.execute(db,{.p1=id},defaults,result)));
            else check(bool(Explicit{}.execute(db,{.p1=id},explicit_values,result)));
            const auto end=Clock::now();
            if(trial>=100)times[method].push_back(std::chrono::duration<double,std::nano>(end-start).count());
        }
        for(int m=0;m<2;++m){std::ranges::sort(times[m]);std::print("repeat={} method={} median_ns={:.0f} p99_ns={:.0f} samples={}\n", repeat+1,m==0?"default":"literal",times[m][5000],times[m][9900],times[m].size());}
    }
    check(bool(db.close()));check(bool(db.open(path)));check(db.get_table<"items">().size()==128);
    db.get_table<"items">().for_each([](auto row){check(row.amount==42 && row.active && row.label=="ready");});
    check(bool(db.close()));check(::unlink(path.c_str())==0);check(::rmdir(dir)==0);
    std::print("checksum={} recovery=passed\n", static_cast<unsigned long long>(checksum));
}
