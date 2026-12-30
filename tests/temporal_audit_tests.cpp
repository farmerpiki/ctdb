#include <unistd.h>
#ifndef CTDB_USE_MODULES
#include <array>
#include <limits>
#include <print>
#include <string>
#endif
#include <ctdb/api.hpp>
#include "upstream/support.hpp"

using Parent=ctdb::sql::create_table<R"(CREATE TABLE parent(id INTEGER PRIMARY KEY,
    stamp TIMESTAMP(0) NOT NULL UNIQUE CHECK(stamp<TIMESTAMP '2000-01-01')))">;
using Child=ctdb::sql::create_table<R"(CREATE TABLE child(id INTEGER PRIMARY KEY,
    stamp TIMESTAMP(0) NOT NULL REFERENCES parent(stamp)))">;
using C=ctdb::sql::catalog<Parent,Child>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;

constexpr bool rounding_edges() {
    // Hand-specified results around zero and the first two quantization steps.
    constexpr std::array inputs{-16,-15,-14,-6,-5,-4,0,4,5,6,14,15,16};
    constexpr std::array expected{-20,-20,-10,-10,-10,0,0,0,10,10,10,20,20};
    std::int64_t factor=100'000;
    for(unsigned precision=0;precision<6;++precision,factor/=10) {
        for(std::size_t i=0;i<inputs.size();++i)
            if(ctdb::round_timestamp({inputs[i]*factor},precision).microseconds!=expected[i]*factor)return false;
        auto const half=5*factor;
        if(ctdb::round_timestamp({half-1},precision).microseconds!=0 ||
           ctdb::round_timestamp({-half+1},precision).microseconds!=0 ||
           ctdb::round_timestamp({half+1},precision).microseconds!=10*factor ||
           ctdb::round_timestamp({-half-1},precision).microseconds!=-10*factor)return false;
        if(ctdb::round_timestamp({ctdb::timestamp_minimum},precision).microseconds!=ctdb::timestamp_minimum)return false;
        if(ctdb::round_timestamp({ctdb::timestamp_maximum},precision).microseconds!=ctdb::timestamp_maximum+1)return false;
    }
    return ctdb::round_timestamp({-500'001},6).microseconds==-500'001;
}
static_assert(rounding_edges());
static_assert(ctdb::detail::timestamp_input("1999-12-31 23:59:59.5",0)->microseconds==-1'000'000);
static_assert(!ctdb::detail::timestamp_input("294276-12-31 23:59:59.999999",0));
static_assert(ctdb::detail::time_input("2000-02-29 12:00:00")->microseconds==43'200'000'000);
static_assert(ctdb::detail::time_input("2000-02-29 12:00:00 America/New_York")->microseconds==43'200'000'000);
static_assert(ctdb::detail::time_input("0000-00-00 12:00:00").error()==ctdb::error::datetime_overflow);
static_assert(ctdb::detail::time_input("2001-02-29 12:00:00").error()==ctdb::error::datetime_overflow);
static_assert(ctdb::detail::time_input("abcd-ef-gh 12:00:00").error()==ctdb::error::invalid_datetime_format);

void assignments(auto& db) {
    require(db.template insert<"parent">({1,{-500'000}}));
    require(db.template get_table<"parent">().with_key(1,[](auto row){require(row.stamp.microseconds==-1'000'000);}));
    auto const conflict=db.template get_table<"parent">().conflicting_key({2,{-500'000}});
    require(conflict && *conflict==1);
    require(db.template insert<"child">({1,{-500'000}}));
    auto const invalid=db.template replace<"parent">(1,{1,{-499'999}});
    require(!invalid && invalid.error()==ctdb::error::check_violation);
    require(db.template replace<"child">(1,{1,{-500'001}}));
    require(db.template get_table<"child">().with_key(1,[](auto row){require(row.stamp.microseconds==-1'000'000);}));
}

void sql_conversions(auto const& db) {
    using Cast=Q<"SELECT $1::TEXT::TIMESTAMP(0) AS v">;
    std::array<Cast::workspace_type,4> work;
    unsigned rows=0;
    require(Cast{}.execute(db.view(),{.p1="1999-12-31 23:59:59.5"},[&](auto row){
        require(row.v && row.v->microseconds==-1'000'000);++rows;
    },work));
    require(rows==1);
    using TypedCast=Q<"SELECT $1::TIMESTAMP(0) AS v">;
    std::array<TypedCast::workspace_type,4> typed_work;
    require(TypedCast{}.execute(db.view(),{.p1=ctdb::timestamp_value{-500'000}},[](auto row){
        require(row.v && row.v->microseconds==-1'000'000);
    },typed_work));
    unsigned invalid_rows=0;
    auto const outside=TypedCast{}.execute(db.view(),{.p1=ctdb::timestamp_value{ctdb::timestamp_maximum}},[&](auto){
        ++invalid_rows;
    },typed_work);
    require(!outside && outside.error()==ctdb::error::datetime_overflow && invalid_rows==0);
    auto const invalid_timestamp=TypedCast{}.execute(db.view(),{.p1=ctdb::timestamp_value{std::numeric_limits<std::int64_t>::max()-1}},[&](auto){
        ++invalid_rows;
    },typed_work);
    require(!invalid_timestamp && invalid_timestamp.error()==ctdb::error::datetime_overflow && invalid_rows==0);
    using Time=Q<"SELECT $1::TEXT::TIME AS v">;
    std::array<Time::workspace_type,4> time_work;
    auto const invalid=Time{}.execute(db.view(),{.p1="0000-00-00 12:00:00"},[](auto){require(false);},time_work);
    require(!invalid && invalid.error()==ctdb::error::datetime_overflow);
    require(Time{}.execute(db.view(),{.p1="2000-02-29 12:00:00 America/New_York"},[](auto row){
        require(row.v && row.v->microseconds==43'200'000'000);
    },time_work));
    require(!ctdb::sql::detail::validate_input("2001-02-29 12:00:00",ctdb::sql::detail::data_type::time));
}

void differential(bool script) {
    // Every precision uses the same inputs, spanning epoch/day boundaries and
    // ties at each decimal place. PostgreSQL provides the independent oracle.
    constexpr std::array inputs{
        "1997-01-02 03:04:05.125", "1999-12-31 23:59:59.4",
        "1999-12-31 23:59:59.5", "1999-12-31 23:59:59.6",
        "1999-12-31 23:59:59.95", "1999-12-31 23:59:59.995",
        "1999-12-31 23:59:59.9995", "1999-12-31 23:59:59.99995",
        "1999-12-31 23:59:59.999995", "1999-12-31 23:59:59.999996",
        "2000-01-01 00:00:00", "2000-01-01 00:00:00.000004",
        "2000-01-01 00:00:00.000005", "2000-01-01 00:00:00.00005",
        "2000-01-01 00:00:00.0005", "2000-01-01 00:00:00.005",
        "2000-01-01 00:00:00.05", "2000-01-01 00:00:00.5",
        "2000-01-01 00:00:00.500001", "2000-01-01 23:59:59.5",
        "4714-11-24 00:00:00 BC", "294276-12-31 23:59:59"};
    for(unsigned precision=0;precision<6;++precision) {
        std::println("{}CASE ordered_timestamp_precision_{}",script?"\\echo ":"",precision);
        for(auto input:inputs) {
            if(script)std::println("SELECT '{}'::timestamp({})::text;",input,precision);
            else {
                auto const value=ctdb::detail::timestamp_input(input,precision);require(value);
                std::println("{}",ctdb::format_timestamp(*value).view());
            }
        }
    }
    ctdb::database<C,4,4> db;
    auto compare=[&]<ctdb::sql::fixed_string SQL>(std::string_view name) {
        std::println("{}CASE {}",script?"\\echo ":"",name);
        if(script)std::println("{};",SQL.view());
        else {
            std::array<typename Q<SQL>::workspace_type,4> scratch;
            require(Q<SQL>{}.execute(db.view(),[](auto row){
                if constexpr(std::same_as<decltype(row.v),bool>)std::println("{}",row.v?"t":"f");
                else if constexpr(std::same_as<decltype(row.v),ctdb::timestamp_value>)std::println("{}",ctdb::format_timestamp(row.v).view());
                else if constexpr(std::same_as<decltype(row.v),ctdb::time_value>)std::println("{}",ctdb::format_time(row.v).view());
                else std::println("{}",row.v);
            },scratch));
        }
    };
    compare.template operator()<"SELECT '1999-12-31 23:59:59.5'::TIMESTAMP(0) AS v">("negative_timestamp_cast");
    compare.template operator()<"SELECT TIMESTAMP(2) '1997-01-02 03:04:05.125' AS v">("negative_timestamp_literal");
    compare.template operator()<"SELECT '2000-02-29 12:00:00 America/New_York'::TIME AS v">("valid_date_time_cast");
    compare.template operator()<"SELECT pg_input_is_valid('0000-00-00 12:00:00','time') AS v">("zero_date_validation");
    compare.template operator()<"SELECT pg_input_is_valid('2001-02-29 12:00:00','time') AS v">("invalid_leap_date_validation");
    compare.template operator()<"SELECT pg_input_is_valid('2000-13-01 12:00:00','time') AS v">("invalid_month_validation");
    compare.template operator()<"SELECT pg_input_is_valid('2000-01-32 12:00:00','time') AS v">("invalid_day_validation");
    compare.template operator()<"SELECT pg_input_is_valid('abcd-ef-gh 12:00:00','time') AS v">("malformed_date_validation");
    compare.template operator()<"SELECT pg_input_is_valid('2000-02-29 12:00:00','time') AS v">("valid_leap_date_validation");
    compare.template operator()<"SELECT sql_error_code AS v FROM pg_input_error_info('0000-00-00 12:00:00','time')">("invalid_date_sqlstate");
}

int main(int argc,char** argv) {
    if(argc==2) {differential(std::string_view(argv[1])=="--postgres-script");return 0;}
    require(rounding_edges());
    ctdb::database<C,4,4> memory;assignments(memory);sql_conversions(memory);
    char directory[]="/dev/shm/ctdb-temporal-audit-XXXXXX";require(::mkdtemp(directory));
    auto const path=std::string(directory)+"/data";
    {
        ctdb::transactional_database<C,8192,4,4> wal;
        require(wal.create(path));require(wal.begin());assignments(wal);require(wal.commit());
        require(wal.close());require(wal.open(path));
        require(wal.get_table<"parent">().with_key(1,[](auto row){require(row.stamp.microseconds==-1'000'000);}));
        require(wal.get_table<"child">().with_key(1,[](auto row){require(row.stamp.microseconds==-1'000'000);}));
        using Update=ctdb::sql::statement<"UPDATE child SET stamp=TIMESTAMP '1999-12-31 23:59:59.5' RETURNING stamp",C>;
        Update::workspace<4> work;
        require(Update{}.execute(wal,{},work,[](auto row){require(row.stamp.microseconds==-1'000'000);}));
        require(wal.compact());require(wal.close());require(wal.open(path));
        require(wal.get_table<"child">().with_key(1,[](auto row){require(row.stamp.microseconds==-1'000'000);}));
        require(wal.close());
    }
    require(::unlink(path.c_str())==0);
    {
        ctdb::persistent_database<C,4,4> snapshot;assignments(snapshot);
        require(snapshot.checkpoint(path));require(snapshot.erase<"child">(1));require(snapshot.erase<"parent">(1));
        require(snapshot.restore(path));
        require(snapshot.get_table<"parent">().with_key(1,[](auto row){require(row.stamp.microseconds==-1'000'000);}));
        require(snapshot.get_table<"child">().with_key(1,[](auto row){require(row.stamp.microseconds==-1'000'000);}));
    }
    require(::unlink(path.c_str())==0);require(::rmdir(directory)==0);
}
