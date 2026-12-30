#include <ctdb/api.hpp>
struct Row { [[=ctdb::primary_key{}]] std::optional<int> id; };
ctdb::table<Row,8> invalid;
