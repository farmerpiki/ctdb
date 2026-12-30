#include <print>
// Driver: research/benchmark_postgres.py; libpq prepared statements, one client.
#include <ctdb/sql_mutation.hpp>
#include <ctdb/uring.hpp>
#include <libpq-fe.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
using Clock = std::chrono::steady_clock;
void check(bool ok) { if (!ok) { std::print(stderr, "benchmark correctness/I/O failure\n"); std::exit(2); } }
template<class T> void require(T const& value) { check(bool(value)); }
using Items = ctdb::sql::create_table<"CREATE TABLE items (id BIGINT PRIMARY KEY, label TEXT NOT NULL, amount INTEGER NOT NULL)",64>;
using Archive = ctdb::sql::create_table<"CREATE TABLE archive (id BIGINT PRIMARY KEY, label TEXT NOT NULL, amount INTEGER NOT NULL)",64>;
using Schema = ctdb::sql::catalog<Items,Archive>;
using Memory = ctdb::database<Schema,4096,4096>;
using WAL = ctdb::transactional_database<Schema,262144,4096,4096>;
constexpr char update_sql[]="UPDATE items SET amount = $1 WHERE id = 0 RETURNING id, label, amount";
constexpr char move_sql[]=R"(WITH u AS (UPDATE items SET amount = $1 WHERE id = 0 RETURNING *), d AS (DELETE FROM items WHERE id = 1 RETURNING *), i AS (INSERT INTO archive (id,label,amount) SELECT id,label,amount FROM d RETURNING *) SELECT id,label,amount FROM i)";
constexpr char aggregate_sql[]="SELECT COUNT(*) AS n, SUM(amount) AS total FROM items";
constexpr char sort_sql[]="SELECT id, amount FROM items ORDER BY amount DESC, id LIMIT 10";
using Update = ctdb::sql::statement<update_sql,Schema>;
using Move = ctdb::sql::statement<move_sql,Schema>;
using Aggregate = ctdb::sql::query<aggregate_sql,Schema>;
using Sort = ctdb::sql::query<sort_sql,Schema>;
static Memory memory;
static Update::workspace<1> update_work;
static Move::workspace<1> move_work;
static std::array<Sort::result_type,4096> sort_work;
std::uint64_t checksum{};
PGresult* checked(PGconn* c, PGresult* r) {
    if (!r || (PQresultStatus(r)!=PGRES_COMMAND_OK && PQresultStatus(r)!=PGRES_TUPLES_OK)) {
        std::print(stderr, "PostgreSQL: {}\n", PQerrorMessage(c)); std::exit(3);
    } return r;
}
void command(PGconn* c, char const* sql) { PQclear(checked(c,PQexec(c,sql))); }
// Binary integer results avoid charging only PostgreSQL for decimal parsing.
std::int64_t integer(PGresult* r, int row, int col) {
    check(!PQgetisnull(r,row,col));
    auto* p=reinterpret_cast<unsigned char const*>(PQgetvalue(r,row,col));
    auto n=PQgetlength(r,row,col); check(n==4 || n==8);
    std::uint64_t value{}; for(int i=0;i<n;++i) value=(value<<8)|p[i];
    return n==4 ? std::int64_t(std::bit_cast<std::int32_t>(std::uint32_t(value))) : std::bit_cast<std::int64_t>(value);
}
PGresult* execute(PGconn* c, char const* name, int value, bool parameter) {
    std::array<unsigned char,4> bytes{};
    for(int i=0;i<4;++i) bytes[i]=std::uint32_t(value)>>(24-i*8);
    char const* values[]={reinterpret_cast<char const*>(bytes.data())}; int lengths[]={4}, formats[]={1};
    return checked(c,PQexecPrepared(c,name,parameter?1:0,values,lengths,formats,1));
}
template<class F> double timed(F&& f) { auto start=Clock::now(); f(); return std::chrono::duration<double,std::micro>(Clock::now()-start).count(); }
void report(char const* backend, char const* work, std::vector<double> values) {
    std::ranges::sort(values);
    std::print("RESULT {} {} {:.6f} {:.6f} {}\n", backend,work,values[values.size()/2],values[(values.size()-1)*95/100],values.size());
}
void seed(auto& db) { for(int i=0;i<4096;++i) require(db.template insert<"items">({i,"benchmark",(i*7919)%10000})); }
struct volatile_io final : ctdb::storage_io {
    ssize_t write_at(int fd,void const* p,std::size_t n,off_t offset) noexcept override { return ::pwrite(fd,p,n,offset); }
    int sync(int,bool) noexcept override { return 0; }
};
void restore(WAL& db) {
    require(db.begin()); require(db.insert<"items">({1,"benchmark",7919})); require(db.erase<"archive">(1)); require(db.commit());
}
int main(int argc,char** argv) {
    check(argc==4); bool durable=std::string_view(argv[3])=="durable";
    PGconn* pg=PQconnectdb(argv[1]); check(PQstatus(pg)==CONNECTION_OK);
    command(pg,"SET jit=off; SET max_parallel_workers_per_gather=0; SET plan_cache_mode=force_generic_plan; SET synchronous_commit=on;");
    command(pg,"CREATE TABLE items (id BIGINT PRIMARY KEY, label TEXT NOT NULL CHECK (octet_length(label)<=64), amount INTEGER NOT NULL); CREATE TABLE archive (LIKE items INCLUDING ALL);");
    command(pg,"INSERT INTO items SELECT i,'benchmark',(i*7919)%10000 FROM generate_series(0,4095) i");
    command(pg,"VACUUM ANALYZE items"); command(pg,"ANALYZE archive");
    char const* names[]={"aggregate","sort","update","move"}; char const* queries[]={aggregate_sql,sort_sql,update_sql,move_sql};
    for(int i=0;i<4;++i) { Oid type=23; PQclear(checked(pg,PQprepare(pg,names[i],queries[i],i>=2?1:0,i>=2?&type:nullptr))); }
    command(pg,"CHECKPOINT");
    seed(memory);
    std::int64_t expected_sum{}; std::vector<std::pair<int,int>> expected_sort;
    for(int i=0;i<4096;++i) { int v=(i*7919)%10000; expected_sum+=v; expected_sort.emplace_back(-v,i); }
    std::ranges::sort(expected_sort);
    for(int workload=0;workload<2;++workload) {
        std::vector<double> ct,pg_times;
        for(int trial=-2;trial<11;++trial) {
            auto native=[&] { return timed([&] { for(int j=0;j<100;++j) {
                asm volatile("" ::: "memory");
                if(workload==0) require(Aggregate{}.execute(memory.view(),[&](auto r){check(r.n==4096 && r.total==expected_sum);checksum+=*r.total;}));
                else { unsigned k{}; require(Sort{}.execute(memory.view(),[&](auto r){check(r.id==expected_sort[k].second && r.amount==-expected_sort[k].first); ++k; checksum+=r.id+r.amount;},sort_work)); check(k==10); }
            }} )/100; };
            auto postgres=[&] { return timed([&] { for(int j=0;j<100;++j) {
                auto* r=execute(pg,names[workload],0,false);
                check(PQntuples(r)==(workload==0?1:10));
                if(workload==0) {check(integer(r,0,0)==4096 && integer(r,0,1)==expected_sum);checksum+=integer(r,0,1);}
                else for(int k=0;k<10;++k) {check(integer(r,k,0)==expected_sort[k].second && integer(r,k,1)==-expected_sort[k].first);checksum+=integer(r,k,0)+integer(r,k,1);}
                PQclear(r);
            }})/100; };
            double a,b; if(trial%2) {a=native();b=postgres();}else{b=postgres();a=native();}
            if(trial>=0) {ct.push_back(a);pg_times.push_back(b);}
        }
        report("ctdb_memory",names[workload],ct); report("postgres",names[workload],pg_times);
        // Server-side diagnostic: excludes IPC, but includes EXPLAIN instrumentation.
        auto sql=std::string("EXPLAIN (ANALYZE, TIMING OFF, FORMAT JSON) EXECUTE ")+names[workload];
        auto* plan=checked(pg,PQexec(pg,sql.c_str()));
        std::print("PLAN_BEGIN {}\n{}\nPLAN_END\n", names[workload],PQgetvalue(plan,0,0)); PQclear(plan);
    }
    volatile_io vol; ctdb::posix_data_io posix; ctdb::uring_io ring;
    if(durable) check(ring.initialize()==0);
    ctdb::storage_io& first=durable?static_cast<ctdb::storage_io&>(posix):static_cast<ctdb::storage_io&>(vol);
    WAL db(first), uring_db(ring);
    auto preallocated = std::make_unique<WAL>(first, ctdb::wal_options{.preallocate_bytes=16*1024*1024});
    auto ring_preallocated = std::make_unique<WAL>(ring, ctdb::wal_options{.preallocate_bytes=16*1024*1024});
    auto path=std::string(argv[2])+"/benchmark.wal", ring_path=std::string(argv[2])+"/uring.wal";
    auto pre_path=std::string(argv[2])+"/preallocated.wal", ring_pre_path=std::string(argv[2])+"/uring_preallocated.wal";
    auto setup=[&](WAL& engine, std::string const& file, char const* label){
        auto time=timed([&]{require(engine.create(file.c_str()));require(engine.begin());seed(engine);require(engine.commit());});
        std::print("SETUP {} create_seed_us={:.3f} logical_bytes={} file_bytes={}\n", label,time,(unsigned long long)engine.wal_bytes(),(unsigned long long)engine.wal_file_bytes());
    };
    setup(db,path,"ctdb_append");setup(*preallocated,pre_path,"ctdb_preallocated");
    if(durable) {setup(uring_db,ring_path,"ctdb_uring_append");setup(*ring_preallocated,ring_pre_path,"ctdb_uring_preallocated");}
    for(int workload=2;workload<4;++workload) {
        std::vector<double> a,b,c,d,e;
        for(int trial=-10;trial<201;++trial) {
            int value=trial+10;
            auto native=[&](WAL& engine) {return timed([&]{
                auto callback=[&](auto r){check(r.id==(workload==2?0:1) && r.label=="benchmark" && r.amount==(workload==2?value:7919));checksum+=r.id+r.amount+r.label.size();};
                if(workload==2) require(Update{}.execute(engine,{.p1=value},update_work,callback));
                else require(Move{}.execute(engine,{.p1=value},move_work,callback));
            });};
            auto postgres=[&]{return timed([&]{auto* r=execute(pg,names[workload],value,true);check(PQntuples(r)==1 && PQnfields(r)==3);check(integer(r,0,0)==(workload==2?0:1) && std::string_view(PQgetvalue(r,0,1),PQgetlength(r,0,1))=="benchmark" && integer(r,0,2)==(workload==2?value:7919));checksum+=integer(r,0,0)+integer(r,0,2)+PQgetlength(r,0,1);PQclear(r);});};
            double x{},y{},z{},p{},q{};
            int backends=durable?5:3;
            for(int offset=0;offset<backends;++offset) switch((trial+15+offset)%backends) {
                case 0:x=native(db);break;case 1:y=postgres();break;case 2:p=native(*preallocated);break;
                case 3:z=native(uring_db);break;case 4:q=native(*ring_preallocated);break;
            }
            if(trial>=0) {a.push_back(x);b.push_back(y);d.push_back(p);if(durable){c.push_back(z);e.push_back(q);}}
            if(workload==3) {
                restore(db);restore(*preallocated); if(durable){restore(uring_db);restore(*ring_preallocated);}
                command(pg,"WITH d AS (DELETE FROM archive WHERE id=1 RETURNING *) INSERT INTO items SELECT * FROM d");
            }
        }
        report(durable?"ctdb_posix":"ctdb_volatile_wal",names[workload],a);report("postgres",names[workload],b);
        report("ctdb_preallocated",names[workload],d);
        if(durable){report("ctdb_uring",names[workload],c);report("ctdb_uring_preallocated",names[workload],e);}
    }
    // Verify resulting logical state, not just returned rows.
    auto* r=checked(pg,PQexec(pg,"SELECT (SELECT count(*) FROM items), (SELECT sum(amount) FROM items), (SELECT count(*) FROM archive)"));
    check(std::string_view(PQgetvalue(r,0,0))=="4096" && std::stoll(PQgetvalue(r,0,1))==expected_sum+210 && std::string_view(PQgetvalue(r,0,2))=="0");PQclear(r);
    auto validate=[&](WAL& engine){require(Aggregate{}.execute(engine.view(),[&](auto row){check(row.n==4096 && row.total==expected_sum+210);}));check(engine.get_table<"archive">().size()==0);};
    validate(db);validate(*preallocated);if(durable){validate(uring_db);validate(*ring_preallocated);}
    auto lifecycle=[&](WAL& engine,std::string const& file,char const* label){
        auto compact=timed([&]{require(engine.compact());});require(engine.close());
        auto reopen=timed([&]{require(engine.open(file.c_str()));});validate(engine);
        std::print("LIFECYCLE {} compact_us={:.3f} reopen_us={:.3f} logical_bytes={} file_bytes={}\n", label,compact,reopen,(unsigned long long)engine.wal_bytes(),(unsigned long long)engine.wal_file_bytes());
    };
    lifecycle(db,path,"ctdb_append");lifecycle(*preallocated,pre_path,"ctdb_preallocated");
    if(durable){lifecycle(uring_db,ring_path,"ctdb_uring_append");lifecycle(*ring_preallocated,ring_pre_path,"ctdb_uring_preallocated");}
    std::print("CHECKSUM {} sizeof_memory={} sizeof_wal={}\n", (unsigned long long)checksum,sizeof(Memory),sizeof(WAL));
    require(db.close());require(preallocated->close());if(durable){require(uring_db.close());require(ring_preallocated->close());}PQfinish(pg);
}
