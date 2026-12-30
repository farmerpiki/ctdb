#include <unistd.h>
#ifndef CTDB_USE_MODULES
#include <array>
#include <cstdlib>
#include <print>
#include <string>
#endif
#include <ctdb/api.hpp>

#define CHECK(...) do { if (!(__VA_ARGS__)) { std::println(stderr,"decimal storage line {}: {}",__LINE__,#__VA_ARGS__); std::abort(); } } while(false)

using Table=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY, amount NUMERIC NOT NULL, adjustment DECIMAL)">;
using Catalog=ctdb::sql::catalog<Table>;
using Insert=ctdb::sql::statement<"INSERT INTO t VALUES (1, 1.2300, NULL), (2, '-100000000000000000000.01', 42), (3, 0, 2.5)",Catalog>;
using Update=ctdb::sql::statement<"UPDATE t SET amount='-0.000', adjustment=3.125 WHERE id=1 RETURNING amount,adjustment",Catalog>;
using BadInsert=ctdb::sql::statement<"INSERT INTO t VALUES (4, 'not-a-number', NULL)",Catalog>;
using Read=ctdb::sql::query<"SELECT id,amount,adjustment FROM t ORDER BY id",Catalog>;
using Filter=ctdb::sql::query<"SELECT id FROM t WHERE amount < -1.5 OR amount = '1.2300' ORDER BY id",Catalog>;
using BadFilter=ctdb::sql::query<"SELECT id FROM t WHERE id=999 AND amount='not-a-number'",Catalog>;
using OverflowFilter=ctdb::sql::query<"SELECT id FROM t WHERE id=999 AND amount=1e300",Catalog>;
using Arithmetic=ctdb::sql::query<"SELECT amount+adjustment AS added, amount-adjustment AS subtracted, amount*adjustment AS multiplied FROM t WHERE id=3",Catalog>;
using Aggregate=ctdb::sql::query<"SELECT SUM(amount) AS total, MIN(amount) AS least, MAX(amount) AS greatest FROM t",Catalog>;
using Divide=ctdb::sql::query<"SELECT adjustment / 2 AS quotient FROM t WHERE id=3",Catalog>;
using Average=ctdb::sql::query<"SELECT AVG(adjustment) AS mean FROM t",Catalog>;
using ZeroDivide=ctdb::sql::query<"SELECT amount / 0 AS quotient FROM t",Catalog>;
using Modulo=ctdb::sql::query<"SELECT -7.777::numeric % 2.5::numeric AS remainder",Catalog>;
using ModFunction=ctdb::sql::query<"SELECT MOD(-7.777::numeric, 2.5::numeric) AS remainder",Catalog>;
using ZeroModulo=ctdb::sql::query<"SELECT amount % 0 AS remainder FROM t",Catalog>;
using Rounded=ctdb::sql::query<"SELECT ROUND(-7.777::numeric, 1) AS tenths, ROUND(123.45::numeric, -1) AS tens, ROUND(4.2::numeric, 2) AS padded",Catalog>;
static_assert(std::same_as<decltype(Table::row_type::amount),ctdb::decimal_value>);
static_assert(std::same_as<decltype(Table::row_type::adjustment),std::optional<ctdb::decimal_value>>);

int main() {
    {
        auto const largest=ctdb::decimal_value::parse(std::string(ctdb::decimal_value::precision,'9'));
        CHECK(largest);
        ctdb::decimal_value out;
        CHECK(!ctdb::decimal_value::add(*largest,ctdb::decimal_value(1),out));
        CHECK(ctdb::decimal_value::subtract(*ctdb::decimal_value::parse("1.20"),*ctdb::decimal_value::parse("2.3"),out));
        CHECK(out==ctdb::decimal_value::parse("-1.10"));
        CHECK(ctdb::decimal_value::modulo(*ctdb::decimal_value::parse("-7.777"),*ctdb::decimal_value::parse("2.5"),out));
        CHECK(out==ctdb::decimal_value::parse("-0.277"));
        auto const wide=ctdb::decimal_value::parse(std::string(50,'9'));
        CHECK(wide && ctdb::decimal_value::modulo(*wide,ctdb::decimal_value(7),out));
        CHECK(out==ctdb::decimal_value(1));
        CHECK(ctdb::decimal_value::modulo(wide->negated(),ctdb::decimal_value(7),out));
        CHECK(out==ctdb::decimal_value(-1));
        CHECK(ctdb::decimal_value::parse("123.45")->rounded(-1)==ctdb::decimal_value::parse("120"));
        CHECK(ctdb::decimal_value::parse("2.55")->rounded(1)==ctdb::decimal_value::parse("2.6"));
        CHECK(ctdb::decimal_value::parse("-2.55")->rounded(1)==ctdb::decimal_value::parse("-2.6"));
        auto const quotient=ctdb::decimal_value::divide(*ctdb::decimal_value::parse("1.23"),*ctdb::decimal_value::parse("2.0"));
        CHECK(quotient);
        std::array<char,ctdb::decimal_value::text_capacity> buffer{};
        auto const rendered=quotient->to_chars(buffer.data(),buffer.data()+buffer.size());
        CHECK(std::string_view(buffer.data(),rendered.ptr)=="0.61500000000000000000");
    }
    char dir[]="/tmp/ctdb-decimal-XXXXXX";CHECK(::mkdtemp(dir));
    std::string path=std::string(dir)+"/wal";
    {
        ctdb::transactional_database<Catalog,8192,8> db;CHECK(db.create(path));
        Insert::workspace<8> work;CHECK(Insert{}.execute(db,{},work,[](auto){}));
        CHECK(db.close());
    }
    {
        ctdb::transactional_database<Catalog,8192,8> db;CHECK(db.open(path));
        std::array<Read::workspace_type,8> work;int seen=0;
        CHECK(Read{}.execute(db.view(),[&](auto row) {
            ++seen;
            std::array<char,ctdb::decimal_value::text_capacity> buffer{};
            auto const formatted=row.amount.to_chars(buffer.data(),buffer.data()+buffer.size());
            auto const value=std::string_view(buffer.data(),formatted.ptr);
            if(row.id==1)CHECK(value=="1.2300" && !row.adjustment);
            if(row.id==2)CHECK(value=="-100000000000000000000.01" && row.adjustment && *row.adjustment==ctdb::decimal_value(42));
            if(row.id==3)CHECK(value=="0" && row.adjustment && *row.adjustment==*ctdb::decimal_value::parse("2.5"));
        },work));
        CHECK(seen==3);
        std::array<Arithmetic::workspace_type,8> arithmetic_work;int computed=0;
        CHECK(Arithmetic{}.execute(db.view(),[&](auto row){
            ++computed;
            CHECK(row.added==ctdb::decimal_value::parse("2.5"));
            CHECK(row.subtracted==ctdb::decimal_value::parse("-2.5"));
            CHECK(row.multiplied==ctdb::decimal_value::parse("0.0"));
        },arithmetic_work));CHECK(computed==1);
        std::array<Aggregate::workspace_type,8> aggregate_work;int aggregated=0;
        CHECK(Aggregate{}.execute(db.view(),[&](auto row){
            ++aggregated;
            static_assert(std::same_as<decltype(row.total),std::optional<ctdb::decimal_value>>);
            CHECK(row.total==ctdb::decimal_value::parse("-99999999999999999998.7800"));
            CHECK(row.least==ctdb::decimal_value::parse("-100000000000000000000.01"));
            CHECK(row.greatest==ctdb::decimal_value::parse("1.2300"));
        },aggregate_work));CHECK(aggregated==1);
        std::array<Divide::workspace_type,8> divide_work;int divided=0;
        CHECK(Divide{}.execute(db.view(),[&](auto row){++divided;CHECK(row.quotient==ctdb::decimal_value::parse("1.25"));},divide_work));CHECK(divided==1);
        std::array<Average::workspace_type,8> average_work;int averaged=0;
        CHECK(Average{}.execute(db.view(),[&](auto row){
            ++averaged;CHECK(row.mean==ctdb::decimal_value::parse("22.25"));
            std::array<char,ctdb::decimal_value::text_capacity> buffer{};
            auto const rendered=row.mean->to_chars(buffer.data(),buffer.data()+buffer.size());
            CHECK(std::string_view(buffer.data(),rendered.ptr)=="22.2500000000000000");
        },average_work));CHECK(averaged==1);
        std::array<ZeroDivide::workspace_type,8> zero_work;
        CHECK(ZeroDivide{}.execute(db.view(),[](auto){},zero_work).error()==ctdb::error::division_by_zero);
        int modulo_rows=0;
        CHECK(Modulo{}.execute(db.view(),[&](auto row){++modulo_rows;CHECK(row.remainder==ctdb::decimal_value::parse("-0.277"));}));
        CHECK(modulo_rows==1);
        int function_rows=0;
        CHECK(ModFunction{}.execute(db.view(),[&](auto row){++function_rows;CHECK(row.remainder==ctdb::decimal_value::parse("-0.277"));}));
        CHECK(function_rows==1);
        std::array<ZeroModulo::workspace_type,8> zero_modulo_work;
        CHECK(ZeroModulo{}.execute(db.view(),[](auto){},zero_modulo_work).error()==ctdb::error::division_by_zero);
        int rounded_rows=0;
        CHECK(Rounded{}.execute(db.view(),[&](auto row){
            ++rounded_rows;
            CHECK(row.tenths==ctdb::decimal_value::parse("-7.8"));
            CHECK(row.tens==ctdb::decimal_value::parse("120"));
            std::array<char,ctdb::decimal_value::text_capacity> buffer{};
            auto const rendered=row.padded.to_chars(buffer.data(),buffer.data()+buffer.size());
            CHECK(std::string_view(buffer.data(),rendered.ptr)=="4.20");
        }));CHECK(rounded_rows==1);
        BadInsert::workspace<8> bad_work;
        auto bad_insert=BadInsert{}.execute(db,{},bad_work,[](auto){});
        CHECK(!bad_insert && bad_insert.error().record==ctdb::error::invalid_text_representation);
        CHECK(db.get_table<"t">().size()==3);
        std::array<Filter::workspace_type,8> filter_work;int matched=0;
        CHECK(Filter{}.execute(db.view(),[&](auto row){CHECK(row.id==1 || row.id==2);++matched;},filter_work));
        CHECK(matched==2);
        CHECK(BadFilter{}.execute(db.view(),[](auto){}).error()==ctdb::error::invalid_text_representation);
        auto overflow=OverflowFilter{}.execute(db.view(),[](auto){});
        CHECK(!overflow && overflow.error()==ctdb::error::numeric_overflow);
        Update::workspace<8> edits;int changed=0;
        CHECK(Update{}.execute(db,{},edits,[&](auto row){++changed;CHECK(row.amount==ctdb::decimal_value(0));CHECK(row.adjustment==ctdb::decimal_value::parse("3.125"));}));
        CHECK(changed==1);CHECK(db.close());
    }
    {
        ctdb::transactional_database<Catalog,8192,8> db;CHECK(db.open(path));
        std::array<char,ctdb::decimal_value::text_capacity> buffer{};
        int seen=0;
        db.get_table<"t">().for_each([&](auto const& row){
            if(row.id!=1)return;
            ++seen;
            auto const formatted=row.amount.to_chars(buffer.data(),buffer.data()+buffer.size());
            CHECK(std::string_view(buffer.data(),formatted.ptr)=="0.000");
        });
        CHECK(seen==1);
        CHECK(db.close());
    }
    std::string snapshot_path=std::string(dir)+"/snapshot";
    {
        ctdb::persistent_database<Catalog,8> db;
        CHECK(db.insert<"t">({4,*ctdb::decimal_value::parse("-12345678901234567890.0040"),std::nullopt}));
        CHECK(db.checkpoint(snapshot_path));
    }
    {
        ctdb::persistent_database<Catalog,8> db;
        CHECK(db.restore(snapshot_path));
        CHECK(db.get_table<"t">().with_key(4,[&](auto row){
            std::array<char,ctdb::decimal_value::text_capacity> buffer{};
            auto const formatted=row.amount.to_chars(buffer.data(),buffer.data()+buffer.size());
            CHECK(std::string_view(buffer.data(),formatted.ptr)=="-12345678901234567890.0040");
        }));
    }
    CHECK(::unlink(snapshot_path.c_str())==0);
    CHECK(::unlink(path.c_str())==0);CHECK(::rmdir(dir)==0);
}
