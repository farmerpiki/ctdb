#pragma once
#include <liburing.h>
namespace ctdb::platform {
using ::io_uring;
using ::io_uring_cqe;
using ::io_uring_sqe;
using ::io_uring_cqe_seen;
using ::io_uring_get_sqe;
using ::io_uring_prep_fsync;
using ::io_uring_prep_write;
using ::io_uring_queue_exit;
using ::io_uring_queue_init;
using ::io_uring_submit;
using ::io_uring_wait_cqe;
using ::io_uring_sqe_set_data64;
inline constexpr decltype(io_uring_sqe::flags) link = IOSQE_IO_LINK;
inline constexpr decltype(io_uring_sqe::flags) async = IOSQE_ASYNC;
inline constexpr unsigned data_sync = IORING_FSYNC_DATASYNC;
}
