module inventory.queries;
import std;

namespace inventory_app {
bool matches(Projection const& row) {
    return row.id==7 && row.label=="sensor";
}
unsigned count_available(Database const& db) {
    std::array<Available::workspace_type,8> workspace;
    unsigned count{};
    const auto result=Available{}.execute(db.view(),{.p1=1},
        [&](Projection const&){++count;},workspace);
    return result ? count : 0;
}
}
