#include <stdckdint.h>
constexpr bool checked() {
    __int128_t x{};
    return !ckd_add(&x,__int128_t{2},__int128_t{3}) && x==5 &&
           !ckd_sub(&x,x,__int128_t{1}) && x==4 &&
           !ckd_mul(&x,x,__int128_t{2}) && x==8;
}
static_assert(checked());
