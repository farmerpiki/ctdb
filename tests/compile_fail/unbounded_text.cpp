#include <ctdb/api.hpp>
struct Row { [[= ctdb::primary_key{}]] int id; std::string_view text; };
ctdb::table<Row, 4> invalid;
