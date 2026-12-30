#pragma once

// Standalone memory/schema API; import query_api.hpp separately for SQL queries.
#ifdef CTDB_USE_MODULES
#include <ctdb/detail/api_platform.hpp>
import std;
import ctdb.memory;
#else
#include <ctdb/database.hpp>
#endif
