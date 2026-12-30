#include <ctdb/api.hpp>
ctdb::sql::create_table<R"SQL(CREATE TABLE t (a BIGINT NOT NULL, b BIGINT NOT NULL, PRIMARY KEY(a,b)))SQL"> invalid;
