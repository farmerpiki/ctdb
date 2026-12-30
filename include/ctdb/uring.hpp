#pragma once
#include <ctdb/storage_io.hpp>
#include <ctdb/platform_uring.hpp>
#include <algorithm>
#include <climits>
#include <exception>
#include <limits>

namespace ctdb {
// Dedicated caller-thread ring. Setup is explicit and may allocate/map memory;
// operations borrow buffers and use no application heap allocation.
class uring_io final : public storage_io {
    platform::io_uring ring_{};
    bool ready_{};
    bool link_writes_ = true;

    int complete() noexcept {
        int submitted;
        do { submitted = platform::io_uring_submit(&ring_); } while (submitted == -platform::interrupted);
        // Once the SQ tail is published, an ambiguous driver failure must never
        // release a borrowed buffer. Fail closed, like a strict join failure.
        if (submitted < 0) std::terminate();
        platform::io_uring_cqe* cqe = nullptr;
        int waited;
        do { waited = platform::io_uring_wait_cqe(&ring_, &cqe); } while (waited == -platform::interrupted);
        if (waited < 0) std::terminate();
        int result = cqe->res;
        platform::io_uring_cqe_seen(&ring_, cqe);
        if (result < 0) { platform::error_number() = -result; return -1; }
        return result;
    }
    platform::io_uring_sqe* acquire() noexcept {
        if (!ready_) { platform::error_number() = platform::bad_descriptor; return nullptr; }
        auto* sqe = platform::io_uring_get_sqe(&ring_);
        if (!sqe) std::terminate(); // Dedicated ring holds at most one two-SQE chain.
        return sqe;
    }
public:
    // Keep the sequential path for controlled comparisons.
    explicit uring_io(bool link_writes = true) : link_writes_(link_writes) {}
    uring_io(uring_io const&) = delete;
    uring_io& operator=(uring_io const&) = delete;
    ~uring_io() override { if (ready_) platform::io_uring_queue_exit(&ring_); }
    // Returns 0 or negative platform::error_number(). No silent backend fallback.
    [[nodiscard]] int initialize() noexcept {
        if (ready_) return -platform::already_active;
        auto result = platform::io_uring_queue_init(2, &ring_, 0);
        ready_ = result == 0;
        return result;
    }
    platform::io_result write_at(int fd, void const* data, std::size_t size, platform::file_offset offset) noexcept override {
        if (!valid_range(offset, size)) return -1;
        auto* sqe = acquire();
        if (!sqe) return -1;
        platform::io_uring_prep_write(sqe, fd, data, std::min(size, std::size_t(std::numeric_limits<int>::max())), offset);
        return complete();
    }
    int sync(int fd, bool directory) noexcept override {
        auto* sqe = acquire();
        if (!sqe) return -1;
        platform::io_uring_prep_fsync(sqe, fd, directory ? 0 : platform::data_sync);
        return complete();
    }
    int write_sync(int fd, void const* data, std::size_t size, platform::file_offset offset) noexcept override {
        if (!valid_range(offset, size)) return -1;
        if (!link_writes_ || size == 0 || size > std::numeric_limits<int>::max())
            return storage_io::write_sync(fd, data, size, offset);
        auto* write_sqe = acquire();
        if (!write_sqe) return -1;
        auto* sync_sqe = acquire();
        if (!sync_sqe) std::terminate();
        platform::io_uring_prep_write(write_sqe, fd, data, static_cast<unsigned>(size), offset);
        write_sqe->flags |= platform::link; // Soft link: failure cancels the barrier.
        platform::io_uring_sqe_set_data64(write_sqe, 1);
        platform::io_uring_prep_fsync(sync_sqe, fd, platform::data_sync);
        platform::io_uring_sqe_set_data64(sync_sqe, 2);
        // Both SQEs must be submitted together. An ambiguous/partial submission
        // cannot safely release borrowed storage or promise link ordering.
        if (platform::io_uring_submit(&ring_) != 2) std::terminate();
        int results[2]{};
        bool seen[2]{};
        for (unsigned i = 0; i < 2; ++i) {
            platform::io_uring_cqe* cqe = nullptr;
            int waited;
            do { waited = platform::io_uring_wait_cqe(&ring_, &cqe); } while (waited == -platform::interrupted);
            if (waited < 0 || cqe->user_data < 1 || cqe->user_data > 2) std::terminate();
            auto index = cqe->user_data - 1;
            if (seen[index]) std::terminate();
            seen[index] = true; results[index] = cqe->res;
            platform::io_uring_cqe_seen(&ring_, cqe);
        }
        // Drain BOTH CQEs even if one fails. A short successful write also
        // breaks a soft link; finish its remainder then issue a fresh barrier.
        if (results[0] == -platform::interrupted) return storage_io::write_sync(fd, data, size, offset);
        if (results[0] < 0) { platform::error_number() = -results[0]; return -1; }
        auto written = static_cast<std::size_t>(results[0]);
        if (written > size) std::terminate();
        if (written < size) {
            if (written == 0) { platform::error_number() = platform::io_error; return -1; }
            if (results[1] < 0 && results[1] != -platform::canceled) { platform::error_number() = -results[1]; return -1; }
            return storage_io::write_sync(fd, static_cast<unsigned char const*>(data) + written, size - written, offset + static_cast<platform::file_offset>(written));
        }
        if (results[1] == -platform::interrupted) return storage_io::write_sync(fd, data, 0, offset);
        if (results[1] < 0) { platform::error_number() = -results[1]; return -1; }
        return 0;
    }
};
}
