#include "inventory.hpp"
#include <ctdb/api.hpp>
int main() {
    ctdb::persistent_database<InventorySchema, 8> owned;
    if (!owned.insert<"items">({1, "owned", 1})) return 4;
    auto invalid_stock=owned.insert<"items">({2,"invalid",-1});
    if(invalid_stock || invalid_stock.error()!=ctdb::error::check_violation) return 10;
    unsigned owned_count = 0;
    in_stock.for_each(owned.view(), {.p1 = 1}, [&](auto) { ++owned_count; });
    if (owned_count != 1 || !owned.erase<"items">(1)) return 5;
    ctdb::transactional_database<InventorySchema, 1024, 8> transactions;
    if (transactions.is_open() || transactions.begin().error() != ctdb::storage_error::not_open) return 6;
    if (transactions.open("").error() != ctdb::storage_error::invalid_path) return 7;
    if (transactions.compact().error() != ctdb::storage_error::not_open) return 8;
    using Add = ctdb::sql::statement<"INSERT INTO items (sku, name, stock) VALUES (1, 'sensor', 3) RETURNING *", InventorySchema>;
    Add::workspace<2> work;
    auto unavailable = Add{}.execute(transactions, {}, work, [](auto const&) {});
    if (unavailable || unavailable.error().storage != ctdb::storage_error::not_open) return 9;
    Inventory items;
    if (!items.insert({7, "sensor", 3}) || !items.insert({8, "cable", 0})) return 1;
    if (count_available(items) != 1 || !validate_derived(items) || !validate_sets(items) || !validate_with(items)) return 2;
    bool valid = false;
    in_stock.for_each(ctdb::sql::bind<InventorySchema>(items), {.p1 = 1}, [&](ItemView const& row) { valid = validate_projection(row); });
    return valid ? 0 : 3;
}
