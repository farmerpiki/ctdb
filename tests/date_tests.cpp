#include <cstdlib>
#include <string>
#include <string_view>
#include <unistd.h>
#include <ctdb/api.hpp>
#define CHECK(...) do {if(!(__VA_ARGS__))std::abort();} while(false)

using T=ctdb::sql::create_table<"CREATE TABLE date_tbl(f1 DATE)">;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
static_assert(ctdb::date_days(2000,1,1)==0);
static_assert(ctdb::date_civil(0).year==2000);
static_assert(ctdb::date_days(1970,1,1)==-10957);
static_assert(ctdb::detail::date_input("1996-02-29").has_value());
static_assert(!ctdb::detail::date_input("1997-02-29"));
static_assert(ctdb::format_date(*ctdb::detail::date_input("0001-01-01 BC")).view()=="0001-01-01 BC");
static_assert(ctdb::date_field(*ctdb::detail::date_input("2020-08-11"),15)==33);
static_assert(ctdb::date_field(*ctdb::detail::date_input("2020-08-16"),17)==7);
static_assert(ctdb::date_field(*ctdb::detail::date_input("2000-01-01"),19)==2451545);
static_assert(ctdb::date_field(*ctdb::detail::date_input("0001-01-01 BC"),12)==-1);
static_assert(ctdb::format_date(*ctdb::make_date(-44,3,15)).view()=="0044-03-15 BC");
static_assert(!ctdb::make_date(0,7,15));
int main() {
    ctdb::database<C,16> db;
    CHECK(db.insert<"date_tbl">({*ctdb::detail::date_input("1996-02-28")}));
    CHECK(db.insert<"date_tbl">({*ctdb::detail::date_input("1996-02-29")}));
    CHECK(db.insert<"date_tbl">({*ctdb::detail::date_input("1996-03-01")}));
    CHECK(!db.insert<"date_tbl">({ctdb::date_value{std::numeric_limits<std::int32_t>::max()-1}}));
    using Query=Q<"SELECT f1 FROM date_tbl WHERE f1 BETWEEN '1996-02-29' AND '1996-03-01' ORDER BY f1">;
    std::array<Query::workspace_type,16> scratch;
    int count=0;
    CHECK(Query{}.execute(db.view(),[&](auto row) {
        CHECK(row.f1);
        auto const formatted=ctdb::format_date(*row.f1);
        CHECK(formatted.view()==(count==0?"1996-02-29":"1996-03-01"));
        ++count;
    },scratch));
    CHECK(count==2);
    using Parts=Q<"SELECT EXTRACT(YEAR FROM f1) AS y, date_part('week', f1) AS w FROM date_tbl ORDER BY f1">;
    std::array<Parts::workspace_type,16> parts_work;
    int parts_count=0;
    CHECK(Parts{}.execute(db.view(),[&](auto row) {
        CHECK(row.y && row.w);
        ++parts_count;
    },parts_work));
    CHECK(parts_count==3);
    using Construct=Q<"SELECT make_date(-44,3,15) AS bc">;
    std::array<Construct::workspace_type,1> construct_work;
    CHECK(Construct{}.execute(db.view(),[](auto row) {
        CHECK(ctdb::format_date(row.bc).view()=="0044-03-15 BC");
    },construct_work));
    using Arithmetic=Q<"SELECT DATE '2000-01-01' - DATE '1970-01-01' AS days, DATE '2000-01-01' + 1 AS next_day, 1 + DATE '2000-01-01' AS reverse_add, DATE '2000-01-01' - 1 AS prior_day">;
    std::array<Arithmetic::workspace_type,1> arithmetic_work;
    CHECK(Arithmetic{}.execute(db.view(),[](auto row) {
        CHECK(row.days==10957);
        CHECK(ctdb::format_date(row.next_day).view()=="2000-01-02");
        CHECK(ctdb::format_date(row.reverse_add).view()=="2000-01-02");
        CHECK(ctdb::format_date(row.prior_day).view()=="1999-12-31");
    },arithmetic_work));
    using Overflow=Q<"SELECT DATE '5874897-12-31' + 1 AS overflow">;
    std::array<Overflow::workspace_type,1> overflow_work;
    auto const overflow=Overflow{}.execute(db.view(),[](auto) {std::abort();},overflow_work);
    CHECK(!overflow && overflow.error()==ctdb::error::datetime_overflow);
    using Parameterized=Q<"SELECT f1 + $1 AS shifted FROM date_tbl WHERE f1=DATE '1996-02-28'">;
    CHECK(Parameterized{}.execute(db.view(),{1},[](auto row) {
        CHECK(row.shifted && ctdb::format_date(*row.shifted).view()=="1996-02-29");
    }));
    using ConstructParameters=Q<"SELECT make_date($1,$2,$3) AS d">;
    CHECK(ConstructParameters{}.execute(db.view(),{-44,3,15},[](auto row) {
        CHECK(row.d && ctdb::format_date(*row.d).view()=="0044-03-15 BC");
    }));
    CHECK(ctdb::sql::detail::validate_input("1999-01-08",ctdb::sql::detail::data_type::date));
    CHECK(!ctdb::sql::detail::validate_input("1997-02-29",ctdb::sql::detail::data_type::date));
    char directory[]="/dev/shm/ctdb-date-XXXXXX";CHECK(::mkdtemp(directory));
    std::string path=std::string(directory)+"/date.wal";
    {
        ctdb::transactional_database<C,8192,16> wal;CHECK(wal.create(path));
        using Insert=ctdb::sql::statement<"INSERT INTO date_tbl VALUES ('1957-04-09') RETURNING f1",C>;
        Insert::workspace<16> work;
        CHECK(Insert{}.execute(wal,{},work,[](auto row) {CHECK(row.f1 && ctdb::format_date(*row.f1).view()=="1957-04-09");}));
        CHECK(wal.close());CHECK(wal.open(path));
        int restored=0;wal.get_table<"date_tbl">().for_each([&](auto row) {CHECK(row.f1 && ctdb::format_date(*row.f1).view()=="1957-04-09");++restored;});
        CHECK(restored==1);CHECK(wal.close());
    }
    CHECK(::unlink(path.c_str())==0);CHECK(::rmdir(directory)==0);
}
