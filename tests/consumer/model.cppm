export module inventory.model;
import std;
export import ctdb;

export namespace inventory_app {
using Definition=ctdb::sql::create_table<
    "CREATE TABLE products (id INTEGER PRIMARY KEY, label TEXT NOT NULL, stock INTEGER NOT NULL CHECK(stock >= 0))",32>;
using Schema=ctdb::sql::catalog<Definition>;
using Database=ctdb::database<Schema,8>;
using Transactions=ctdb::transactional_database<Schema,4096,8>;
// GCC 16.2 needs the reflected storage instantiated before serializing this BMI.
static_assert(sizeof(Database)>0 && sizeof(Transactions)>0);
}
