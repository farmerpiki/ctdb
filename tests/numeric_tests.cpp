#include <unistd.h>
#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdio>
#include <cstdlib>
#endif
#include <ctdb/storage_api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::print(stderr, "numeric line {}: {}\n", __LINE__,#__VA_ARGS__);std::abort();}}while(false)
using N=ctdb::numeric_integer;
static_assert(!std::is_constructible_v<N,double> && !std::is_convertible_v<double,N>);
static_assert(!std::is_constructible_v<N,__uint128_t> && !std::is_convertible_v<__uint128_t,N>);
static_assert(!std::is_constructible_v<N,bool>);
static_assert(std::is_nothrow_constructible_v<N,__int128_t> && std::is_nothrow_copy_constructible_v<N>);
constexpr auto upper=N::parse("170141183460469231731687303715884105727");
constexpr auto lower=N::parse("-170141183460469231731687303715884105728");
static_assert(upper && lower && upper->is_small() && lower->is_small());
static_assert([] {N x;return N::add(*upper,1,x) && !x.is_small() && N::subtract(x,1,x) && x==*upper && x.is_small();}());
static_assert([] {N x;return N::subtract(*lower,1,x) && !x.is_small() && N::add(x,1,x) && x==*lower;}());
static_assert([] {
    constexpr std::string_view decimal="1000000000000000000000000000000000000000000000001";
    auto const value=N::parse(decimal);
    std::array<char,64> text{};
    auto const end=value->to_chars(text.data(),text.data()+text.size());
    return end.ec==std::errc{} && std::string_view(text.data(),end.ptr)==decimal;
}());
void equal_text(N const& value,std::string_view expected) {
    std::array<char,N::decimal_capacity+1> text;
    auto end=value.to_chars(text.data(),text.data()+text.size());
    CHECK(end.ec==std::errc{} && std::string_view(text.data(),end.ptr)==expected);
    CHECK(N::parse(expected)==value);
}
struct example {std::string_view a,b,sum,difference,product;};
constexpr example cases[]{
#include "numeric_cases.inc"
};
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n BIGINT,flag BOOLEAN)">;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
template<ctdb::sql::fixed_string SQL>using S=ctdb::sql::statement<SQL,C>;
int main() {
    allocation_probe::scope probe;
    for(auto const& item:cases) {
        auto a=N::parse(item.a),b=N::parse(item.b);CHECK(a && b);
        for(auto [operation,expected]:std::array{std::pair{N::add,item.sum},std::pair{N::subtract,item.difference},std::pair{N::multiply,item.product}}) {
            N value=42;
            auto ok=operation(*a,*b,value);
            if(expected.empty()) {CHECK(!ok && value==42);}
            else {CHECK(ok);equal_text(value,expected);}
        }
        CHECK((*a<=>*b)==(N::parse(item.difference)->operator<=>(0)));
        equal_text(*a,item.a); equal_text(*b,item.b);
    }
    CHECK(!N::parse("") && !N::parse("-") && !N::parse("1.5") && !N::parse(" 1") && !N::parse("1x"));
    CHECK(N::parse("-000")==N{0} && N::parse("+001")==N{1});
    std::array<char,N::decimal_capacity+10> leading_zeroes;leading_zeroes.fill('0');leading_zeroes.back()='1';
    CHECK(N::parse(std::string_view(leading_zeroes.data(),leading_zeroes.size()))==N{1});
    CHECK(!N::parse("100000000+1") && !N::parse("100000000 1"));
    char tiny[]="abc";CHECK(upper->to_chars(tiny,tiny+2).ec==std::errc::value_too_large && std::string_view(tiny)=="abc");
    using Small=ctdb::exact_integer<5>;
    auto max=Small::parse("999999999999999999999999999999999999999999999");CHECK(max);
    auto saved=*max;CHECK(!Small::add(*max,1,*max) && *max==saved);
    CHECK(!Small::parse("1000000000000000000000000000000000000000000000"));
    char dir[]="/dev/shm/ctdb-numeric-XXXXXX";CHECK(::mkdtemp(dir));
    std::array<char,256> path{};CHECK(ctdb::detail::disk::c_string(path, {dir, "/wal"}));
    ctdb::transactional_database<C,8192,8> db;CHECK(db.create(path.data()));CHECK(db.begin());
    CHECK(db.insert<"t">({1,INT64_MAX,true}));CHECK(db.insert<"t">({2,INT64_MAX,true}));
    CHECK(db.insert<"t">({3,-1,false}));CHECK(db.insert<"t">({4,{},false}));
    CHECK(db.commit());
    using Sum=Q<"SELECT SUM(n) AS total FROM t">;
    static_assert(std::same_as<decltype(Sum::result_type::total),std::optional<N>>);
    std::array<Sum::workspace_type,8> scratch;
    int count{};CHECK(Sum{}.execute(db.view(),{},[&](auto r){++count;CHECK(r.total);equal_text(*r.total,"18446744073709551613");},scratch));CHECK(count==1);
    using RoundedSum=Q<"SELECT ROUND(SUM(n)) AS total FROM t">;
    count=0;CHECK(RoundedSum{}.execute(db.view(),{},[&](auto r){++count;CHECK(r.total);equal_text(*r.total,"18446744073709551613");}));CHECK(count==1);
    using Group=Q<"SELECT flag,COALESCE(SUM(n),0)+1 AS total FROM t GROUP BY flag HAVING SUM(n)>0 ORDER BY total">;
    std::array<Group::workspace_type,8> groups;
    count=0;CHECK(Group{}.execute(db.view(),{},[&](auto r){++count;CHECK(r.flag==true);equal_text(r.total,"18446744073709551615");},groups));CHECK(count==1);
    using Empty=Q<"SELECT SUM(n) AS total FROM t WHERE id=99">;
    count=0;CHECK(Empty{}.execute(db.view(),{},[&](auto r){++count;CHECK(!r.total);}));CHECK(count==1);
    using Chain=S<"WITH sums AS(SELECT flag,SUM(n) AS n FROM t GROUP BY flag), squares AS(SELECT flag,n*n AS n FROM sums) SELECT SUM(n) AS total,MIN(n) AS lo,MAX(n) AS hi FROM squares">;
    Chain::workspace<8> chain;
    count=0;CHECK(Chain{}.execute(db,{},chain,[&](auto r){++count;CHECK(r.total && !r.total->is_small());equal_text(*r.total,"340282366920938463389587631136930004997");CHECK(r.lo==N{1});}));CHECK(count==1);
    using Filter=Q<"SELECT SUM(n) FILTER(WHERE flag) AS total,CASE WHEN SUM(n)>0 THEN NULLIF(SUM(n),0) ELSE 0 END AS chosen FROM t">;
    count=0;CHECK(Filter{}.execute(db.view(),{},[&](auto r){++count;equal_text(*r.total,"18446744073709551614");equal_text(*r.chosen,"18446744073709551613");}));CHECK(count==1);
    using Overflow=Q<"SELECT SUM(n)+$1 AS total FROM t">;
    static_assert(std::same_as<decltype(Overflow::parameters::p1),std::optional<N>>);
    std::array<char,N::decimal_capacity> nines;nines.fill('9');
    auto maximum=N::parse(std::string_view(nines.data(),nines.size()));CHECK(maximum);
    auto failure=Overflow{}.execute(db.view(),{*maximum},[](auto){CHECK(false);});
    CHECK(!failure && failure.error()==ctdb::error::numeric_overflow);
    using Keys=S<"WITH sums AS(SELECT flag,SUM(n) AS n FROM t GROUP BY flag) SELECT DISTINCT n,COUNT(*) AS count FROM sums GROUP BY n ORDER BY n">;
    Keys::workspace<8> keys;
    count=0;CHECK(Keys{}.execute(db,{},keys,[&](auto r){CHECK(r.count==1);CHECK(r.n==(count?*N::parse("18446744073709551614"):N{-1}));++count;}));CHECK(count==2);
    using Sorted=S<"WITH vals AS(SELECT id,SUM(n) AS n FROM t GROUP BY id), cubes AS(SELECT id,n*n*n AS n FROM vals) SELECT id,n FROM cubes ORDER BY n DESC NULLS FIRST,id DESC">;
    Sorted::workspace<8> sorted;
    count=0;CHECK(Sorted{}.execute(db,{},sorted,[&](auto r){constexpr std::array ids{4,2,1,3};CHECK(r.id==ids[count++]);if(r.id==4)CHECK(!r.n);else if(r.id==3)CHECK(r.n==N{-1});else CHECK(r.n && !r.n->is_small());}));CHECK(count==4);
    using Unique=S<"WITH vals AS(SELECT id,SUM(n) AS n FROM t GROUP BY id), cubes AS(SELECT id,n*n*n AS n FROM vals) SELECT DISTINCT n FROM cubes GROUP BY id,n ORDER BY n ASC NULLS LAST">;
    Unique::workspace<8> unique;
    count=0;CHECK(Unique{}.execute(db,{},unique,[&](auto r){if(count==0)CHECK(r.n==N{-1});else if(count==1)CHECK(r.n && !r.n->is_small());else CHECK(!r.n);++count;}));CHECK(count==3);
    CHECK(db.close());CHECK(::unlink(path.data())==0);CHECK(::rmdir(dir)==0);
    CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
