#include <ctdb/transactions.hpp>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>
using T=ctdb::sql::create_table<"CREATE TABLE t(id BIGINT PRIMARY KEY, n BIGINT)">;
using C=ctdb::sql::catalog<T>;
void require(auto const& result){if(!result)std::abort();}
template<std::size_t N>void measure(char const* path){
 static ctdb::transactional_database<C,128,N> db;
 require(db.create(path));
 constexpr int count=1000;
 auto run=[&](bool rollback){auto start=std::chrono::steady_clock::now();for(int i=0;i<count;++i){require(db.begin());if(rollback)require(db.rollback());else require(db.commit());}return std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-start).count()/count;};
 (void)run(true);auto rollback=run(true),commit=run(false);
 std::printf("capacity=%zu empty_begin_rollback_ns=%.1f empty_begin_commit_ns=%.1f db_bytes=%zu\n",N,rollback,commit,sizeof(db));
 require(db.close());require(::unlink(path)==0);
}
int main(){char directory[]="/dev/shm/ctdb-empty-rollback-XXXXXX";if(!::mkdtemp(directory))return 1;char path[256];std::snprintf(path,sizeof(path),"%s/db",directory);measure<16>(path);measure<1024>(path);measure<32768>(path);require(::rmdir(directory)==0);}
