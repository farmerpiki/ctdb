#include <ctdb/storage_api.hpp>
#include "allocation_probe.hpp"
#include "upstream/support.hpp"
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,pos PG_LSN UNIQUE,delta NUMERIC)">;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
static_assert(sizeof(ctdb::pg_lsn_value)==8);
static_assert(ctdb::pg_lsn_value::parse("ffffffff/FFFFFFFF")->value==std::numeric_limits<std::uint64_t>::max());
static_assert(ctdb::pg_lsn_value::parse("00000001/00000002")->value==0x100000002);
static_assert(!ctdb::pg_lsn_value::parse(" 0/1") && !ctdb::pg_lsn_value::parse("1/0 "));
static_assert(!ctdb::pg_lsn_value::parse("+0/1") && !ctdb::pg_lsn_value::parse("0/100000000"));
static_assert(ctdb::detail::disk::type_code<ctdb::pg_lsn_value>()!=ctdb::detail::disk::type_code<std::uint64_t>());
using Lookup=Q<"SELECT id FROM t WHERE pos='0/2'">;
static_assert(Lookup::uses_unique_key_lookup);
void exercise(auto& db) {
    using Insert=ctdb::sql::statement<"INSERT INTO t VALUES(1,'0/0',0.5),(2,'FFFFFFFF/FFFFFFFF',-0.5)",C>;
    Insert::workspace<8> work;require(Insert{}.execute(db,{},work,[](auto const&){}));
    require(Q<"SELECT 'FFFFFFFF/FFFFFFFF'::PG_LSN - '0/0'::PG_LSN AS positive,'0/0'::PG_LSN - 'FFFFFFFF/FFFFFFFF'::PG_LSN AS negative">{}.execute(db.view(),[](auto const& row) {
        require(row.positive==*ctdb::decimal_value::parse("18446744073709551615") && row.negative==row.positive.negated());
    }));
    require(Q<"SELECT pos+delta AS shifted FROM t WHERE id=1">{}.execute(db.view(),[](auto const& row){require(row.shifted && row.shifted->value==1);}));
    auto const overflow=Q<"SELECT 'FFFFFFFF/FFFFFFFF'::PG_LSN + 0.5::NUMERIC">{}.execute(db.view(),[](auto const&){require(false);});
    require(!overflow && overflow.error()==ctdb::error::invalid_parameter);
    auto const special=Q<"SELECT '0/0'::PG_LSN + 'Infinity'::NUMERIC">{}.execute(db.view(),[](auto const&){require(false);});
    require(!special && special.error()==ctdb::error::unsupported_value);
    using Update=ctdb::sql::statement<"UPDATE t SET pos=pos+2::NUMERIC WHERE id=1 RETURNING pos",C>;
    Update::workspace<8> update;require(Update{}.execute(db,{},update,[](auto const& row){require(row.pos && row.pos->value==2);}));
    unsigned found{};require(Lookup{}.execute(db.view(),[&](auto const& row){require(row.id==1);++found;}));require(found==1);
    using Rejected=ctdb::sql::statement<"UPDATE t SET pos=pos+1::NUMERIC RETURNING pos",C>;
    Rejected::workspace<8> rejected;require(!Rejected{}.execute(db,{},rejected,[](auto const&){require(false);}));
    require(db.template get_table<"t">().with_key(1,[](auto const& row){require(row.pos->value==2);}));
    using Series=Q<"SELECT count(*) AS n FROM generate_series(1,10) i,generate_series(1,10) j,generate_series(1,5) k">;
    std::array<Series::workspace_type,512> scratch;
    require(Series{}.execute(db.view(),[](auto const& row){require(row.n==500);},scratch));
}
int main() {
    {allocation_probe::scope allocations;ctdb::database<C,8> db;
     require(db.insert<"t">({1,ctdb::pg_lsn_value{2},ctdb::decimal_value{0}}));
     require(Lookup{}.execute(db.view(),[](auto const& row){require(row.id==1);}));
     require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);}
    std::array<char,64> directory{};std::ranges::copy(std::string_view("/dev/shm/ctdb-lsn-XXXXXX"),directory.begin());require(::mkdtemp(directory.data()));
    auto const path=std::string(directory.data())+"/t.wal";
    {allocation_probe::scope allocations;ctdb::transactional_database<C,8192,8> db;require(db.create(path));exercise(db);require(db.compact());require(db.close());require(db.open(path));
     unsigned found{};require(Lookup{}.execute(db.view(),[&](auto const& row){require(row.id==1);++found;}));require(found==1);require(db.close());
     require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);}
    require(::unlink(path.c_str())==0 && ::rmdir(directory.data())==0);
}
