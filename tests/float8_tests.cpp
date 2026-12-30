#include <unistd.h>
#ifndef CTDB_USE_MODULES
#include <array>
#include <print>
#include <cstdlib>
#include <string>
#endif
#include <ctdb/api.hpp>

#define CHECK(...) do { if (!(__VA_ARGS__)) { std::println(stderr,"float8 line {}: {}",__LINE__,#__VA_ARGS__); std::abort(); } } while(false)

using Table=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY, n DOUBLE PRECISION NOT NULL, optional FLOAT8)">;
using Catalog=ctdb::sql::catalog<Table>;
using Insert=ctdb::sql::statement<"INSERT INTO t VALUES (1, ' 1004.30  ', NULL), (2, '-34.84', 'NaN'), (3, 42, 1.25)",Catalog>;
using Update=ctdb::sql::statement<"UPDATE t SET n='-0.0' WHERE id=1 RETURNING n",Catalog>;
using Read=ctdb::sql::query<"SELECT id,n,optional FROM t ORDER BY id",Catalog>;
using Arithmetic=ctdb::sql::query<"SELECT id,n*'-10' AS product,n+'-10' AS sum,n/'-10' AS quotient,n-'-10' AS difference FROM t WHERE n>'0.0' ORDER BY id",Catalog>;
using Comparison=ctdb::sql::query<"SELECT id FROM t WHERE '1004.3'>n ORDER BY id",Catalog>;
using InvalidComparison=ctdb::sql::query<"SELECT id FROM t WHERE n='xyz'",Catalog>;
using InvalidEmptyComparison=ctdb::sql::query<"SELECT id FROM t WHERE id=999 AND n='xyz'",Catalog>;
static_assert(std::same_as<decltype(Table::row_type::n),ctdb::floating_value>);
static_assert(std::same_as<decltype(Table::row_type::optional),std::optional<ctdb::floating_value>>);

int main() {
    CHECK(ctdb::floating_value::parse("  -INFinity \n")->value==-std::numeric_limits<double>::infinity());
    char dir[]="/tmp/ctdb-float8-XXXXXX";CHECK(::mkdtemp(dir));
    std::string path=std::string(dir)+"/wal";
    {
        ctdb::transactional_database<Catalog,8192,8> db;
        CHECK(db.create(path));
        Insert::workspace<8> work;auto inserted=Insert{}.execute(db,{},work,[](auto){});
        if(!inserted)std::println(stderr,"insert error: record={} storage={}",inserted.error().record?static_cast<int>(*inserted.error().record):-1,inserted.error().storage?static_cast<int>(*inserted.error().storage):-1);
        CHECK(inserted);
        CHECK(db.close());
    }
    {
        ctdb::transactional_database<Catalog,8192,8> db;
        CHECK(db.open(path));
        std::array<Read::workspace_type,8> work;int seen=0;
        CHECK(Read{}.execute(db.view(),[&](auto row) {
            ++seen;
            if(row.id==1)CHECK(row.n.value==1004.3 && !row.optional);
            if(row.id==2)CHECK(row.n.value==-34.84 && row.optional && std::isnan(row.optional->value));
            if(row.id==3)CHECK(row.n.value==42.0 && row.optional && row.optional->value==1.25);
        },work));
        CHECK(seen==3);
        std::array<Arithmetic::workspace_type,8> arithmetic_work;int arithmetic_rows=0;
        CHECK(Arithmetic{}.execute(db.view(),[&](auto row) {
            ++arithmetic_rows;
            CHECK(row.id==1 || row.id==3);
            auto const source=row.id==1?1004.3:42.0;
            CHECK(row.product.value==source*-10.0);
            CHECK(row.sum.value==source+-10.0);
            CHECK(row.quotient.value==source/-10.0);
            CHECK(row.difference.value==source- -10.0);
        },arithmetic_work));
        CHECK(arithmetic_rows==2);
        std::array<Comparison::workspace_type,8> comparison_work;int comparison_rows=0;
        CHECK(Comparison{}.execute(db.view(),[&](auto row){CHECK(row.id==2 || row.id==3);++comparison_rows;},comparison_work));
        CHECK(comparison_rows==2);
        CHECK(InvalidComparison{}.execute(db.view(),[](auto){}).error()==ctdb::error::invalid_text_representation);
        CHECK(InvalidEmptyComparison{}.execute(db.view(),[](auto){}).error()==ctdb::error::invalid_text_representation);
        Update::workspace<8> edits;int changed=0;
        CHECK(Update{}.execute(db,{},edits,[&](auto row){++changed;CHECK(std::signbit(row.n.value) && row.n.value==0.0);}));
        CHECK(changed==1);CHECK(db.close());
    }
    {
        ctdb::transactional_database<Catalog,8192,8> db;
        CHECK(db.open(path));
        int seen=0;
        db.get_table<"t">().for_each([&](auto const& row){if(row.id==1){++seen;CHECK(std::signbit(row.n.value));}});
        CHECK(seen==1);
        CHECK(db.close());
    }
    CHECK(::unlink(path.c_str())==0);CHECK(::rmdir(dir)==0);
}
