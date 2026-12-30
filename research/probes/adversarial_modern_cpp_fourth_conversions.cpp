#include <ctdb/exact_integer.hpp>
#include <cstdio>
#include <limits>
#include <type_traits>
using N=ctdb::numeric_integer;
void print(N value) {
    char buffer[N::decimal_capacity+1];
    auto converted=value.to_chars(buffer,buffer+sizeof(buffer));
    std::printf("%.*s\n",int(converted.ptr-buffer),buffer);
}
int main() {
    std::printf("double implicitly convertible: %d\n",std::is_convertible_v<double,N>);
    N fraction=1.75; print(fraction);
    __uint128_t high=__uint128_t{1}<<127;
    N wide_unsigned=high;print(wide_unsigned);
    std::printf("size: %zu, nothrow move: %d\n",sizeof(N),std::is_nothrow_move_constructible_v<N>);
}
