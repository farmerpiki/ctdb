#include <ctdb/api.hpp>
ctdb::sql::create_table<R"SQL(CREATE TABLE t (id BIGINT PRIMARY KEY, name VARCHAR(10) NOT NULL))SQL"> invalid;
