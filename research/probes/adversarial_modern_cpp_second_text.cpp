#include <ctdb/ctdb.hpp>
#include <chrono>
#include <cstdio>
template<size_t N> struct Row { [[=ctdb::primary_key{}]] int id; [[=ctdb::max_bytes{N}]] std::string_view text; };
template<size_t N> __attribute__((noinline)) void encode(typename ctdb::detail::row_codec<Row<N>>::stored_type& dst,Row<N> const& src) { dst=ctdb::detail::row_codec<Row<N>>::encode(src); }
template<size_t N> void run(){
 using C=ctdb::detail::row_codec<Row<N>>;
 typename C::stored_type out;
 Row<N> row{1,"a short string"};
 constexpr unsigned repeats=500000;
 auto start=std::chrono::steady_clock::now();
 for(unsigned i=0;i<repeats;++i){ row.id=i; encode<N>(out,row);asm volatile("" : : "g"(&out) : "memory");}
 auto ns=std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-start).count()/repeats;
 std::printf("text bound %zu owned size %zu encode_ns %.2f id %d\n",N,sizeof(out),ns,C::view(out).id);
}
int main(){run<16>();run<8192>();}
