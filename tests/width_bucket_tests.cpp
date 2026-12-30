#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#include "upstream/support.hpp"
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,v NUMERIC,n INTEGER)",8>;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
constexpr bool exact_buckets() {
    auto const small=ctdb::decimal_value::parse("0.0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000001");
    auto const huge=ctdb::decimal_value::parse("1e100");
    if(!small || !huge)return false;
    auto const a=ctdb::width_bucket(ctdb::decimal_value(0),huge->negated(),*small,10);
    auto const b=ctdb::width_bucket(*small,ctdb::decimal_value(0),*huge,10);
    ctdb::numeric_integer quotient=42;
    bool const divided=ctdb::numeric_integer::divide(ctdb::numeric_integer(-7),ctdb::numeric_integer(3),quotient);
    return a && *a==10 && b && *b==1 && divided && quotient==ctdb::numeric_integer(-2);
}
static_assert(exact_buckets());
static_assert(ctdb::width_bucket(ctdb::floating_value(3),ctdb::floating_value(0),ctdb::floating_value(10),4)==2);
void exact_division() {
    using N=ctdb::numeric_integer;
    for(auto const [a,b,q,r]:std::array{std::array{-7,3,-2,-1},std::array{7,-3,-2,1},std::array{-7,-3,2,-1}}) {
        N quotient=42,remainder=42;
        require(N::divide(N(a),N(b),quotient) && quotient==N(q));
        require(N::remainder(N(a),N(b),remainder) && remainder==N(r));
    }
    N quotient=42;
    require(!N::divide(N(1),N{},quotient) && quotient==N(42));
    auto const minimum=N(std::numeric_limits<__int128_t>::min());
    require(N::divide(minimum,N(-1),quotient) && quotient==*N::parse("170141183460469231731687303715884105728") && !quotient.is_small());
    auto const large=*N::parse("1000000000000000000000000000000000000000000000000");
    require(N::divide(large,N(3),quotient) && quotient==*N::parse("333333333333333333333333333333333333333333333333"));
    N remainder;require(N::remainder(large,N(3),remainder) && remainder==N(1));
    N negative;require(N::subtract(N{},large,negative));
    require(N::divide(negative,N(3),quotient) && quotient==*N::parse("-333333333333333333333333333333333333333333333333"));
    N alias=-7;require(N::divide(alias,N(3),alias) && alias==N(-2));
}
void durable_buckets() {
    char directory[]="/dev/shm/ctdb-width-bucket-XXXXXX";require(::mkdtemp(directory));
    std::array<char,256> path;require(ctdb::detail::disk::c_string(path,{directory,"/data.wal"}));
    ctdb::transactional_database<C,4096,8> db;require(db.create(path.data()));require(db.begin());
    require(db.insert<"t">({1,ctdb::decimal_value(3),4}));require(db.insert<"t">({2,ctdb::decimal_value(8),0}));require(db.commit());
    using Update=ctdb::sql::statement<"UPDATE t SET v=width_bucket(v,0,10,n)::NUMERIC RETURNING v",C>;
    Update::workspace<8> update;unsigned rows{};auto const sequence=db.committed_sequence();
    auto const rejected=Update{}.execute(db,{},update,[&](auto const&){++rows;});
    require(!rejected && rejected.error().record==ctdb::error::invalid_width_bucket_argument && rows==0);
    require(db.committed_sequence()==sequence && !db.in_transaction());
    require(db.get_table<"t">().with_key(1,[](auto const& row){require(row.v==ctdb::decimal_value(3));}));
    using With=ctdb::sql::statement<"WITH a AS (UPDATE t SET v=width_bucket(v,0,10,n)::NUMERIC WHERE id=1 RETURNING id,v) SELECT width_bucket(v,0,10,5) AS v FROM a",C>;
    With::workspace<8> with;
    require(With{}.execute(db,{},with,[&](auto const& row){++rows;require(row.v==2);}));require(rows==1);
    using Insert=ctdb::sql::statement<"INSERT INTO t VALUES(3,width_bucket(5.0,0,10,10)::NUMERIC,4) RETURNING width_bucket(v,0,10,5) AS v",C>;
    Insert::workspace<8> insert;rows=0;
    require(Insert{}.execute(db,{},insert,[&](auto const& row){++rows;require(row.v==4);}));require(rows==1);
    require(db.compact());require(db.close());require(db.open(path.data()));
    require(db.get_table<"t">().with_key(1,[](auto const& row){require(row.v==ctdb::decimal_value(2));}));
    require(db.get_table<"t">().with_key(3,[](auto const& row){require(row.v==ctdb::decimal_value(6));}));
    require(db.close());require(::unlink(path.data())==0);require(::rmdir(directory)==0);
}
int main(int argc,char** argv) {
    bool const script=argc==2 && std::string_view(argv[1])=="--postgres-script";
    bool const oracle=argc==2 && std::string_view(argv[1])=="--postgres-expected";
    require(argc==1 || script || oracle);
    ctdb::table<T::row_type,8> table;
    require(table.insert({1,ctdb::decimal_value(3),4}));require(table.insert({2,ctdb::decimal_value(8),0}));require(table.insert({3,std::nullopt,1}));
    auto db=ctdb::sql::bind<C>(table);
    if(script)std::println("CREATE TABLE t(id INTEGER PRIMARY KEY,v NUMERIC,n INTEGER); INSERT INTO t VALUES(1,3,4),(2,8,0),(3,NULL,1);");
    allocation_probe::scope allocations;
    unsigned cases{};
    auto check=[&]<ctdb::sql::fixed_string SQL>(std::int32_t expected) {
        ++cases;
        if(script){std::println("\\echo CASE bucket_{}\n{};",cases,SQL.view());return;}
        if(oracle)std::println("CASE bucket_{}",cases);
        unsigned rows{};
        require(Q<SQL>{}.execute(db,[&](auto const& row){++rows;require(row.v==expected);if(oracle)std::println("{}",ctdb::sql::detail::unbox(row.v));}));require(rows==1);
    };
    check.template operator()<"SELECT width_bucket(-1.0,0,10,5) AS v">(0);
    check.template operator()<"SELECT width_bucket(0.0,0,10,5) AS v">(1);
    check.template operator()<"SELECT width_bucket(2.0,0,10,5) AS v">(2);
    check.template operator()<"SELECT width_bucket(10.0,0,10,5) AS v">(6);
    check.template operator()<"SELECT width_bucket(11.0,10,0,5) AS v">(0);
    check.template operator()<"SELECT width_bucket(10.0,10,0,5) AS v">(1);
    check.template operator()<"SELECT width_bucket(8.0,10,0,5) AS v">(2);
    check.template operator()<"SELECT width_bucket(0.0,10,0,5) AS v">(6);
    check.template operator()<"SELECT width_bucket(0,-1e100::NUMERIC,1,10) AS v">(10);
    check.template operator()<"SELECT width_bucket(1,1e100::NUMERIC,0,10) AS v">(10);
    check.template operator()<"SELECT width_bucket(0,-1e100::FLOAT8,1,10) AS v">(10);
    check.template operator()<"SELECT width_bucket(1,1e100::FLOAT8,0,10) AS v">(10);
    check.template operator()<"SELECT width_bucket(10.5::FLOAT8,-1.797e308::FLOAT8,1.797e308::FLOAT8,2) AS v">(2);
    check.template operator()<"SELECT width_bucket(10.5::FLOAT8,1.797e308::FLOAT8,-1.797e308::FLOAT8,3) AS v">(2);
    check.template operator()<"SELECT width_bucket(0::FLOAT8,0,5e-324::FLOAT8,4) AS v">(1);
    check.template operator()<"SELECT width_bucket(5e-324::FLOAT8,0,5e-324::FLOAT8,4) AS v">(5);
    check.template operator()<"SELECT width_bucket('Infinity'::FLOAT8,1,10,10) AS v">(11);
    check.template operator()<"SELECT width_bucket('-Infinity'::FLOAT8,1,10,10) AS v">(0);
    check.template operator()<"SELECT width_bucket('Infinity'::FLOAT8,10,1,10) AS v">(0);
    check.template operator()<"SELECT width_bucket(0::FLOAT8,0,1,2147483647) AS v">(1);
    check.template operator()<"SELECT width_bucket(1::FLOAT8,1,0,2147483647) AS v">(1);
    check.template operator()<"SELECT width_bucket(9007199254740993::BIGINT,9007199254740992::BIGINT,9007199254740994::BIGINT,2) AS v">(1);
    check.template operator()<"SELECT width_bucket(9007199254740993::NUMERIC,9007199254740992::NUMERIC,9007199254740994::NUMERIC,2) AS v">(2);
    check.template operator()<"SELECT width_bucket('5','0','10',10) AS v">(6);
    check.template operator()<"SELECT width_bucket(v,0,10,n)+1 AS v FROM t WHERE id=1">(3);
    check.template operator()<"SELECT width_bucket(sum(v),0,20,4) AS v FROM t WHERE id<3">(3);
    check.template operator()<"SELECT width_bucket(sum(id::BIGINT),0,10,5) AS v FROM t">(4);
    check.template operator()<"SELECT width_bucket(v,0,10,CASE WHEN n>0 THEN n ELSE 1 END) AS v FROM t WHERE id=1">(2);
    require(cases==28);if(script || oracle)return 0;
    unsigned rows{};
    require(Q<"SELECT width_bucket(NULL::NUMERIC,0,10,0) AS v,width_bucket(1,0,10,NULL) AS n">{}.execute(db,[&](auto const& row){++rows;require(!row.v && !row.n);}));require(rows==1);
    auto error=[&]<ctdb::sql::fixed_string SQL>(ctdb::error expected) {
        rows=0;auto const result=Q<SQL>{}.execute(db,[&](auto const&){++rows;});require(!result && result.error()==expected && rows==0);
    };
    error.template operator()<"SELECT width_bucket(v,0,10,n) AS v FROM t ORDER BY id">(ctdb::error::invalid_width_bucket_argument);
    error.template operator()<"SELECT width_bucket(1::FLOAT8,0,1,2147483647)">(ctdb::error::numeric_overflow);
    error.template operator()<"SELECT width_bucket(1.0,0,1,2147483647)">(ctdb::error::numeric_overflow);
    error.template operator()<"SELECT width_bucket(1.0,0,0,5)">(ctdb::error::invalid_width_bucket_argument);
    error.template operator()<"SELECT width_bucket('NaN'::FLOAT8,0,1,5)">(ctdb::error::invalid_width_bucket_argument);
    error.template operator()<"SELECT width_bucket(0::FLOAT8,'Infinity'::FLOAT8,1,5)">(ctdb::error::invalid_width_bucket_argument);
    using Dynamic=Q<"SELECT width_bucket($1::NUMERIC,$2,$3,$4) AS v">;
    rows=0;require(Dynamic{}.execute(db,{.p1=ctdb::decimal_value(3),.p2=ctdb::decimal_value(0),.p3=ctdb::decimal_value(10),.p4=4},[&](auto const& row){++rows;require(row.v==2);}));require(rows==1);
    static_assert(Q<"SELECT width_bucket(v,0,10,n) AS v FROM t WHERE id=1">::uses_primary_key_lookup);
    using Groups=Q<"SELECT width_bucket(v,0,10,5) AS v,count(*) AS n FROM t WHERE v IS NOT NULL GROUP BY width_bucket(v,0,10,5) ORDER BY v">;
    std::array<Groups::workspace_type,8> groups;rows=0;
    require(Groups{}.execute(db,[&](auto const& row){++rows;require(row.n==1 && row.v==(rows==1?2:5));},groups));require(rows==2);
    exact_division();
    durable_buckets();
    require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
