#include <unistd.h>
#ifndef CTDB_USE_MODULES
#include <array>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <print>
#include <string>
#include <type_traits>
#endif
#include <ctdb/api.hpp>

#define CHECK(...) do { if (!(__VA_ARGS__)) { std::println(stderr,"real line {}: {}",__LINE__,#__VA_ARGS__); std::abort(); } } while(false)

using Table=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY, x REAL NOT NULL, y FLOAT(24), z FLOAT(53))">;
using Catalog=ctdb::sql::catalog<Table>;
using Insert=ctdb::sql::statement<"INSERT INTO t VALUES (1, '7.8', 1.25, 2.5), (2, '99.097', NULL, 3.5), (3, '0.09561', NULL, NULL), (4, '324.78', NULL, NULL)",Catalog>;
using Read=ctdb::sql::query<"SELECT id,x,y,z FROM t ORDER BY id",Catalog>;
using Aggregate=ctdb::sql::query<"SELECT SUM(x) AS s, AVG(x) AS a, MIN(x) AS lo, MAX(x) AS hi, VAR_POP(x) AS vp, STDDEV_SAMP(x) AS ss FROM t",Catalog>;
using Arithmetic=ctdb::sql::query<"SELECT x+1 AS plus_one, x*2 AS doubled FROM t WHERE id=1",Catalog>;
using Update=ctdb::sql::statement<"UPDATE t SET x='-0.0' WHERE id=1 RETURNING x",Catalog>;
static_assert(sizeof(ctdb::real_value)==4);
static_assert(std::same_as<decltype(Table::row_type::x),ctdb::real_value>);
static_assert(std::same_as<decltype(Table::row_type::y),std::optional<ctdb::real_value>>);
static_assert(std::same_as<decltype(Table::row_type::z),std::optional<ctdb::floating_value>>);

int main() {
    CHECK(ctdb::real_value::parse("  -INFinity \n")->value==-std::numeric_limits<float>::infinity());
    CHECK(!ctdb::real_value::parse("1e100"));
    CHECK(!ctdb::detail::fractional_cast<ctdb::real_value>(ctdb::floating_value(1e100)));
    CHECK(!ctdb::detail::fractional_cast<ctdb::real_value>(ctdb::floating_value(1e-100)));
    char dir[]="/tmp/ctdb-real-XXXXXX";CHECK(::mkdtemp(dir));
    std::string path=std::string(dir)+"/wal";
    {
        ctdb::transactional_database<Catalog,8192,8> db;
        CHECK(db.create(path));
        Insert::workspace<8> work;
        CHECK(Insert{}.execute(db,{},work,[](auto){}));
        CHECK(db.close());
    }
    {
        ctdb::transactional_database<Catalog,8192,8> db;
        CHECK(db.open(path));
        std::array<Read::workspace_type,8> work;int seen=0;
        CHECK(Read{}.execute(db.view(),[&](auto row){
            ++seen;
            if(row.id==1)CHECK(row.x.value==7.8f && row.y->value==1.25f && row.z->value==2.5);
            if(row.id==2)CHECK(row.x.value==99.097f && !row.y && row.z->value==3.5);
            if(row.id==3)CHECK(row.x.value==0.09561f && !row.y && !row.z);
            if(row.id==4)CHECK(row.x.value==324.78f);
        },work));CHECK(seen==4);
        std::array<Aggregate::workspace_type,8> aggregate_work;int aggregates=0;
        CHECK(Aggregate{}.execute(db.view(),[&](auto row){
            ++aggregates;
            static_assert(std::same_as<decltype(row.s),std::optional<ctdb::real_value>>);
            static_assert(std::same_as<decltype(row.a),std::optional<ctdb::floating_value>>);
            static_assert(std::same_as<decltype(row.lo),std::optional<ctdb::real_value>>);
            static_assert(std::same_as<decltype(row.vp),std::optional<ctdb::floating_value>>);
            CHECK(row.s && row.a && row.lo && row.hi && row.vp && row.ss);
            CHECK(row.s->value==431.7726f);
            CHECK(row.lo->value==0.09561f && row.hi->value==324.78f);
        },aggregate_work));CHECK(aggregates==1);
        std::array<Arithmetic::workspace_type,8> arithmetic_work;int arithmetic=0;
        CHECK(Arithmetic{}.execute(db.view(),[&](auto row){++arithmetic;CHECK(row.plus_one.value>8.7 && row.doubled.value>15.5);},arithmetic_work));CHECK(arithmetic==1);
        Update::workspace<8> edits;int changed=0;
        CHECK(Update{}.execute(db,{},edits,[&](auto row){++changed;CHECK(std::signbit(row.x.value));}));CHECK(changed==1);
        CHECK(db.close());
    }
    {
        ctdb::transactional_database<Catalog,8192,8> db;
        CHECK(db.open(path));int seen=0;
        db.get_table<"t">().for_each([&](auto const& row){if(row.id==1){++seen;CHECK(std::signbit(row.x.value) && row.x.value==0.0f);}});
        CHECK(seen==1);CHECK(db.close());
    }
    CHECK(::unlink(path.c_str())==0);CHECK(::rmdir(dir)==0);
}
