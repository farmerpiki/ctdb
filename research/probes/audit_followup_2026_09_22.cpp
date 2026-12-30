#include <ctdb/sql.hpp>
#include <ctdb/database.hpp>
#include <print>
#include <cstdlib>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
using C=ctdb::sql::catalog<T>;
int main(int argc,char** argv) {
    bool const script=argc==2 && std::string_view(argv[1])=="--postgres-script";
    ctdb::database<C,1> db;
    auto check=[&]<ctdb::sql::fixed_string SQL>(int index) {
        std::println("{}CASE ordered_{}",script?"\\echo ":"",index);
        if(script)std::println("{};",SQL.view());
        else {
            using Q=ctdb::sql::query<SQL,C>;
            std::array<typename Q::workspace_type,16> work;
            auto const result=Q{}.execute(db.view(),[](auto const& row){std::println("{}",ctdb::sql::get<0>(row));},work);
            if(!result)std::abort();
        }
    };
    check.template operator()<R"sql(SELECT 1 AS as UNION SELECT 2 ORDER BY 1)sql">(0);
    check.template operator()<R"sql(SELECT 1 AS /* label */ union UNION ALL SELECT 2 ORDER BY 1)sql">(1);
    check.template operator()<R"sql(((SELECT 1 AS union)) UNION SELECT 2 ORDER BY 1)sql">(2);
#ifdef CTDB_AUDIT_QUALIFIED_KEYWORD
    check.template operator()<R"sql(SELECT v.union FROM (SELECT 1 AS union UNION ALL SELECT 2) v ORDER BY 1)sql">(3);
#endif
    check.template operator()<R"sql(SELECT * FROM (SELECT 1 AS limit FETCH FIRST 1 ROW ONLY) v UNION SELECT 2 ORDER BY 1)sql">(4);
    check.template operator()<R"sql(SELECT * FROM (VALUES(1),(2)) AS v(x) WHERE x>0 UNION ALL SELECT 3 AS returning ORDER BY 1)sql">(5);
}
