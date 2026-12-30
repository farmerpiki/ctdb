#ifdef CTDB_USE_MODULES
import std;
import ctdb.uring;
#else
#include <ctdb/uring_batch.hpp>
#include <concepts>
#endif

static_assert(std::derived_from<ctdb::uring_io,ctdb::storage_io>);
static_assert(std::derived_from<ctdb::uring_batch_io<4,4096>,ctdb::storage_io>);
static_assert(std::same_as<decltype(ctdb::platform::link),
                          decltype(ctdb::platform::io_uring_sqe::flags) const>);

int main() {
    // Exercise exported transport definitions without requiring kernel ring access.
    // Real ring submission and recovery are covered by the transport integration tests.
    ctdb::uring_io direct;
    ctdb::uring_batch_io<4,4096> batch;
    for (ctdb::storage_io* io : {static_cast<ctdb::storage_io*>(&direct),
                                static_cast<ctdb::storage_io*>(&batch)}) {
        ctdb::platform::error_number()=0;
        if(io->sync(-1,false)!=-1 ||
           ctdb::platform::error_number()!=ctdb::platform::bad_descriptor) return 1;
    }
}
