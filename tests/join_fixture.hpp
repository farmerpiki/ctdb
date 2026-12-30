#pragma once
#include <ctdb/storage_api.hpp>
#include "upstream/support.hpp"
namespace join_fixture {
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER,label TEXT)",32>;
using U=ctdb::sql::create_table<"CREATE TABLE u(uid INTEGER PRIMARY KEY,n INTEGER)">;
using V=ctdb::sql::create_table<"CREATE TABLE v(vid INTEGER PRIMARY KEY,n INTEGER)">;
using C=ctdb::sql::catalog<T,U,V>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
inline void seed(auto& db) {
    require(db.template insert<"t">({1,1,"one"}));require(db.template insert<"t">({2,1,"two"}));require(db.template insert<"t">({3,{},"three"}));
    require(db.template insert<"u">({10,1}));require(db.template insert<"u">({20,2}));require(db.template insert<"u">({30,{}}));
    require(db.template insert<"v">({100,1}));require(db.template insert<"v">({200,3}));require(db.template insert<"v">({300,{}}));
}
inline void seed_sql() {
    std::println("{};{};{}; INSERT INTO t VALUES(1,1,'one'),(2,1,'two'),(3,NULL,'three'); INSERT INTO u VALUES(10,1),(20,2),(30,NULL); INSERT INTO v VALUES(100,1),(200,3),(300,NULL);",T::sql_text,U::sql_text,V::sql_text);
}
template<ctdb::sql::fixed_string SQL>void compare(auto const& db,bool script,char const* name) {
    std::println("{}CASE {}",script?"\\echo ":"",name);
    if(script)std::println("{};",SQL.view());
    else {
        using Query=Q<SQL>;std::array<typename Query::workspace_type,128> work;
        require(Query{}.execute(db.view(),[](auto const& row) {
            bool first=true;
            template for(constexpr auto member:std::define_static_array(ctdb::detail::members<std::remove_cvref_t<decltype(row)>>())) {
                if(!first)std::print("|");
                first=false;
                auto const& value=row.[:member:];
                if(ctdb::detail::present(value)) {
                    auto const& scalar=ctdb::detail::unbox(value);
                    if constexpr(std::same_as<std::remove_cvref_t<decltype(scalar)>,bool>)std::print("{}",scalar?"t":"f");
                    else std::print("{}",scalar);
                }
            }
            std::println();
        },work));
    }
}
}
