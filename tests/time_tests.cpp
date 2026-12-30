#include <cstdlib>
#include <unistd.h>
#ifndef CTDB_USE_MODULES
#include <string_view>
#endif
#include <ctdb/api.hpp>
#define CHECK(...) do {if(!(__VA_ARGS__))std::abort();} while(false)

using T=ctdb::sql::create_table<"CREATE TABLE time_tbl(f1 TIME(2))">;
using C=ctdb::sql::catalog<T>;
using OtherPrecision=ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE time_tbl(f1 TIME(3))">>;
static_assert(ctdb::detail::disk::schema_id<C>()!=ctdb::detail::disk::schema_id<OtherPrecision>());
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
static_assert(ctdb::detail::time_input("23:59:59.9999999")->microseconds==86'400'000'000);
static_assert(ctdb::detail::time_input("23:59:60")->microseconds==86'400'000'000);
static_assert(ctdb::detail::time_input("24:00:00")->microseconds==86'400'000'000);
static_assert(!ctdb::detail::time_input("24:00:00.01"));
static_assert(!ctdb::detail::time_input("15:36:39 America/New_York"));
static_assert(ctdb::detail::time_input("11:59:59.99 PM")->microseconds==86'399'990'000);
static_assert(ctdb::format_time(*ctdb::detail::time_input("11:59:59.99 PM")).view()=="23:59:59.99");
int main() {
    ctdb::database<C,16> db;
    CHECK(db.insert<"time_tbl">({*ctdb::detail::time_input("11:59:59.99 PM",2)}));
    CHECK(db.insert<"time_tbl">({*ctdb::detail::time_input("2003-03-07 15:36:39 America/New_York",2)}));
    CHECK(db.insert<"time_tbl">({*ctdb::detail::time_input("01:02:03.456") }));
    CHECK(!db.insert<"time_tbl">({ctdb::time_value{86'400'000'001}}));
    std::array<typename Q<"SELECT f1 FROM time_tbl ORDER BY f1">::workspace_type,16> work;
    int count=0;
    CHECK((Q<"SELECT f1 FROM time_tbl ORDER BY f1">{}.execute(db.view(),[&](auto row) {
        CHECK(row.f1);
        if(count==0)CHECK(ctdb::format_time(*row.f1).view()=="01:02:03.46");
        else if(count==1)CHECK(ctdb::format_time(*row.f1).view()=="15:36:39");
        else CHECK(ctdb::format_time(*row.f1).view()=="23:59:59.99");
        ++count;
    },work)));
    CHECK(count==3);
    {
        using Extract=Q<"SELECT EXTRACT(MILLISECOND FROM TIME '2020-05-26 13:30:25.575401') AS value">;
        std::array<Extract::workspace_type,16> scratch;
        int rows=0;
        CHECK(Extract{}.execute(db.view(),[&](auto row) {
            std::array<char,32> text{};
            auto const result=row.value.to_chars(text.data(),text.data()+text.size());
            CHECK(result.ec==std::errc{});
            CHECK(std::string_view(text.data(),result.ptr)=="25575.401");
            ++rows;
        },scratch));
        CHECK(rows==1);
    }
    {
        using Part=Q<"SELECT date_part('epoch', TIME '2020-05-26 13:30:25.575401') AS value">;
        std::array<Part::workspace_type,16> scratch;
        CHECK(Part{}.execute(db.view(),[&](auto row) {CHECK(row.value.value==48625.575401);},scratch));
    }
    CHECK(ctdb::sql::detail::validate_input("12:00:00",ctdb::sql::detail::data_type::time));
    CHECK(!ctdb::sql::detail::validate_input("25:00:00",ctdb::sql::detail::data_type::time));
    char directory[]="/dev/shm/ctdb-time-XXXXXX";
    CHECK(::mkdtemp(directory));
    std::string path=std::string(directory)+"/time.wal";
    {
        ctdb::transactional_database<C,8192,16> wal;
        CHECK(wal.create(path));
        {
            using Insert=ctdb::sql::statement<"INSERT INTO time_tbl VALUES (TIME '01:02:03.456') RETURNING f1",C>;
            Insert::workspace<16> scratch;
            int emitted=0;
            CHECK(Insert{}.execute(wal,{},scratch,[&](auto row) {
                CHECK(row.f1);
                CHECK(ctdb::format_time(*row.f1).view()=="01:02:03.46");
                ++emitted;
            }));
            CHECK(emitted==1);
        }
        CHECK(wal.begin());
        CHECK(wal.insert<"time_tbl">({*ctdb::detail::time_input("23:59:59.999") }));
        CHECK(wal.commit());
        CHECK(wal.close());
        CHECK(wal.open(path));
        int restored=0;
        wal.get_table<"time_tbl">().for_each([&](auto row) {
            CHECK(row.f1);
            auto const formatted=ctdb::format_time(*row.f1);
            auto const value=formatted.view();
            CHECK(value=="24:00:00" || value=="01:02:03.46");
            ++restored;
        });
        CHECK(restored==2);
        CHECK(wal.close());
    }
    CHECK(::unlink(path.c_str())==0);
    CHECK(::rmdir(directory)==0);
}
