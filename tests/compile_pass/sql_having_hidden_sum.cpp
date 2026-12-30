#include <ctdb/api.hpp>
using Customers=ctdb::sql::create_table<"CREATE TABLE customers(id INTEGER PRIMARY KEY,credit_cents INTEGER NOT NULL)">;
using Schema=ctdb::sql::catalog<Customers>;
ctdb::sql::query<"SELECT id FROM customers GROUP BY id HAVING SUM(credit_cents)>0",Schema> supported;
