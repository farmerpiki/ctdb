#pragma once
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

// Linux ABI boundary: system declarations and macros stay here.
namespace ctdb::platform {
using file_offset = ::off_t;
using io_result = ::ssize_t;
using file_status = struct ::stat;
inline int& error_number() noexcept { return errno; }
inline bool is_regular_file(::mode_t mode) noexcept { return S_ISREG(mode); }
inline constexpr int read_only = O_RDONLY;
inline constexpr int write_only = O_WRONLY;
inline constexpr int read_write = O_RDWR;
inline constexpr int close_on_exec = O_CLOEXEC;
inline constexpr int create = O_CREAT;
inline constexpr int directory = O_DIRECTORY;
inline constexpr int exclusive = O_EXCL;
inline constexpr int no_follow = O_NOFOLLOW;
inline constexpr int nonblocking = O_NONBLOCK;
inline constexpr int symlink_no_follow = AT_SYMLINK_NOFOLLOW;
inline constexpr int lock_exclusive = LOCK_EX;
inline constexpr int lock_nonblocking = LOCK_NB;
inline constexpr int already_exists = EEXIST;
inline constexpr int interrupted = EINTR;
inline constexpr int would_block = EWOULDBLOCK;
inline constexpr int file_too_large = EFBIG;
inline constexpr int invalid_argument = EINVAL;
inline constexpr int io_error = EIO;
inline constexpr int already_active = EALREADY;
inline constexpr int bad_descriptor = EBADF;
inline constexpr int canceled = ECANCELED;
using ::pwrite;
using ::pread;
using ::fsync;
using ::fdatasync;
using ::close;
using ::fstat;
using ::getpid;
using ::open;
using ::openat;
using ::renameat;
using ::unlinkat;
using ::flock;
using ::fstatat;
using ::ftruncate;
}
