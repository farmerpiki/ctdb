import std;
import ctdb;

using Definition = ctdb::sql::create_table<
    "CREATE TABLE items(id INTEGER PRIMARY KEY, value INTEGER NOT NULL)">;
using Schema = ctdb::sql::catalog<Definition>;
using Query = ctdb::sql::query<"SELECT value FROM items WHERE id=$1", Schema>;
static_assert(std::signed_integral<ctdb::platform::file_offset>);
static_assert(std::same_as<decltype(ctdb::platform::read_only), int const>);

int main() {
    ctdb::database<Schema, 4> db;
    if (!db.insert<"items">({1, 7})) return 1;
    int result{};
    if (!Query{}.execute(db.view(), {.p1=1}, [&](auto const& row) { result=row.value; })) return 2;
    if(result!=7)return 3;
    auto rows=Query::access_strategy(db.get_table<"items">(),{.p1=1})
        | ctdb::execution::transform([](auto const& row){return row.value;});
    result=0;rows.for_each([&](int value){result+=value;});
    return result!=7;
}
