#include <print>
// Same parameter trace and SELECT on the embedded engine and libpq.
#include <ctdb/database.hpp>
#include <libpq-fe.h>
#include <chrono>
#include <charconv>
#include <limits>
#include <string>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <vector>
using Definition=ctdb::sql::create_table<"CREATE TABLE pgbench_accounts (aid INTEGER PRIMARY KEY, bid INTEGER NOT NULL, abalance INTEGER NOT NULL, filler TEXT NOT NULL)",84>;
using Schema=ctdb::sql::catalog<Definition>;
using Query=ctdb::sql::query<"SELECT abalance FROM pgbench_accounts WHERE aid = $1",Schema>;
using Clock=std::chrono::steady_clock;
void require(auto const& v){if(!bool(v)){std::print(stderr, "lookup benchmark correctness failure\n");std::exit(2);}}
PGresult* checked(PGconn* c,PGresult* r){if(!r||(PQresultStatus(r)!=PGRES_TUPLES_OK&&PQresultStatus(r)!=PGRES_COMMAND_OK)){std::print(stderr, "{}\n", PQerrorMessage(c));std::exit(3);}return r;}
void command(PGconn* c,char const* sql){PQclear(checked(c,PQexec(c,sql)));}
std::uint64_t next(std::uint64_t& state){state^=state<<13;state^=state>>7;state^=state<<17;return state;}
// Preserve the same SQL executor and rows while hiding only index access.
template<class Table> struct scan_view {
    using row_type = typename Table::row_type;
    Table const& table;
    template<class F> bool for_each_while(F&& f) const { return table.for_each_while(std::forward<F>(f)); }
    template<class F> void read_scope(F&& f) const { table.read_scope(std::forward<F>(f)); }
};
template<std::size_t N> void benchmark(PGconn* pg){
    static ctdb::database<Schema,N> memory;
    for(unsigned i=1;i<=N;++i)require(memory.template insert<"pgbench_accounts">({static_cast<int>(i),1,static_cast<int>((i*7919)%10000),"benchmark"}));
    command(pg,"DROP TABLE IF EXISTS pgbench_accounts; CREATE TABLE pgbench_accounts(aid INTEGER PRIMARY KEY,bid INTEGER NOT NULL,abalance INTEGER NOT NULL,filler TEXT NOT NULL CHECK(octet_length(filler)<=84))");
    std::array<char,std::numeric_limits<std::size_t>::digits10+1> count;
    const auto converted=std::to_chars(count.data(),count.data()+count.size(),N);
    require(converted.ec==std::errc{});
    std::string sql="INSERT INTO pgbench_accounts SELECT i,1,(i*7919)%10000,'benchmark' FROM generate_series(1,";
    sql.append(count.data(),converted.ptr);sql+=") i";
    command(pg,sql.c_str());command(pg,"VACUUM ANALYZE pgbench_accounts");
    Oid type=23;PQclear(checked(pg,PQprepare(pg,"lookup","SELECT abalance FROM pgbench_accounts WHERE aid = $1",1,&type)));
    scan_view scanned{memory.template get_table<"pgbench_accounts">()};
    const auto scan_db=ctdb::sql::bind<Schema>(scanned);
    std::uint64_t checksum{};
    for(bool skewed:{false,true}){
        constexpr unsigned count=2000;std::array<int,count> trace{};std::uint64_t seed=0x123456789abcdef;
        for(auto& id:trace){bool hot=skewed&&(next(seed)%10<9);id=1+next(seed)%(hot?std::max(std::size_t(1),N/100):N);}
        auto native=[&](int id){unsigned seen{};require(Query{}.execute(memory.view(),{.p1=id},[&](auto r){require(r.abalance==(id*7919)%10000);checksum+=r.abalance;++seen;}));require(seen==1);};
        auto scan=[&](int id){unsigned seen{};require(Query{}.execute(scan_db,{.p1=id},[&](auto r){require(r.abalance==(id*7919)%10000);checksum+=r.abalance;++seen;}));require(seen==1);};
        auto indexed=[&](int id){require(memory.template get_table<"pgbench_accounts">().with_key(id,[&](auto row){require(row.abalance==(id*7919)%10000);checksum+=row.abalance;}));};
        auto postgres=[&](int id){std::array<unsigned char,4> bytes{};for(int j=0;j<4;++j)bytes[j]=unsigned(id)>>(24-8*j);char const* values[]={reinterpret_cast<char const*>(bytes.data())};int lengths[]={4},formats[]={1};auto*r=checked(pg,PQexecPrepared(pg,"lookup",1,values,lengths,formats,1));require(PQntuples(r)==1&&PQgetlength(r,0,0)==4);auto*p=reinterpret_cast<unsigned char const*>(PQgetvalue(r,0,0));unsigned value{};for(int j=0;j<4;++j)value=(value<<8)|p[j];require(value==unsigned((id*7919)%10000));checksum+=value;PQclear(r);};
        for(unsigned i=0;i<100;++i){native(trace[i]);indexed(trace[i]);postgres(trace[i]);scan(trace[i]);}
        std::vector<double> ct,pg_times,native_times,scan_times;
        for(unsigned batch=0;batch<20;++batch){
            auto timed=[&](auto&& fn){auto start=Clock::now();for(unsigned j=batch*100;j<(batch+1)*100;++j)fn(trace[j]);return std::chrono::duration<double,std::micro>(Clock::now()-start).count()/100;};
            double a{},b{},c{},d{};for(unsigned order=0;order<4;++order)switch((batch+order)%4){case 0:a=timed(native);break;case 1:b=timed(postgres);break;case 2:c=timed(indexed);break;case 3:d=timed(scan);break;}ct.push_back(a);pg_times.push_back(b);native_times.push_back(c);scan_times.push_back(d);
        }
        std::sort(ct.begin(),ct.end());std::sort(pg_times.begin(),pg_times.end());std::sort(native_times.begin(),native_times.end());std::sort(scan_times.begin(),scan_times.end());
        std::print("LOOKUP rows={} distribution={} ctdb_us={:.3f} postgres_us={:.3f} ctdb_native_us={:.3f} ctdb_batch_p95_us={:.3f} postgres_batch_p95_us={:.3f} ctdb_scan_us={:.3f}\n", N,skewed?"90pct_in_1pct":"uniform",ct[10],pg_times[10],native_times[10],ct[18],pg_times[18],scan_times[10]);
    }
    std::print("CHECKSUM {} memory_bytes={}\n", (unsigned long long)checksum,sizeof(memory));
    auto*r=checked(pg,PQexec(pg,"EXPLAIN (ANALYZE,TIMING OFF) EXECUTE lookup(1)"));for(int i=0;i<PQntuples(r);++i)std::print("PLAN {}\n", PQgetvalue(r,i,0));PQclear(r);
}
int main(int argc,char**argv){require(argc==3);auto*pg=PQconnectdb(argv[1]);require(PQstatus(pg)==CONNECTION_OK);command(pg,"SET jit=off;SET max_parallel_workers_per_gather=0;SET plan_cache_mode=force_generic_plan");if(std::string_view(argv[2])=="4096")benchmark<4096>(pg);else if(std::string_view(argv[2])=="100000")benchmark<100000>(pg);else return 1;PQfinish(pg);}
