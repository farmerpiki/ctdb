#pragma once
// Macros and POSIX declarations are not exported by the standard module.
// Put textual system headers before imports (GCC 16 declaration merging).
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <unistd.h>
#include <sys/file.h>
#include <sys/stat.h>
