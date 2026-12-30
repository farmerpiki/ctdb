#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdio>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"

using Items=ctdb::sql::create_table<"CREATE TABLE items (id SERIAL PRIMARY KEY, label TEXT NOT NULL)",32>;
using Parents=ctdb::sql::create_table<"CREATE TABLE parents (id INTEGER PRIMARY KEY)">;
using Children=ctdb::sql::create_table<"CREATE TABLE children (id INTEGER PRIMARY KEY, parent INTEGER NOT NULL REFERENCES parents(id))">;
using Schema=ctdb::sql::catalog<Items,Parents,Children>;
using DB=ctdb::transactional_database<Schema,4096,32,8,8>;
template<ctdb::sql::fixed_string SQL> using Statement=ctdb::sql::statement<SQL,Schema>;
#define CHECK(...) do {if(!(__VA_ARGS__)){std::print(stderr, "line {}: {}\n", __LINE__,#__VA_ARGS__);std::abort();}}while(false)

using Mixed=Statement<"INSERT INTO items VALUES (1,'ignored'),(2,'two'),(2,'later'),(3,'three') ON CONFLICT DO NOTHING RETURNING *">;
using Skip=Statement<"INSERT INTO items AS i VALUES (1,'ignored') ON CONFLICT (id) DO NOTHING RETURNING i.*">;
using Select=Statement<"INSERT INTO items SELECT id,label FROM items ON CONFLICT (id) DO NOTHING RETURNING *">;
using Cte=Statement<"WITH added AS (INSERT INTO items VALUES (3,'ignored'),(4,'four') ON CONFLICT DO NOTHING RETURNING *) SELECT id,label FROM added">;
using Auto=Statement<"INSERT INTO items (label) VALUES ('auto') ON CONFLICT DO NOTHING RETURNING *">;
using MultiAuto=Statement<"INSERT INTO items (label) VALUES ('auto3'),('auto4'),('auto5') ON CONFLICT DO NOTHING RETURNING *">;
using Silent=Statement<"INSERT INTO items VALUES (6,'six') ON CONFLICT DO NOTHING">;
using Join=Statement<"INSERT INTO items SELECT a.id,a.label FROM items a JOIN items b ON a.id=b.id ON CONFLICT DO NOTHING RETURNING *">;
using JoinAlias=Statement<"INSERT INTO items SELECT a.id,a.label FROM items a JOIN items conflict ON conflict.id=a.id ON CONFLICT DO NOTHING RETURNING *">;
using Read=Statement<"SELECT id,label FROM items ORDER BY id">;
using SkipFk=Statement<"INSERT INTO children VALUES (1,999) ON CONFLICT (id) DO NOTHING RETURNING *">;
using BadFk=Statement<"INSERT INTO children VALUES (2,1),(3,999) ON CONFLICT DO NOTHING RETURNING *">;
using Long=Statement<"INSERT INTO items VALUES (1,$1) ON CONFLICT DO NOTHING RETURNING *">;
using Group=Statement<"INSERT INTO items VALUES (7,'group') ON CONFLICT DO NOTHING RETURNING *">;

void seed(DB& db){
    CHECK(db.begin());CHECK(db.insert<"items">({1,"one"}));
    CHECK(db.insert<"parents">({1}));CHECK(db.insert<"children">({1,1}));CHECK(db.commit());
}
template<class Query> void compare(DB& db,bool script,bool output,char const* label){
    if(output)std::print("{}CASE {}\n",script?"\\echo ":"",label);
    if(script)std::print("{};\n", Query::sql_text);
    else {
        typename Query::template workspace<32> work;
        CHECK(Query{}.execute(db,{},work,[&](auto row){
            if(!output)return;
            if constexpr(requires{row.label;})std::print("{}|{}\n", row.id,row.label);
            else std::print("{}|{}\n", row.id,row.parent);
        }));
    }
}
struct IO:ctdb::storage_io {
    ctdb::posix_data_io posix; unsigned barriers{};
    ssize_t write_at(int fd,void const* data,std::size_t size,off_t offset) noexcept override{return posix.write_at(fd,data,size,offset);}
    int sync(int fd,bool directory) noexcept override{if(!directory)++barriers;return posix.sync(fd,directory);}
};
int main(int argc,char** argv){
    const bool output=argc==2;
    const bool script=output && std::string_view(argv[1])=="--postgres-script";
    char dir[]="/dev/shm/ctdb-conflict-XXXXXX";CHECK(::mkdtemp(dir));
    const auto path=std::string(dir)+"/wal";
    DB db;CHECK(db.create(path));seed(db);
    if(script){
        std::print("{};\n{};\n{};\n", Items::sql_text,Parents::sql_text,Children::sql_text);
        std::print("INSERT INTO items VALUES (1,'one'); INSERT INTO parents VALUES (1); INSERT INTO children VALUES (1,1);\n");
    }
    {
        allocation_probe::scope counting;
        compare<Mixed>(db,script,output,"mixed");
        const auto sequence=db.committed_sequence();
        compare<Skip>(db,script,output,"skip");
        if(!script)CHECK(sequence==db.committed_sequence());
        compare<Select>(db,script,output,"select");
        compare<Cte>(db,script,output,"cte");
        compare<Auto>(db,script,output,"auto_conflict1");
        compare<Auto>(db,script,output,"auto_conflict2");
        compare<MultiAuto>(db,script,output,"auto_mixed");
        compare<Silent>(db,script,output,"silent");
        compare<Join>(db,script,output,"join");
        compare<JoinAlias>(db,script,output,"join_conflict_alias");
        compare<SkipFk>(db,script,output,"skipped_fk");
        compare<Read>(db,script,output,"ordered_state");
        if(!output){
            CHECK(db.get_table<"items">().size()==6);
            CHECK(db.sequence_position<"items","id">().value==5);
            CHECK(db.get_table<"items">().with_key(2,[](auto row){CHECK(row.label=="two");}));
            BadFk::workspace<8> work;
            auto failed=BadFk{}.execute(db,{},work,[](auto){CHECK(false);});
            CHECK(!failed && failed.error().record==ctdb::error::foreign_key_violation);
            CHECK(db.get_table<"children">().size()==1);
            Long::workspace<8> long_work;
            auto too_long=Long{}.execute(db,{.p1="this string exceeds the thirty two byte capacity"},long_work,[](auto){CHECK(false);});
            CHECK(!too_long && too_long.error().record==ctdb::error::text_too_long);
            CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
        }
    }
    CHECK(db.close());
    if(!output){
        CHECK(db.open(path));CHECK(db.get_table<"items">().size()==6);CHECK(db.close());
        IO io;using Service=ctdb::group_commit<DB,8,8>;Service service(io);CHECK(service.open(path));io.barriers=0;
        Service::sql_request<Group,4> a({}),b({});CHECK(service.submit(a));CHECK(service.submit(b));service.stop();service.run();
        unsigned returned{};CHECK(a.wait([&](auto row){CHECK(row.id==7);++returned;}));CHECK(returned==1);
        CHECK(b.wait([](auto){CHECK(false);}));CHECK(io.barriers==1);
    }
    CHECK(::unlink(path.c_str())==0);CHECK(::rmdir(dir)==0);
}
