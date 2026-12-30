#pragma once

// Snapshots/WAL and memory/schema API; import query_api.hpp separately for SQL.
#ifdef CTDB_USE_MODULES
#include <ctdb/detail/api_platform.hpp>
import std;
import ctdb.persistence;
#else
#include <ctdb/transactions.hpp>
#endif
