#include <ctdb/memory_api.hpp>

struct item {
    [[=ctdb::primary_key{}]] std::int32_t id;
    [[=ctdb::sql::identity{}]] std::int32_t serial;
    std::int32_t value;
};
using Schema=ctdb::sql::catalog<ctdb::sql::relation<"items",item>>;
int main() {
    ctdb::database<Schema,4> db;
    auto serial=db.nextval<"items","serial">();
    if(!serial || *serial!=1)return 1;
    if(!db.insert<"items">({1,*serial,7}))return 2;
    if(!db.replace<"items">(1,{1,*serial,9}))return 3;
    bool found=false;
    db.get_table<"items">().with_key(1,[&](auto const& row){found=row.value==9;});
    if(!found || !db.erase<"items">(1))return 4;
    return db.get_table<"items">().size()!=0;
}
