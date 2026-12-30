#include <ctdb/api.hpp>
#pragma GCC diagnostic error "-Wunused-result"
void misuse() {ctdb::numeric_integer a{1},b{2},out;ctdb::numeric_integer::add(a,b,out);}
