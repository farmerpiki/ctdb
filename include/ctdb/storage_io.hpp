#pragma once
#include <ctdb/platform.hpp>
#include <cstddef>
#include <limits>
#include <cstdint>
#include <utility>

namespace ctdb {
// Borrowed buffers are released on return. Outside explicit batches, operations
// are synchronous. A batching transport must COPY bytes into owned storage
// before returning and report all deferred write errors from end_batch().
// Caller owns the implementation; use from one thread only.
class storage_io {
protected:
    storage_io() = default;
    storage_io(storage_io const&) = default;
    storage_io& operator=(storage_io const&) = default;
public:
    virtual ~storage_io() = default;
    // Optional copied-buffer write concurrency. No nested batches. end_batch
    // drains every write, reports failures, and restores synchronous operation.
    // It does NOT sync: callers must drain successfully before the barrier.
    virtual void begin_batch() noexcept {}
    virtual int end_batch() noexcept { return 0; }
    // Descriptors must not use O_APPEND (Linux pwrite otherwise appends).
    static bool valid_range(platform::file_offset offset, std::size_t size) noexcept {
        if (offset < 0) { platform::error_number() = platform::invalid_argument; return false; }
        if (std::cmp_greater(size, std::numeric_limits<platform::file_offset>::max() - offset)) { platform::error_number() = platform::file_too_large; return false; }
        return true;
    }
    virtual platform::io_result write_at(int fd, void const* data, std::size_t size, platform::file_offset offset) noexcept = 0;
    virtual int sync(int fd, bool directory) noexcept = 0;
    // Complete every write before the barrier; implementations may link the
    // operations, but must consume all completions before releasing the buffer.
    virtual int write_sync(int fd, void const* data, std::size_t size, platform::file_offset offset) noexcept {
        if (!valid_range(offset, size)) return -1;
        auto* bytes = static_cast<unsigned char const*>(data);
        std::size_t sent{};
        while (sent < size) {
            auto n = write_at(fd, bytes + sent, size - sent, offset + static_cast<platform::file_offset>(sent));
            if (n < 0 && platform::error_number() == platform::interrupted) continue;
            if (n <= 0) { if (n == 0) platform::error_number() = platform::io_error; return -1; }
            sent += static_cast<std::size_t>(n);
        }
        int result;
        do { result = sync(fd, false); } while (result < 0 && platform::error_number() == platform::interrupted);
        return result;
    }
};

// An explicit fdatasync baseline; the default engine retains its fsync backend.
class posix_data_io final : public storage_io {
public:
    platform::io_result write_at(int fd, void const* data, std::size_t size, platform::file_offset offset) noexcept override {
        if (!valid_range(offset, size)) return -1;
        return platform::pwrite(fd, data, size, offset);
    }
    int sync(int fd, bool directory) noexcept override {
        return directory ? platform::fsync(fd) : platform::fdatasync(fd);
    }
};
}
