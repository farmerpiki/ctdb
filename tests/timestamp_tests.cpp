#include <cstdlib>
#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdio>
#endif
#include <string>
#include <unistd.h>
#include <ctdb/api.hpp>
#define CHECK(...) do {if(!(__VA_ARGS__)) {std::print(stderr,"timestamp check failed at line {}: {}\n",__LINE__,#__VA_ARGS__);std::abort();}} while(false)

using T=ctdb::sql::create_table<"CREATE TABLE timestamp_tbl(d1 TIMESTAMP(2) WITHOUT TIME ZONE)">;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
static_assert([] consteval {auto const value=ctdb::detail::timestamp_input("1997-01-02 03:04:05.125",2);auto const text=ctdb::format_timestamp(*value);return text.view()=="1997-01-02 03:04:05.12";}());
static_assert([] consteval {auto const value=ctdb::detail::timestamp_input("0001-01-01 00:00:00 BC");auto const text=ctdb::format_timestamp(*value);return text.view()=="0001-01-01 00:00:00 BC";}());
static_assert(!ctdb::detail::timestamp_input("1997-02-29 00:00:00"));
static_assert([] consteval {auto const value=ctdb::detail::timestamp_input("0055-08-10 00:00:00 BC");auto const text=ctdb::format_timestamp(*ctdb::truncate_timestamp(*value,2));return text.view()=="0100-01-01 00:00:00 BC";}());
int main() {
    ctdb::database<C,8> db;
    CHECK(db.insert<"timestamp_tbl">({*ctdb::detail::timestamp_input("1997-01-02 03:04:05.125")}));
    using Query=Q<"SELECT d1 FROM timestamp_tbl WHERE d1 > TIMESTAMP '1997-01-02 00:00:00'">;
    int count=0;
    CHECK(Query{}.execute(db.view(),[&](auto row) {
        CHECK(row.d1 && ctdb::format_timestamp(*row.d1).view()=="1997-01-02 03:04:05.12");
        ++count;
    }));
    CHECK(count==1);
    using Truncate=Q<"SELECT DATE_TRUNC('MILLENNIUM', TIMESTAMP '1970-03-20') AS m, DATE_TRUNC('CENTURY', TIMESTAMP '1970-03-20 04:30:00') AS c">;
    CHECK(Truncate{}.execute(db.view(),[](auto row) {
        CHECK(ctdb::format_timestamp(row.m).view()=="1001-01-01 00:00:00");
        CHECK(ctdb::format_timestamp(row.c).view()=="1901-01-01 00:00:00");
    }));
    using Parts=Q<"SELECT EXTRACT(YEAR FROM TIMESTAMP '2000-02-29 03:04:05.125') AS y, EXTRACT(SECOND FROM TIMESTAMP '2000-02-29 03:04:05.125') AS s, EXTRACT(EPOCH FROM TIMESTAMP '1970-01-01 00:00:00.5') AS e, date_part('usec', TIMESTAMP '2000-02-29 03:04:05.125') AS u">;
    CHECK(Parts{}.execute(db.view(),[](auto row) {
        CHECK(row.y==ctdb::decimal_value{2000});
        CHECK(row.s==ctdb::decimal_value::from_scaled(std::int64_t{5'125'000},6));
        CHECK(row.e==ctdb::decimal_value::from_scaled(std::int64_t{5},1));
        CHECK(row.u==ctdb::floating_value{5'125'000});
    }));
    using Julian=Q<"SELECT EXTRACT(JULIAN FROM TIMESTAMP '2000-01-01 12:00:00') AS raw_day, EXTRACT(JULIAN FROM TIMESTAMP '2000-01-01 00:00:00.000001') AS micro_day, ROUND(EXTRACT(JULIAN FROM TIMESTAMP '2000-01-01 12:00:00')) AS numeric_day, ROUND(date_part('julian', TIMESTAMP '2000-01-01 12:00:00')) AS float_day, ROUND(2.5::numeric) AS numeric_tie, ROUND(2.5::float8) AS float_tie, ROUND(-2.5::numeric) AS negative_tie">;
    CHECK(Julian{}.execute(db.view(),[](auto row) {
        std::array<char,ctdb::decimal_value::text_capacity> buffer{};
        auto const written=row.raw_day.to_chars(buffer.data(),buffer.data()+buffer.size());
        CHECK(std::string_view(buffer.data(),written.ptr)=="2451545.50000000000000000000");
        auto const micro=row.micro_day.to_chars(buffer.data(),buffer.data()+buffer.size());
        CHECK(std::string_view(buffer.data(),micro.ptr)=="2451545.0000000000115740740740740741");
        CHECK(row.numeric_day==ctdb::decimal_value{2'451'546});
        CHECK(row.float_day==ctdb::floating_value{2'451'546});
        CHECK(row.numeric_tie==ctdb::decimal_value{3});
        CHECK(row.float_tie==ctdb::floating_value{2});
        CHECK(row.negative_tie==ctdb::decimal_value{-3});
    }));
    char directory[]="/dev/shm/ctdb-timestamp-XXXXXX";CHECK(::mkdtemp(directory));
    std::string path=std::string(directory)+"/timestamp.wal";
    {
        ctdb::transactional_database<C,8192,8> wal;CHECK(wal.create(path));
        using Insert=ctdb::sql::statement<"INSERT INTO timestamp_tbl VALUES ('2001-09-22 18:19:20') RETURNING d1",C>;
        Insert::workspace<8> work;
        CHECK(Insert{}.execute(wal,{},work,[](auto row) {
            CHECK(row.d1 && ctdb::format_timestamp(*row.d1).view()=="2001-09-22 18:19:20");
        }));
        CHECK(wal.close());CHECK(wal.open(path));
        int restored=0;wal.get_table<"timestamp_tbl">().for_each([&](auto row) {
            CHECK(row.d1 && ctdb::format_timestamp(*row.d1).view()=="2001-09-22 18:19:20");++restored;
        });
        CHECK(restored==1);CHECK(wal.close());
    }
    CHECK(::unlink(path.c_str())==0);CHECK(::rmdir(directory)==0);
}
