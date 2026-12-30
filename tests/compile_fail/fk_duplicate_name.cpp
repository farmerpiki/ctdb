#include <ctdb/api.hpp>
using P=ctdb::sql::create_table<"CREATE TABLE p(id INTEGER PRIMARY KEY,a INTEGER,b INTEGER,UNIQUE(a,b))">;
using C=ctdb::sql::create_table<"CREATE TABLE c(id INTEGER PRIMARY KEY,x INTEGER CONSTRAINT duplicate UNIQUE,CONSTRAINT duplicate FOREIGN KEY(x) REFERENCES p(id))">;
ctdb::database<ctdb::sql::catalog<P,C>,4,4> invalid;
int main(){return invalid.get_table<"c">().size();}
