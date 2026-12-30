#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,a INTEGER,b INTEGER,UNIQUE(a,b))">;
using R=T::row_type;
int main(){ctdb::table<R,4> table;table.with_unique<^^R::a,^^R::a>(R{},[](auto){});}
