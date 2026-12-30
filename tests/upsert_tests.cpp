#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdio>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
using Parent=ctdb::sql::create_table<"CREATE TABLE parents (id INTEGER PRIMARY KEY)">;
using Items=ctdb::sql::create_table<"CREATE TABLE items (id SERIAL PRIMARY KEY, label TEXT NOT NULL, other TEXT NOT NULL, balance INTEGER NOT NULL, parent INTEGER NOT NULL REFERENCES parents(id))",32>;
using Schema=ctdb::sql::catalog<Parent,Items>;
using DB=ctdb::transactional_database<Schema,8192,4,32>;
template<ctdb::sql::fixed_string SQL> using Statement=ctdb::sql::statement<SQL,Schema>;
#define CHECK(...) do{if(!(__VA_ARGS__)){std::print(stderr, "line {}: {}\n", __LINE__,#__VA_ARGS__);std::abort();}}while(false)
using Mixed=Statement<"INSERT INTO items VALUES (1,'new','ignored',3,999),(3,'three','tres',30,1) ON CONFLICT (id) DO UPDATE SET label=excluded.label,balance=items.balance+excluded.balance RETURNING *">;
using Swap=Statement<"INSERT INTO items AS t VALUES (1,'ignored','ignored',0,1) ON CONFLICT (id) DO UPDATE SET label=t.other,other=t.label RETURNING t.*">;
using Filter=Statement<"INSERT INTO items AS t VALUES (1,'accept','ignored',100,1),(2,'reject','ignored',5,1) ON CONFLICT (id) DO UPDATE SET balance=excluded.balance WHERE excluded.balance>t.balance AND excluded.label IN ('accept','also') RETURNING *">;
using SkipThenUpdate=Statement<"INSERT INTO items VALUES (2,'skip','ignored',0,1),(2,'changed','ignored',25,1) ON CONFLICT (id) DO UPDATE SET label=excluded.label,balance=excluded.balance WHERE excluded.balance>items.balance RETURNING *">;
using AllSkipped=Statement<"INSERT INTO items VALUES (2,'skip','ignored',0,1),(2,'skip','ignored',0,1) ON CONFLICT (id) DO UPDATE SET label=excluded.label WHERE FALSE RETURNING *">;
using Cte=Statement<"WITH changed AS (INSERT INTO items VALUES (1,'cte','ignored',1,1) ON CONFLICT (id) DO UPDATE SET balance=items.balance+excluded.balance RETURNING *) SELECT id,label,other,balance,parent FROM changed">;
using Select=Statement<"INSERT INTO items SELECT id,label,other,balance,parent FROM items ON CONFLICT (id) DO UPDATE SET balance=excluded.balance+1 RETURNING *">;
using Auto=Statement<"INSERT INTO items (label,other,balance,parent) VALUES ('auto','candidate',2,1) ON CONFLICT (id) DO UPDATE SET label=excluded.label,balance=items.balance+excluded.balance RETURNING *">;
using Duplicate=Statement<"INSERT INTO items VALUES (1,'first','ignored',1,1),(1,'second','ignored',1,1) ON CONFLICT (id) DO UPDATE SET balance=items.balance+1 RETURNING *">;
using InsertTwice=Statement<"INSERT INTO items VALUES (7,'first','ignored',1,1),(7,'second','ignored',1,1) ON CONFLICT (id) DO UPDATE SET balance=excluded.balance WHERE FALSE RETURNING *">;
using Overflow=Statement<"INSERT INTO items VALUES (8,'first','ignored',1,1),(1,'second','ignored',1,1) ON CONFLICT (id) DO UPDATE SET balance=2147483647+excluded.balance RETURNING *">;
using BadFk=Statement<"INSERT INTO items VALUES (8,'first','ignored',1,1),(1,'second','ignored',1,999) ON CONFLICT (id) DO UPDATE SET parent=excluded.parent RETURNING *">;
using Read=Statement<"SELECT id,label,other,balance,parent FROM items ORDER BY id">;
using Params=Statement<"INSERT INTO items VALUES (1,'ignored','ignored',0,1) ON CONFLICT (id) DO UPDATE SET balance=items.balance+$1 WHERE items.balance<$2 RETURNING *">;
using Group=Statement<"INSERT INTO items VALUES (9,$1,'nine',1,1) ON CONFLICT (id) DO UPDATE SET label=excluded.label,balance=items.balance+excluded.balance RETURNING *">;

void marker(bool script,bool output,char const* name){if(output)std::print("{}CASE {}\n",script?"\\echo ":"",name);}
template<class Query> void compare(DB& db,bool script,bool output,char const* label){
    marker(script,output,label);
    if(script)std::print("{};\n", Query::sql_text);
    else{
        typename Query::template workspace<32> work;
        CHECK(Query{}.execute(db,{},work,[&](auto r){if(output)std::print("{}|{}|{}|{}|{}\n", r.id,r.label,r.other,r.balance,r.parent);}));
    }
}
template<class Query> void failure(DB& db,bool script,bool output,char const* label,char const* pg_error,ctdb::error expected){
    marker(script,output,label);
    if(script)std::print("DO $test$ BEGIN BEGIN {}; RAISE EXCEPTION 'expected failure'; EXCEPTION WHEN {} THEN NULL; END; END $test$; SELECT '{}';\n", Query::sql_text,pg_error,pg_error);
    else{
        typename Query::template workspace<32> work;
        auto result=Query{}.execute(db,{},work,[](auto){CHECK(false);});
        CHECK(!result && result.error().record==expected);
        if(output)std::println("{}",pg_error);
    }
}
using Identities=ctdb::sql::create_table<"CREATE TABLE identities (id INTEGER PRIMARY KEY, serial SERIAL, forced INTEGER GENERATED ALWAYS AS IDENTITY)">;
using IdentitySchema=ctdb::sql::catalog<Identities>;
using IdentityDB=ctdb::transactional_database<IdentitySchema,4096,8>;
using IdentityInsert=ctdb::sql::statement<"INSERT INTO identities VALUES (1,DEFAULT,DEFAULT)",IdentitySchema>;
using IdentityUpdate=ctdb::sql::statement<"INSERT INTO identities VALUES (1,DEFAULT,DEFAULT) ON CONFLICT (id) DO UPDATE SET serial=DEFAULT,forced=DEFAULT RETURNING *",IdentitySchema>;
struct IO:ctdb::storage_io{
    ctdb::posix_data_io posix;unsigned barriers{};
    ssize_t write_at(int fd,void const* data,std::size_t size,off_t off)noexcept override{return posix.write_at(fd,data,size,off);}
    int sync(int fd,bool directory)noexcept override{if(!directory)++barriers;return posix.sync(fd,directory);}
};
int main(int argc,char** argv){
    const bool output=argc==2,script=output && std::string_view(argv[1])=="--postgres-script";
    char dir[]="/dev/shm/ctdb-upsert-XXXXXX";CHECK(::mkdtemp(dir));const auto path=std::string(dir)+"/wal";
    DB db;CHECK(db.create(path));CHECK(db.begin());CHECK(db.insert<"parents">({1}));CHECK(db.insert<"items">({1,"one","uno",10,1}));CHECK(db.insert<"items">({2,"two","dos",20,1}));CHECK(db.commit());
    if(script){std::print("{};\n{};\n", Parent::sql_text,Items::sql_text);std::print("INSERT INTO parents VALUES (1); INSERT INTO items VALUES (1,'one','uno',10,1),(2,'two','dos',20,1);\n");}
    {
        allocation_probe::scope counting;
        compare<Mixed>(db,script,output,"mixed");compare<Swap>(db,script,output,"swap");
        compare<Filter>(db,script,output,"where");compare<SkipThenUpdate>(db,script,output,"skip_then_update");
        const auto before=db.committed_sequence();compare<AllSkipped>(db,script,output,"all_skipped");if(!script)CHECK(db.committed_sequence()==before);
        compare<Cte>(db,script,output,"cte");compare<Select>(db,script,output,"select");compare<Auto>(db,script,output,"auto");
        failure<Duplicate>(db,script,output,"duplicate","cardinality_violation",ctdb::error::cardinality_violation);
        failure<InsertTwice>(db,script,output,"insert_twice","cardinality_violation",ctdb::error::cardinality_violation);
        failure<Overflow>(db,script,output,"overflow","numeric_value_out_of_range",ctdb::error::numeric_overflow);
        failure<BadFk>(db,script,output,"fk","foreign_key_violation",ctdb::error::foreign_key_violation);
        compare<Read>(db,script,output,"ordered_state");
        if(!output){
            Params::workspace<4> work;unsigned count{};
            CHECK(Params{}.execute(db,{.p1=2,.p2=1000},work,[&](auto r){CHECK(r.balance==106);++count;}));CHECK(count==1);
            CHECK(db.get_table<"items">().size()==3);CHECK(!db.get_table<"items">().contains(7));CHECK(!db.get_table<"items">().contains(8));
            CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
        }
    }
    CHECK(db.close());
    if(!output){
        CHECK(db.open(path));CHECK(db.get_table<"items">().with_key(1,[](auto r){CHECK(r.label=="auto" && r.other=="new" && r.balance==106);}));CHECK(db.close());
        IO io;using Service=ctdb::group_commit<DB,8,8>;Service service(io);CHECK(service.open(path));io.barriers=0;
        Service::sql_request<Group,4> a({.p1="first"}),b({.p1="second"});CHECK(service.submit(a));CHECK(service.submit(b));service.stop();service.run();
        CHECK(a.wait([](auto r){CHECK(r.id==9 && r.balance==1 && r.label=="first");}));CHECK(b.wait([](auto r){CHECK(r.id==9 && r.balance==2 && r.label=="second");}));CHECK(io.barriers==1);
    }
    if(!output){CHECK(db.open(path));CHECK(db.get_table<"items">().with_key(9,[](auto r){CHECK(r.balance==2 && r.label=="second");}));CHECK(db.close());}
    const auto identity_path=std::string(dir)+"/identities";
    {
        IdentityDB identities;CHECK(identities.create(identity_path));
        IdentityInsert::workspace<4> initial;IdentityUpdate::workspace<4> work;
        marker(script,output,"identity_defaults");
        if(script)std::print("{}; {}; {};\n", Identities::sql_text,IdentityInsert::sql_text,IdentityUpdate::sql_text);
        else{
            CHECK(IdentityInsert{}.execute(identities,{},initial,[](auto){CHECK(false);}));
            CHECK(IdentityUpdate{}.execute(identities,{},work,[&](auto r){CHECK(r.id==1 && r.serial==3 && r.forced==3);if(output)std::print("{}|{}|{}\n", r.id,r.serial,r.forced);}));
        }
    }
    CHECK(::unlink(identity_path.c_str())==0);
    marker(script,output,"ambiguous_assignment");
    if(script)std::print("DO $test$ BEGIN BEGIN INSERT INTO items VALUES (1,'x','y',1,1) ON CONFLICT(id) DO UPDATE SET balance=balance+1; RAISE EXCEPTION 'expected failure'; EXCEPTION WHEN ambiguous_column THEN NULL; END; END $test$; SELECT 'ambiguous_column';\n");
    else if(output)std::print("ambiguous_column\n");
    CHECK(::unlink(path.c_str())==0);CHECK(::rmdir(dir)==0);
}
