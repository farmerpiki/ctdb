#include <ctdb/api.hpp>
namespace ex=ctdb::execution;
using D=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,a INTEGER,b INTEGER,UNIQUE(a,b))">;
using R=D::row_type;
using T=ctdb::table<R,4>;
using Scan=ex::scan_strategy<T>;
using Invalid=decltype(ex::by_unique<^^R::a>(R{}));
static_assert(std::invocable<Invalid,Scan>);
int main(){T table;auto rows=ex::scan(table)|ex::prefer(ex::by_unique<^^R::a>(R{}),ex::full_scan);static_assert(decltype(rows)::access==ex::access_kind::unique_key);
#ifdef TRAVERSE
rows.for_each([](auto const&){});
#endif
}
