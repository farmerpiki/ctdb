import std;
import inventory.queries;

int main() {
    using namespace inventory_app;
    Database db;
    Add::workspace<2> mutation;
    Transactions transactions;
    const auto unavailable=Add{}.execute(transactions,{.p1=7,.p2="sensor",.p3=3},mutation,
        [](auto const&){});
    if(unavailable || unavailable.error().storage!=ctdb::storage_error::not_open) return 1;
    if(!db.insert<"products">({7,"sensor",3})) return 2;
    if(!db.insert<"products">({8,"cable",0})) return 2;
    if(count_available(db)!=1) return 3;
    unsigned composed{};
    auto rows=ctdb::execution::scan(db.get_table<"products">()) | stocked_rows;
    rows.for_each([&](auto const& row){if(row.id==7 && row.label=="sensor")++composed;});
    if(composed!=1)return 5;
    std::array<Available::workspace_type,8> workspace;
    unsigned matched{};
    const auto selected=Available{}.execute(db.view(),{.p1=1},
        [&](Projection const& row){if(matches(row)) ++matched;},workspace);
    return selected && matched==1 ? 0 : 4;
}
