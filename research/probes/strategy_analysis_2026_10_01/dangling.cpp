#include <ctdb/execution.hpp>
struct Source {
 using row_type=int;
 int value=7;
 template<class F> bool for_each_while(F&& f) const{return f(value);}
 template<class F> void read_scope(F&& f) const{f();}
};
int main(){auto rows=ctdb::execution::scan_strategy<Source>{Source{}};int total{};rows.for_each([&](int v){total+=v;});return total;}
