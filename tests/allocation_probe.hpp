#pragma once
#ifdef CTDB_USE_MODULES
import std;
#else
#include <cstddef>
#endif
namespace allocation_probe {
struct counts { std::size_t cpp_allocations{}, c_allocations{}, deallocations{}; };
extern bool enabled;
extern counts observed;
struct scope {
    scope() { observed = {}; enabled = true; }
    ~scope() { enabled = false; }
    scope(scope const&) = delete;
};
}
