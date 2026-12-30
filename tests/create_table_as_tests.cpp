#include <ctdb/api.hpp>
#include "upstream/support.hpp"
#include "allocation_probe.hpp"
using Source=ctdb::sql::create_table<"CREATE TABLE source(id INTEGER PRIMARY KEY,v TEXT NOT NULL)",32>;
using Sources=ctdb::sql::catalog<Source>;
using Copy=ctdb::sql::create_table_as<"CREATE TABLE copied(ident,label) AS SELECT id,lower(v) FROM source ORDER BY id",Sources>;
using Summary=ctdb::sql::create_table_as<"CREATE TABLE summary AS WITH x AS (SELECT id FROM source) SELECT count(*) AS total FROM x",Sources>;
using All=ctdb::sql::catalog<Source,Copy,Summary>;
using Population=Copy::population<All>;
static_assert(std::same_as<decltype(Copy::row_type::ident),std::optional<std::int32_t>>);
static_assert(std::same_as<decltype(Copy::row_type::label),std::optional<std::string_view>>);
static_assert(!ctdb::detail::keyed<Copy::row_type>);
static_assert(ctdb::detail::text_capacity(ctdb::detail::members<Copy::row_type>()[1])==32);
template<class Database>void seed(Database& db) {
    require(db.begin());require(db.template insert<"source">({1,"ABC"}));require(db.template insert<"source">({2,"DEF"}));require(db.commit());
}
int main() {
    char directory[]="/dev/shm/ctdb-ctas-XXXXXX";require(::mkdtemp(directory));
    auto const path=std::string(directory)+"/wal";
    {
        allocation_probe::scope allocations;
        ctdb::transactional_database<All,32768,8,8,8> db;require(db.create(path));seed(db);
        Population::workspace<8> work;
        require(Population{}.execute(db,{},work,[](auto){require(false);}));
        using Count=Summary::population<All>;Count::workspace<8> count;
        require(Count{}.execute(db,{},count,[](auto){require(false);}));
        require(db.get_table<"copied">().size()==2);
        db.get_table<"copied">().for_each([](auto const& row){require(row.label==(*row.ident==1?"abc":"def"));});
        db.get_table<"summary">().for_each([](auto const& row){require(row.total==2);});
        require(db.begin());require(db.insert<"copied">({{}, {}}));require(db.commit());
        require(db.close());require(db.open(path));require(db.get_table<"copied">().size()==3);
        require(db.compact());require(db.close());require(db.open(path));require(db.get_table<"copied">().size()==3);
        require(db.close());require(::unlink(path.c_str())==0);
        ctdb::transactional_database<All,32768,8,1,8> small;require(small.create(path));seed(small);
        auto failed=Population{}.execute(small,{},work,[](auto){require(false);});
        require(!failed && failed.error().record==ctdb::error::capacity);require(small.get_table<"copied">().size()==0);
        require(small.close());require(small.open(path));require(small.get_table<"copied">().size()==0);require(small.get_table<"source">().size()==2);
        require(small.close());require(::unlink(path.c_str())==0);
        require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    }
    require(::rmdir(directory)==0);
}
