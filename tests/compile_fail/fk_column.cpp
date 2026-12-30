#include <ctdb/api.hpp>
using P = ctdb::sql::create_table<"CREATE TABLE parents (id BIGINT PRIMARY KEY, value BIGINT NOT NULL)">;
using C = ctdb::sql::create_table<"CREATE TABLE children (id BIGINT PRIMARY KEY, parent BIGINT NOT NULL REFERENCES parents(missing))">;
ctdb::database<ctdb::sql::catalog<P, C>, 2, 2> invalid;
int main() { return invalid.insert<"children">({1, 1}).has_value(); }
