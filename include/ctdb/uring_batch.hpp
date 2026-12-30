#pragma once
#include <limits>
#include <ctdb/uring.hpp>
#include <array>
#include <span>

namespace ctdb {
// Use one descriptor per underlying file, kept open until end_batch(). Aliased
// descriptors (dup or separate opens of one inode) are not dependency-tracked.
// Bounded copied-buffer submission queue. Ordinary operations use the existing
// synchronous linked adapter; only explicit groups enable concurrent writes.
// Overlaps use selective soft links where possible, otherwise wait only for conflicting ranges
// (in particular zero-fill must complete before overlapping WAL data).
template<std::size_t Depth = 32, std::size_t BufferBytes = 16384>
class uring_batch_io final : public storage_io {
    static_assert(Depth > 0 && Depth <= 4096 && BufferBytes > 0 && BufferBytes <= std::numeric_limits<int>::max());
    struct slot {
        std::array<unsigned char, BufferBytes> bytes{};
        int fd{};
        platform::file_offset offset{};
        std::size_t size{}, sent{};
        bool busy{};
        platform::io_uring_sqe* prepared{};
        std::size_t partner = Depth;
        bool parent{}, completed{};
        int result{};
    };
    std::array<slot, Depth> slots_{};
    std::array<platform::io_uring_sqe*, Depth> order_{};
    platform::io_uring ring_{};
    uring_io direct_;
    bool ready_{}, batching_{};
    int error_{};
    std::size_t pending_{}, queued_{}, submitted_{}, peak_{}, links_{}, reordered_{}, dependency_waits_{};
    void submit() noexcept {
        if (!queued_) return;
        // A partial/ambiguous submission cannot safely be treated as completion.
        if (platform::io_uring_submit(&ring_) != static_cast<int>(queued_)) std::terminate();
        submitted_ += queued_; queued_ = 0;
        for (auto& s : slots_) s.prepared = nullptr;
        peak_ = std::max(peak_, submitted_);
    }
    void prepare(std::size_t index) noexcept {
        auto& s = slots_[index];
        auto* sqe = platform::io_uring_get_sqe(&ring_);
        if (!sqe) std::terminate();
        platform::io_uring_prep_write(sqe, s.fd, s.bytes.data() + s.sent,
                           static_cast<unsigned>(s.size - s.sent), s.offset + static_cast<platform::file_offset>(s.sent));
        // Independent writes may run on io-wq concurrently; links are added only
        // when a subsequent overlapping write requires an ordering dependency.
        // Actual execution concurrency remains subject to filesystem/kernel locks.
        sqe->flags |= platform::async;
        platform::io_uring_sqe_set_data64(sqe, index + 1);
        s.prepared = sqe;
        order_[queued_++] = sqe;
    }
    void adjacent(std::size_t parent, std::size_t child) noexcept {
        std::size_t position{};
        while (position < queued_ && order_[position] != slots_[parent].prepared) ++position;
        if (position + 1 >= queued_) std::terminate();
        if (position + 2 == queued_) return;
        // Move the new child from the tail to immediately after its predecessor.
        // Existing chains shift as units; only an unpaired predecessor is eligible.
        auto next = *slots_[child].prepared;
        for (std::size_t i=queued_-1; i>position+1; --i) *order_[i] = *order_[i-1];
        *order_[position+1] = next;
        for (std::size_t i=0; i<queued_; ++i) slots_[order_[i]->user_data-1].prepared = order_[i];
        ++reordered_;
    }
    bool finish_inline(slot& s, int result, bool retry_cancel = false) noexcept {
        if (result < 0 && result != -platform::interrupted && !(retry_cancel && result == -platform::canceled)) {
            if (!error_) error_ = -result;
            return false;
        }
        if (result == 0) { if (!error_) error_ = platform::io_error; return false; }
        if (result > 0) {
            if (static_cast<std::size_t>(result) > s.size - s.sent) std::terminate();
            s.sent += static_cast<std::size_t>(result);
        }
        // Exceptional short/canceled chains are completed in dependency order.
        // Both original CQEs have already been consumed before touching buffers.
        while (!error_ && s.sent < s.size) {
            auto n = direct_.write_at(s.fd, s.bytes.data()+s.sent, s.size-s.sent, s.offset+static_cast<platform::file_offset>(s.sent));
            if (n < 0 && platform::error_number() == platform::interrupted) continue;
            if (n <= 0) { error_ = n == 0 ? platform::io_error : platform::error_number(); return false; }
            s.sent += static_cast<std::size_t>(n);
        }
        return !error_;
    }
    void finish_pair(slot& parent, slot& child) noexcept {
        bool retry_parent = parent.result == -platform::interrupted || (parent.result > 0 && static_cast<std::size_t>(parent.result) < parent.size-parent.sent);
        if (!error_ && finish_inline(parent, parent.result)) {
            // A short parent cancels its successor. If a kernel allowed the
            // successor to run, rewrite it after finishing initialization anyway.
            if (retry_parent && child.result >= 0) { child.sent = 0; child.result = -platform::canceled; }
            (void)finish_inline(child, child.result, retry_parent);
        }
        parent.busy = child.busy = false;
        parent.partner = child.partner = Depth;
        pending_ -= 2;
    }
    void reap() noexcept {
        submit();
        platform::io_uring_cqe* cqe{};
        int waited;
        do { waited = platform::io_uring_wait_cqe(&ring_, &cqe); } while (waited == -platform::interrupted);
        if (waited < 0 || !cqe->user_data || cqe->user_data > Depth) std::terminate();
        auto index = static_cast<std::size_t>(cqe->user_data - 1);
        auto result = cqe->res;
        platform::io_uring_cqe_seen(&ring_, cqe);
        auto& s = slots_[index];
        if (!s.busy || !submitted_) std::terminate();
        --submitted_;
        if (s.partner != Depth) {
            if (s.completed) std::terminate();
            s.completed = true; s.result = result;
            auto& other = slots_[s.partner];
            if (other.completed) {
                if (s.parent) finish_pair(s, other); else finish_pair(other, s);
            }
            return;
        }
        if (result == -platform::interrupted && !error_) { prepare(index); return; }
        if (result < 0) { if (!error_) error_ = -result; }
        else if (result == 0) { if (!error_) error_ = platform::io_error; }
        else {
            if (static_cast<std::size_t>(result) > s.size - s.sent) std::terminate();
            s.sent += static_cast<std::size_t>(result);
            if (s.sent < s.size && !error_) { prepare(index); return; }
        }
        s.busy = false; --pending_;
    }
    bool drain() noexcept {
        while (pending_) reap();
        if (error_) { platform::error_number() = error_; return false; }
        return true;
    }
public:
    uring_batch_io() = default;
    uring_batch_io(uring_batch_io const&) = delete;
    uring_batch_io& operator=(uring_batch_io const&) = delete;
    ~uring_batch_io() override {
        if (pending_) std::terminate(); // End every batch before releasing files/storage.
        if (ready_) platform::io_uring_queue_exit(&ring_);
    }
    [[nodiscard]] int initialize() noexcept {
        if (ready_) return -platform::already_active;
        // Initialize the direct ring first. An error is explicit, with no fallback.
        int result = direct_.initialize();
        if (result != 0 && result != -platform::already_active) return result;
        result = platform::io_uring_queue_init(static_cast<unsigned>(Depth), &ring_, 0);
        ready_ = result == 0;
        return result;
    }
    void reset_statistics() noexcept {
        if (pending_ || batching_) std::terminate();
        peak_ = links_ = reordered_ = dependency_waits_ = 0;
    }
    [[nodiscard]] std::size_t peak_outstanding_writes() const noexcept { return peak_; }
    [[nodiscard]] std::size_t linked_dependencies() const noexcept { return links_; }
    [[nodiscard]] std::size_t reordered_links() const noexcept { return reordered_; }
    [[nodiscard]] std::size_t dependency_waits() const noexcept { return dependency_waits_; }
    void begin_batch() noexcept override {
        if (batching_ || pending_) std::terminate();
        batching_ = true; error_ = 0;
    }
    int end_batch() noexcept override {
        bool good = drain(); batching_ = false; error_ = 0;
        return good ? 0 : -1;
    }
    platform::io_result write_at(int fd, void const* data, std::size_t size, platform::file_offset offset) noexcept override {
        if (!batching_) return direct_.write_at(fd, data, size, offset);
        if (!ready_) { platform::error_number() = platform::bad_descriptor; return -1; }
        if (!valid_range(offset, size)) return -1;
        if (error_) { platform::error_number() = error_; return -1; }
        if (!size) return 0;
        auto count = std::min(size, BufferBytes);
        // A soft link can order one unsubmitted dependency after reordering. Shared,
        // already-submitted, or multi-range dependencies wait only for overlaps.
        std::size_t overlap = Depth, overlaps{};
        auto const overlaps_write = [&](slot const& s) {
            return s.busy && s.fd == fd && offset < s.offset + static_cast<platform::file_offset>(s.size)
                && s.offset < offset + static_cast<platform::file_offset>(count);
        };
        for (std::size_t i=0; i<Depth; ++i) {
            if (overlaps_write(slots_[i])) { overlap=i; ++overlaps; }
        }
        bool link = overlaps == 1 && slots_[overlap].prepared
                    && slots_[overlap].partner == Depth && pending_ < Depth;
        if (overlaps && !link) {
            ++dependency_waits_;
            auto blocked = [&] {
                return std::ranges::any_of(slots_,overlaps_write);
            };
            while (blocked()) { reap(); if (error_) { platform::error_number()=error_; return -1; } }
        }
        while (pending_ == Depth) { reap(); if (error_) { platform::error_number() = error_; return -1; } }
        auto const available=std::ranges::find(slots_,false,&slot::busy);
        // pending_ < Depth guarantees a free slot; fail closed if violated.
        if(available==slots_.end()) {platform::error_number()=error_=platform::io_error;return -1;}
        auto const index=static_cast<std::size_t>(available-slots_.begin());
        auto& s=*available;
        std::ranges::copy(std::span(static_cast<unsigned char const*>(data),count),s.bytes.begin());
        s.fd = fd; s.offset = offset; s.size = count; s.sent = 0; s.busy = true;
        s.partner = Depth; s.completed = false;
        if (link) {
            auto& parent = slots_[overlap];
            parent.prepared->flags |= platform::link;
            parent.partner = index; parent.parent = true; parent.completed = false;
            s.partner = overlap; s.parent = false;
            ++links_;
        }
        ++pending_; prepare(index);
        if (link) adjacent(overlap, index);
        if (queued_ == Depth) submit();
        return static_cast<platform::io_result>(count);
    }
    int sync(int fd, bool directory) noexcept override {
        if (!drain()) return -1;
        return direct_.sync(fd, directory);
    }
    int write_sync(int fd, void const* data, std::size_t size, platform::file_offset offset) noexcept override {
        if (!batching_) return direct_.write_sync(fd, data, size, offset);
        return storage_io::write_sync(fd, data, size, offset);
    }
};
} // namespace ctdb
