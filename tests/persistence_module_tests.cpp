#include <ctdb/persistence_api.hpp>

struct record {[[=ctdb::primary_key{}]] std::int32_t id;std::int32_t value;};
using Schema=ctdb::sql::catalog<ctdb::sql::relation<"items",record>>;
int main() {
    char directory[]="/dev/shm/ctdb-persistence-module-XXXXXX";
    if(!::mkdtemp(directory))return 1;
    std::array<char,256> path{};
    if(!ctdb::detail::disk::c_string(path,{directory,"/data"}))return 2;
    {
        ctdb::transactional_database<Schema,1024,4> db;
        if(!db.create(path.data()) || !db.begin() || !db.insert<"items">({1,7}) || !db.commit() || !db.close() || !db.open(path.data()))return 3;
        bool restored=false;
        db.get_table<"items">().with_key(1,[&](auto const& row){restored=row.value==7;});
        if(!restored || !db.close())return 4;
    }
    if(::unlink(path.data())!=0)return 5;
    {
        ctdb::persistent_database<Schema,4> db;
        if(!db.insert<"items">({1,9}) || !db.checkpoint(path.data()) || !db.erase<"items">(1) || !db.restore(path.data()))return 6;
        bool restored=false;
        db.get_table<"items">().with_key(1,[&](auto const& row){restored=row.value==9;});
        if(!restored)return 7;
    }
    if(::unlink(path.data())!=0 || ::rmdir(directory)!=0)return 8;
}
