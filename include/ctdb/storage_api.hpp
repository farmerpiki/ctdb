#pragma once

// A narrow dual header/module API; direct module consumers import ctdb.storage.
#ifdef CTDB_USE_MODULES
#include <ctdb/detail/api_platform.hpp>
import std;
import ctdb.storage;
#else
#include <ctdb/create_table_as.hpp>
#endif
