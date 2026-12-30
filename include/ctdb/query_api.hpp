#pragma once

// A narrow dual header/module API; direct module consumers import ctdb.query.
#ifdef CTDB_USE_MODULES
#include <ctdb/detail/api_platform.hpp>
import std;
import ctdb.query;
#else
#include <ctdb/sql.hpp>
#endif
