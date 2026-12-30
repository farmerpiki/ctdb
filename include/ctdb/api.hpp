#pragma once

// Umbrella used to run identical sources against the module and header APIs.
// Module-only applications can simply write: import std; import ctdb;
#ifdef CTDB_USE_MODULES
#include <ctdb/detail/api_platform.hpp>
import std;
import ctdb;
#else
#include <ctdb/create_table_as.hpp>
#include <ctdb/group_commit.hpp>
#endif
