#include <print>
#include <ctdb/sql_mutation.hpp>
#include <ctdb/uring.hpp>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
using T=ctdb::sql::create_table<"CREATE TABLE items (id INTEGER PRIMARY KEY, value INTEGER NOT NULL)">;
using S=ctdb::sql::catalog<T>;
using DB=ctdb::transactional_database<S,262144,4096>;
using Update=ctdb::sql::statement<"UPDATE items SET value = $1 WHERE id = 0 RETURNING id,value",S>;
using Clock=std::chrono::steady_clock;
void require(auto const& v){if(!bool(v)){std::print(stderr, "link benchmark failed\n");std::exit(1);}}
int main(int argc,char**argv){
    if(argc!=2) {std::println(stderr, "Usage: {} DIRECTORY",argv[0]);return 2;}
    char directory[4096],paths[2][4096];
    if(!ctdb::detail::disk::c_string(directory,{argv[1],"/ctdb-links-XXXXXX"}) ||
       !ctdb::detail::disk::c_string(paths[0],{directory,"/a.wal"})) {std::println(stderr, "Benchmark path too long or invalid");return 2;}
    require(::mkdtemp(directory));
    ctdb::uring_io sequential(false),linked(true);require(sequential.initialize()==0);require(linked.initialize()==0);
    DB a(sequential,{.preallocate_bytes=16*1024*1024}),b(linked,{.preallocate_bytes=16*1024*1024});
    require(ctdb::detail::disk::c_string(paths[0],{directory,"/a.wal"}));require(ctdb::detail::disk::c_string(paths[1],{directory,"/b.wal"}));
    unsigned k{};for(auto*db:{&a,&b}){require(db->create(paths[k++]));require(db->begin());for(int i=0;i<4096;++i)require(db->insert<"items">({i,i}));require(db->commit());}
    Update::workspace<1> work;std::array<double,201> x{},y{};
    auto time=[&](DB& db,int value){auto start=Clock::now();require(Update{}.execute(db,{.p1=value},work,[&](auto row){require(row.id==0&&row.value==value);}));return std::chrono::duration<double,std::micro>(Clock::now()-start).count();};
    for(int i=-10;i<201;++i){double p,q;if(i%2){p=time(a,i+10);q=time(b,i+10);}else{q=time(b,i+10);p=time(a,i+10);}if(i>=0){x[i]=p;y[i]=q;}}
    std::sort(x.begin(),x.end());std::sort(y.begin(),y.end());std::print("sequential_us={:.3f} linked_us={:.3f} sequential_p95_us={:.3f} linked_p95_us={:.3f} n=201\n", x[100],y[100],x[190],y[190]);
    k=0;for(auto*db:{&a,&b}){require(db->close());require(db->open(paths[k]));require(db->get_table<"items">().with_key(0,[](auto row){require(row.value==210);}));require(db->close());require(::unlink(paths[k++])==0);}require(::rmdir(directory)==0);
}
