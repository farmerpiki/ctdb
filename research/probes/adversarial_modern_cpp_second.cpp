#include <ctdb/sql_mutation.hpp>
#include <chrono>
#include <cstdio>
using Small=ctdb::sql::create_table<"CREATE TABLE items (id INTEGER PRIMARY KEY, amount INTEGER NOT NULL, label TEXT NOT NULL)",16>;
using Schema=ctdb::sql::catalog<Small>;
using Update=ctdb::sql::statement<"UPDATE items SET amount=amount+1",Schema>;
using One=ctdb::sql::statement<"INSERT INTO items VALUES ($1,$2,$3)",Schema>;
using Ordered=ctdb::sql::query<"SELECT id FROM items ORDER BY id LIMIT 1",Schema>;
template<size_t N> void tracking(){
 ctdb::sql::mutation_detail::touched_rows<N> touched;
 const auto begin=std::chrono::steady_clock::now();
 unsigned long sum=0;
 const unsigned repeats=1000000/N;
 for(unsigned r=0;r<repeats;++r){
  touched.clear();
  for(size_t i=0;i<N;++i){sum+=bool(touched.touch(0,i)); asm volatile("" : : "g"(&touched) : "memory");}
 }
 const auto ns=std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-begin).count();
 std::printf("touched %zu size %zu per_row_ns %.2f checksum %lu\n",N,sizeof(touched),ns/(repeats*N),sum);
}
int main(){
 std::printf("UPDATE work128=%zu touched128=%zu oneVALUES work128=%zu work1=%zu\n",sizeof(Update::workspace<128>),sizeof(ctdb::sql::mutation_detail::touched_rows<128>),sizeof(One::workspace<128>),sizeof(One::workspace<1>));
 ctdb::table<Small::row_type,4> t;
 (void)t.insert({2,0,"two"});(void)t.insert({1,0,"one"});
 Ordered::result_type scratch[1];
 const auto result=Ordered{}.execute(ctdb::sql::bind<Schema>(t),[](auto const& r){std::printf("row %d\n",r.id);},scratch);
 std::printf("ORDER BY LIMIT1 scratch1 success=%d workspace_exhausted=%d\n",bool(result),!result && result.error()==ctdb::error::workspace_exhausted);
 tracking<128>();tracking<1024>();tracking<4096>();
}
