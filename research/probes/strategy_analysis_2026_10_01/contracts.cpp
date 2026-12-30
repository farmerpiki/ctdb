#include <ctdb/execution.hpp>
#include <print>
namespace ex=ctdb::execution;
struct Source {
 using row_type=int;
 static constexpr std::size_t capacity=2;
 int values[2]{1,2};
 mutable bool pinned=false;
 template<class F> constexpr bool for_each_while(F&& f) const {for(auto const& v:values)if(!f(v))return false;return true;}
 template<class F> constexpr bool with_key(int k,F&& f) const {for(auto const& v:values)if(v==k){f(v);return true;}return false;}
 template<class F> void read_scope(F&& f) const {pinned=true;f();pinned=false;}
};
constexpr bool access_slicing() {
 Source source;
 auto first=ex::scan(source)|ex::by_key(1);
 auto second=first|ex::by_key(2);
 auto all=first|ex::full_scan;
 int sum=0; second.for_each([&](int x){sum+=x;});
 int count=0; all.for_each([&](int){++count;});
 return sum==2 && count==2;
}
static_assert(access_slicing());
static_assert(std::constructible_from<ex::scan_strategy<Source>,Source&&>);
struct NotStrategy:ex::strategy_interface {};
static_assert(ex::strategy<NotStrategy>);
struct InvalidRule:ex::adaptor_interface {template<class S> int operator()(S&&) const {return 42;}};
static_assert(std::same_as<decltype(ex::scan(std::declval<Source const&>())|ex::prefer(InvalidRule{},ex::full_scan)),int>);
int main(){
 Source left,right;
 auto choice=ex::choose(true,ex::scan(left),ex::scan(right));
 bool unpinned=false;
 choice.read_scope([&]{choice.select_left=false;choice.for_each([&](int){unpinned=!right.pinned;});});
 std::println("access_slicing={} constructor_accepts_temporary=true prefer_returns_int=true choice_wrong_source_pinned={}",access_slicing(),unpinned);
}
