#pragma once
#include <ctdb/api.hpp>
#ifndef CTDB_USE_MODULES
#include <cstdint>
#include <string_view>
#endif

using ItemDefinition = ctdb::sql::create_table<R"SQL(
    CREATE TABLE items (sku SERIAL PRIMARY KEY, name TEXT NOT NULL, stock INTEGER NOT NULL CHECK(stock >= 0))
)SQL", 24>;
using Item = ItemDefinition::row_type;
using Inventory = ctdb::table<Item, 8>;
using InventorySchema = ctdb::sql::catalog<ItemDefinition>;
inline constexpr ctdb::sql::query<
    "SELECT sku, name FROM items WHERE stock >= $1", InventorySchema> in_stock;
using ItemView = decltype(in_stock)::result_type;
// Generated projection and storage types are shared across translation units.
bool validate_projection(ItemView const&);
unsigned count_available(Inventory const&);
bool validate_derived(Inventory const&);
bool validate_sets(Inventory const&);
bool validate_with(Inventory const&);
