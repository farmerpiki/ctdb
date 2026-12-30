#include <print>
#include <ctdb/ctdb.hpp>
#include <chrono>
#include <cstdio>
#include <string>
template<std::size_t N> struct Row {
    [[=ctdb::primary_key{}]] int id;
    [[=ctdb::max_bytes{N}]] std::string_view label;
};
template<std::size_t N> using Codec=ctdb::detail::row_codec<Row<N>>;
template<std::size_t N> [[gnu::noinline]] void staged(typename Codec<N>::stored_type& out,Row<N> const& row) { [[indeterminate]] auto owned=Codec<N>::encode(row);out=owned; }
template<std::size_t N> [[gnu::noinline]] void direct(typename Codec<N>::stored_type& out,Row<N> const& row) { Codec<N>::assign_unaliased(out,row); }
template<std::size_t N> void measure(std::size_t length) {
    const std::string text(length,'x');Row<N> row{0,text};typename Codec<N>::stored_type out;
    for(int method=0;method<2;++method){
        const auto start=std::chrono::steady_clock::now();
        for(int i=0;i<100000;++i){row.id=i;if(method)direct<N>(out,row);else staged<N>(out,row);asm volatile("" : : "g"(&out) : "memory");}
        const auto ns=std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-start).count()/100000;
        const auto result=Codec<N>::view(out);if(result.id!=99999 || result.label!=text)std::abort();
        std::print("bound={} length={} method={} ns={:.3f}\n", N,length,method?"direct":"staged",ns);
    }
}
int main(){for(int i=0;i<3;++i){std::print("repeat={}\n", i+1);measure<16>(0);measure<16>(14);measure<16>(16);measure<8192>(0);measure<8192>(14);measure<8192>(8192);}}
