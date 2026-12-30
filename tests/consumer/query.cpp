#include "inventory.hpp"
bool validate_projection(ItemView const& row) { return row.sku == 7 && row.name == "sensor"; }
unsigned count_available(Inventory const& items) {
    unsigned count = 0;
    in_stock.for_each(ctdb::sql::bind<InventorySchema>(items), {.p1 = 1}, [&](ItemView const&) { ++count; });
    return count;
}
bool validate_derived(Inventory const& items) {
    using Query=ctdb::sql::query<"SELECT total FROM (SELECT sum(stock) AS total FROM items) s WHERE total>$1",InventorySchema>;
    std::array<Query::workspace_type,8> work;
    unsigned count=0;
    auto result=Query{}.execute(ctdb::sql::bind<InventorySchema>(items),{.p1=1},[&](auto row){if(row.total==3)++count;},work);
    return result && count==1;
}
bool validate_sets(Inventory const& items) {
    using Query=ctdb::sql::query<"SELECT sku FROM items UNION ALL SELECT sku FROM items ORDER BY sku",InventorySchema>;
    std::array<Query::workspace_type,16> work;
    unsigned count=0;
    bool matched=true;
    auto result=Query{}.execute(ctdb::sql::bind<InventorySchema>(items),[&](auto row){matched=matched && row.sku==7+static_cast<int>(count++/2);},work);
    return result && matched && count==4;
}
bool validate_with(Inventory const& items) {
    using Query=ctdb::sql::query<"WITH available AS (SELECT sku FROM items WHERE stock>$1) SELECT sku FROM (WITH copy AS (TABLE available) TABLE copy) s",InventorySchema>;
    std::array<Query::workspace_type,8> work;
    unsigned count=0;
    auto const result=Query{}.execute(ctdb::sql::bind<InventorySchema>(items),{.p1=0},[&](auto row){if(row.sku==7)++count;},work);
    return result && count==1;
}
