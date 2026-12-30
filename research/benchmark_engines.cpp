#include <print>
// g++-16 -std=c++26 -freflection -O3 -DNDEBUG -Iinclude research/benchmark_engines.cpp -Wl,--wrap=fsync -o build/release/ctdb_engine_benchmark
#include <ctdb/sql_mutation.hpp>
#include <chrono>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <sys/stat.h>
using Clock = std::chrono::steady_clock;
std::uint64_t sync_ns{};
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd) {
    auto start = Clock::now(); int result = __real_fsync(fd);
    sync_ns += std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-start).count(); return result;
}
void check(bool ok) { if (!ok) { std::print(stderr, "Benchmark correctness/I/O check failed\n"); std::exit(2); } }
template<class T> void require(T const& result) { check(bool(result)); }
struct Time { double us, sync; };
template<class F> Time time_it(F&& f) {
    sync_ns = 0; auto start = Clock::now(); f(); auto end = Clock::now();
    return {std::chrono::duration<double,std::micro>(end-start).count(), double(sync_ns)/1000};
}
template<std::size_t N> void report(char const* label, std::array<Time,N> samples, double divisor=1) {
    std::array<double,N> total{}, sync{}, rest{};
    for (std::size_t i=0;i<N;++i) { total[i]=samples[i].us/divisor; sync[i]=samples[i].sync/divisor; rest[i]=(samples[i].us-samples[i].sync)/divisor; }
    std::ranges::sort(total); std::ranges::sort(sync); std::ranges::sort(rest);
    std::print("{:<27} median_us={:10.3f} p95_us={:10.3f} median_fsync_us={:10.3f} median_other_us={:10.3f} n={}\n", label,total[N/2],total[(N-1)*95/100],sync[N/2],rest[N/2],N);
}
using Items = ctdb::sql::create_table<"CREATE TABLE items (id BIGINT PRIMARY KEY, label TEXT NOT NULL, amount INTEGER NOT NULL)",64>;
using Archive = ctdb::sql::create_table<"CREATE TABLE archive (id BIGINT PRIMARY KEY, label TEXT NOT NULL, amount INTEGER NOT NULL)",64>;
using Schema = ctdb::sql::catalog<Items,Archive>;
using Memory = ctdb::database<Schema,4096,4096>;
using WAL = ctdb::transactional_database<Schema,262144,4096,4096>;
using Snapshot = ctdb::persistent_database<Schema,4096,4096>;
using Update = ctdb::sql::statement<"UPDATE items SET amount = $1 WHERE id = 0 RETURNING id, label, amount",Schema>;
using Move = ctdb::sql::statement<R"SQL(WITH u AS (
UPDATE items SET amount = $1 WHERE id = 0 RETURNING *), d AS (
DELETE FROM items WHERE id = 1 RETURNING *), i AS (
INSERT INTO archive (id,label,amount) SELECT id,label,amount FROM d RETURNING *)
SELECT id,label,amount FROM i)SQL",Schema>;
using Sort = ctdb::sql::query<"SELECT id, amount FROM items ORDER BY amount DESC, id LIMIT 10",Schema>;
using Aggregate = ctdb::sql::query<"SELECT COUNT(*) AS n, SUM(amount) AS total FROM items",Schema>;
static Memory memory;
static WAL native, sql;
static Snapshot snapshot;
static Update::workspace<1> update_work;
static Move::workspace<1> move_work;
static std::array<Sort::result_type,4096> sort_work;
std::uint64_t checksum{};
off_t bytes(char const* p) { struct stat s{}; check(::stat(p,&s)==0); return s.st_size; }
void seed(auto& db) { for (int i=0;i<4096;++i) require(db.template insert<"items">({i,"benchmark",(i*7919)%10000})); }
void restore_moved(WAL& db) {
    std::array<char,64> label{}; Items::row_type row{}; require(db.get_table<"archive">().with_key(1,[&](auto r){std::ranges::copy(r.label,label.begin());row={r.id,{label.data(),r.label.size()},r.amount};}));
    require(db.begin()); require(db.insert<"items">(row)); require(db.erase<"archive">(1)); require(db.commit());
}
int main(int argc,char** argv) {
    if(argc!=2) { std::print(stderr, "Usage: {} EXISTING_BENCHMARK_DIRECTORY\n", argv[0]); return 1; }
    std::array<char,4096> dir{}, np{},sp{},cp{};
    if(!ctdb::detail::disk::c_string(dir,{argv[1],"/ctdb-perf-XXXXXX"}) ||
       !ctdb::detail::disk::c_string(cp,{dir.data(),"/snapshot.ctdb"})) {std::println(stderr, "Benchmark path too long or invalid");return 2;}
    require(::mkdtemp(dir.data()));
    require(ctdb::detail::disk::c_string(np,{dir.data(),"/native.wal"}));
    require(ctdb::detail::disk::c_string(sp,{dir.data(),"/sql.wal"}));
    require(ctdb::detail::disk::c_string(cp,{dir.data(),"/snapshot.ctdb"}));
    seed(memory); seed(snapshot);
    require(native.create(np.data())); require(native.begin()); seed(native); require(native.commit());
    require(sql.create(sp.data())); require(sql.begin()); seed(sql); require(sql.commit());
    std::print("4096 live items, 4096 reserved archive slots, release; real fsync; initialization excluded\n");
    std::print("Bytes: memory={} snapshot={} WAL={} update_workspace={} with_workspace={} sort_workspace={}\n", sizeof(memory),sizeof(snapshot),sizeof(native),sizeof(update_work),sizeof(move_work),sizeof(sort_work));
    constexpr int runs=201;
    std::array<Time,runs> typed{},compiled{},typed_move{},compiled_move{};
    for(int trial=-10;trial<runs;++trial) {
        int value=trial+10;
        auto a=[&] { return time_it([&]{require(native.begin());require(native.replace<"items">(0,{0,"benchmark",value}));require(native.commit());require(native.get_table<"items">().with_key(0,[&](auto r){check(r.amount==value);checksum+=r.id+r.amount+r.label.size();}));}); };
        auto b=[&] { return time_it([&]{require(Update{}.execute(sql,{.p1=value},update_work,[&](auto r){check(r.amount==value && r.id==0);checksum+=r.id+r.amount+r.label.size();}));}); };
        Time at,bt;
        if(trial%2) {at=a();bt=b();} else {bt=b();at=a();}
        if(trial>=0) {typed[trial]=at;compiled[trial]=bt;}
    }
    report("Typed single UPDATE commit",typed); report("SQL UPDATE RETURNING",compiled);
    for(int trial=-10;trial<runs;++trial) {
        int value=trial+10;
        auto a=[&] { return time_it([&]{
            require(native.begin()); std::array<char,64> label{}; Items::row_type row{};
            require(native.get_table<"items">().with_key(1,[&](auto r){std::ranges::copy(r.label,label.begin());row={r.id,{label.data(),r.label.size()},r.amount};}));
            require(native.replace<"items">(0,{0,"benchmark",value}));
            require(native.erase<"items">(1));require(native.insert<"archive">({row.id,row.label,row.amount}));require(native.commit());
            require(native.get_table<"archive">().with_key(1,[&](auto r){check(r.id==1 && r.amount==7919);checksum+=r.id+r.amount+r.label.size();}));
        }); };
        auto b=[&] { return time_it([&]{require(Move{}.execute(sql,{.p1=value},move_work,[&](auto r){check(r.id==1 && r.amount==7919);checksum+=r.id+r.amount+r.label.size();}));}); };
        Time at,bt;
        if(trial%2) {at=a();bt=b();} else {bt=b();at=a();}
        if(trial>=0) {typed_move[trial]=at;compiled_move[trial]=bt;}
        restore_moved(native);restore_moved(sql); // Excluded preparation for the next transaction.
    }
    report("Typed three-edit commit",typed_move); report("SQL WITH three mutations",compiled_move);
    std::array<Time,9> direct{},sort{},aggregate{},rollback{},checkpoints{},restore{};
    for(int trial=0;trial<9;++trial) {
        direct[trial]=time_it([&]{for(int i=0;i<10000;++i){asm volatile("" ::: "memory");require(memory.replace<"items">(0,{0,"benchmark",i}));}});
        aggregate[trial]=time_it([&]{for(int i=0;i<1000;++i){asm volatile("" ::: "memory");require(Aggregate{}.execute(memory.view(),[&](auto r){check(r.n==4096 && r.total.has_value());checksum+=*r.total;}));}});
        sort[trial]=time_it([&]{for(int i=0;i<100;++i){asm volatile("" ::: "memory");int last=10001;unsigned count{};require(Sort{}.execute(memory.view(),[&](auto r){check(r.amount<=last);last=r.amount;++count;checksum+=r.id;},sort_work));check(count==10);}});
        rollback[trial]=time_it([&]{for(int i=0;i<100;++i){require(native.begin());require(native.replace<"items">(0,{0,"benchmark",i}));require(native.rollback());}});
        checkpoints[trial]=time_it([&]{require(snapshot.checkpoint(cp.data()));});
        restore[trial]=time_it([&]{require(snapshot.restore(cp.data()));});
    }
    report("Memory replace (CPU)",direct,10000);report("COUNT+SUM 4096 (CPU)",aggregate,1000);report("ORDER BY+LIMIT10 (CPU)",sort,100);
    report("Edit+rollback (CPU)",rollback,100);report("Snapshot checkpoint",checkpoints);report("Snapshot restore",restore);
    require(native.compact());
    std::array<Time,5> recovery_before{},compaction{},recovery_after{};
    off_t before{},after{};
    for(int trial=0;trial<5;++trial) {
        for(int batch=0;batch<100;++batch) {
            require(native.begin());for(int j=0;j<100;++j)require(native.replace<"items">(0,{0,"benchmark",batch*100+j}));require(native.commit());
        }
        before=bytes(np.data()); auto seq=native.committed_sequence();require(native.close());
        recovery_before[trial]=time_it([&]{require(native.open(np.data()));});
        compaction[trial]=time_it([&]{require(native.compact());});after=bytes(np.data());require(native.close());
        recovery_after[trial]=time_it([&]{require(native.open(np.data()));});check(native.committed_sequence()==seq);
        require(native.get_table<"items">().with_key(0,[](auto r){check(r.amount==9999);}));
    }
    report("WAL recover before compact",recovery_before);report("WAL compact",compaction);report("WAL recover after compact",recovery_after);
    std::print("10000 redundant edits in 100 transactions: WAL {} -> {} bytes; snapshot={} bytes; checksum={}\n", (long long)before,(long long)after,(long long)bytes(cp.data()),(unsigned long long)checksum);
    require(native.close());require(sql.close());require(::unlink(np.data())==0);require(::unlink(sp.data())==0);require(::unlink(cp.data())==0);require(::rmdir(dir.data())==0);
}
