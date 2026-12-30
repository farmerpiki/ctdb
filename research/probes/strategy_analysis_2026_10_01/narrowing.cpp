#include <ctdb/execution.hpp>
struct Source {
 using row_type=int;
 int row=1;
 template<class F> constexpr bool for_each_while(F&& f) const{return f(row);}
 template<class F> constexpr bool with_key(int key,F&& f) const {if(row==key){f(row);return true;}return false;}
 template<class F> constexpr void read_scope(F&& f) const{f();}
};
constexpr bool wrong_key(){Source s;auto rows=ctdb::execution::scan(s)|ctdb::execution::by_key(4294967297ULL);int n{};rows.for_each([&](int){++n;});return n==1;}
static_assert(wrong_key());
