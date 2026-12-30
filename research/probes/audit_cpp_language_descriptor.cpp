#include <ctdb/persistence.hpp>
#include <type_traits>
using descriptor = ctdb::detail::disk::descriptor;
static_assert(!std::is_copy_constructible_v<descriptor>);
static_assert(std::is_copy_assignable_v<descriptor>); // Ownership hole.
int main() {
    descriptor a(-1), b(-1);
    a = b; // Currently accepted, copies ownership without closing a's former fd.
}
