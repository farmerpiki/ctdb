#include "inventory.hpp"
#include <ctdb/api.hpp>
#ifndef CTDB_USE_MODULES
#include <thread>
#endif
using DB=ctdb::transactional_database<InventorySchema,4096,8>;
int main(){ctdb::database<InventorySchema,8> memory;if(memory.nextval<"items","sku">()!=1)return 1;ctdb::posix_data_io io;ctdb::group_commit<DB> service(io);std::thread worker([&]{service.run();});service.stop();worker.join();}
