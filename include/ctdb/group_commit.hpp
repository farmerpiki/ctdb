#pragma once
#include <ctdb/transactions.hpp>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <functional>

namespace ctdb {
// One executor calls run(); producers may concurrently submit(). The engine and
// its transport are exclusively owned by that executor until run() returns.
template<class Database, std::size_t Capacity = 64, std::size_t Batch = 32>
class group_commit {
    static_assert(Capacity > 0 && Batch > 0 && Batch <= Capacity);
    class batch_io final : public storage_io {
    public:
        storage_io& underlying;
        bool batching{};
        int pending = -1;
        explicit batch_io(storage_io& io) : underlying(io) {}
        platform::io_result write_at(int fd, void const* data, std::size_t size, platform::file_offset offset) noexcept override {
            return underlying.write_at(fd, data, size, offset);
        }
        int sync(int fd, bool directory) noexcept override {
            if (!batching || directory) return underlying.sync(fd, directory);
            // Only ordinary WAL commits are permitted inside a batch.
            if (pending != -1 && pending != fd) std::terminate();
            pending = fd;
            return 0;
        }
        int write_sync(int fd, void const* data, std::size_t size, platform::file_offset offset) noexcept override {
            return batching ? storage_io::write_sync(fd, data, size, offset)
                            : underlying.write_sync(fd, data, size, offset);
        }
        bool finish() noexcept {
            batching = false;
            bool written = underlying.end_batch() == 0;
            if (!written) { pending = -1; return false; }
            if (pending == -1) return true;
            int fd = std::exchange(pending, -1), result;
            do { result = underlying.sync(fd, false); } while (result < 0 && platform::error_number() == platform::interrupted);
            return result == 0;
        }
    } io_;
    Database database_;
public:
    template<class Statement, std::size_t Rows> class sql_request;
    // This deliberately does not expose begin/commit, maintenance, or raw DB views.
    // Read-your-writes callbacks must copy their results into request-owned storage;
    // those results are usable only after a successful completion.
    class transaction {
        Database& db_;
        friend class group_commit;
        template<class, std::size_t> friend class sql_request;
        explicit transaction(Database& db) : db_(db) {}
    public:
        template<sql::fixed_string Name, class Row> status insert(Row const& row) { return db_.template insert<Name>(row); }
        template<sql::fixed_string Name, class Key, class Row> status replace(Key key, Row const& row) { return db_.template replace<Name>(key, row); }
        template<sql::fixed_string Name, class Key> status erase(Key key) { return db_.template erase<Name>(key); }
        template<sql::fixed_string Table, sql::fixed_string Column> auto nextval() { return db_.template nextval<Table,Column>(); }
        template<sql::fixed_string Table, sql::fixed_string Column, class Value> status setval(Value value, bool called=true) { return db_.template setval<Table,Column>(value,called); }
        template<class Visitor> decltype(auto) read(Visitor&& visitor) const { return std::invoke(std::forward<Visitor>(visitor),db_.view()); }
    };
    struct result {
        status record{};
        storage_status storage{};
        std::uint64_t sequence{};
        explicit operator bool() const { return record.has_value() && storage.has_value(); }
    };
    class request {
        friend class group_commit;
        // 0 = available, 1 = queued/executing, 2 = complete.
        std::atomic<unsigned> state_{};
        result result_{};
        mutable std::mutex completion_mutex_;
        std::function_ref<status(transaction&) noexcept> execute_;
    public:
        // Borrow only lvalue callables/contexts. The signature and noexcept
        // requirement are checked before entering the heterogeneous queue.
        template<class Callable> requires std::is_nothrow_invocable_r_v<status,Callable&,transaction&>
        explicit request(Callable& callable) noexcept : execute_(callable) {}
        template<auto Function,class Context>
            requires std::is_nothrow_invocable_r_v<status,decltype(Function),Context&,transaction&>
        request(std::constant_wrapper<Function>,Context& context) noexcept
            // A structural callable avoids libstdc++'s function-address constant
            // assertion, which GCC instrumentation rejects for reflected callbacks.
            : execute_(std::cw<[](Context& object,transaction& tx) noexcept -> status {
                return std::invoke(Function,object,tx);
            }>,context) {}
        request(request const&) = delete;
        bool ready() const noexcept {
            if(state_.load(std::memory_order_acquire)!=2)return false;
            // Publication precedes notify_all. Join the notifier's critical
            // section before permitting immediate request destruction/reuse.
            std::lock_guard lock(completion_mutex_);
            return true;
        }
        result wait() const noexcept {
            for(auto state=state_.load(std::memory_order_acquire);state!=2;
                state=state_.load(std::memory_order_acquire))state_.wait(state,std::memory_order_acquire);
            std::lock_guard lock(completion_mutex_);
            return result_;
        }
    };
    // One compiled SQL statement (including its WITH stages) per transaction.
    // Owns all bounded SQL workspace; returned text remains valid until reuse.
    template<class Statement, std::size_t Rows> class sql_request {
        static_assert(std::same_as<typename Statement::catalog_type, typename Database::schema_type>, "ctdb: queued SQL catalog must match database schema");
        friend class group_commit;
        typename Statement::parameters parameters_;
        typename Statement::template workspace<Rows> workspace_{};
        request job_{std::cw<execute>, *this};
        static status execute(sql_request& self,transaction& tx) noexcept {
            self.workspace_.touched.clear();
            return Statement::pipeline::run(tx.db_.committed_view(), tx.db_, self.parameters_,
                                           self.workspace_.stages, self.workspace_.touched);
        }
    public:
        explicit sql_request(typename Statement::parameters params) : parameters_(params) {}
        bool ready() const noexcept { return job_.ready(); }
        result wait() const noexcept { return job_.wait(); }
        template<class Visitor> result wait(Visitor&& visitor) const {
            auto outcome = job_.wait();
            if (outcome) Statement::pipeline::output(workspace_.stages).for_each(std::forward<Visitor>(visitor));
            return outcome;
        }
    };
private:
    std::mutex mutex_;
    std::condition_variable wake_;
    std::array<request*, Capacity> queue_{};
    std::size_t head_{}, count_{}, outstanding_{};
    bool stopping_{}, started_{}, failed_{};
    void complete(request& r) {
        std::lock_guard lock(mutex_);
        --outstanding_;
        std::lock_guard completion_lock(r.completion_mutex_);
        r.state_.store(2, std::memory_order_release);
        r.state_.notify_all();
    }
public:
    explicit group_commit(storage_io& io, wal_options options = {}) : io_(io), database_(io_, options) {}
    // Setup/recovery only, before run(). No direct engine access while serving.
    storage_status create(std::string_view path) { std::lock_guard lock(mutex_); if (started_ || outstanding_) return std::unexpected(storage_error::transaction_active); return database_.create(path); }
    storage_status open(std::string_view path) { std::lock_guard lock(mutex_); if (started_ || outstanding_) return std::unexpected(storage_error::transaction_active); return database_.open(path); }
    // Request, context, and copied output must live until completion. Do not modify
    // them or submit the same request again until all observers consumed its result.
    bool submit(request& r) {
        std::lock_guard lock(mutex_);
        if (stopping_ || outstanding_ == Capacity) return false;
        auto state = r.state_.load(std::memory_order_acquire);
        if (state == 1 || !r.state_.compare_exchange_strong(state, 1, std::memory_order_acq_rel)) return false;
        queue_[(head_ + count_) % Capacity] = &r;
        ++count_; ++outstanding_;
        wake_.notify_one();
        return true;
    }
    template<class Statement, std::size_t Rows>
    bool submit(sql_request<Statement, Rows>& r) { return submit(r.job_); }
    // Drain accepted requests, then return from run(). Join the executor before
    // destroying this service or the borrowed transport. Safe to call repeatedly.
    void stop() { std::lock_guard lock(mutex_); stopping_ = true; wake_.notify_one(); }
    void run() {
        {
            std::lock_guard lock(mutex_);
            if (started_) std::terminate();
            started_ = true;
        }
        for (;;) {
            std::array<request*, Batch> batch{};
            std::size_t size{};
            {
                std::unique_lock lock(mutex_);
                wake_.wait(lock, [&] { return count_ || stopping_; });
                if (!count_) return;
            }
            io_.batching = true;
            io_.underlying.begin_batch();
            // Admit arrivals while executing, but freeze the group before sync.
            // The hard cap prevents a busy queue from indefinitely postponing durability.
            while (size < Batch) {
                request* r;
                {
                    std::lock_guard lock(mutex_);
                    if (!count_) break;
                    r = queue_[head_]; head_ = (head_ + 1) % Capacity; --count_;
                }
                batch[size++] = r;
                r->result_ = {};
                if (failed_) { r->result_.storage = std::unexpected(storage_error::recovery_required); continue; }
                r->result_.storage = database_.begin();
                if (!r->result_.storage) { failed_ = true; continue; }
                transaction tx(database_);
                r->result_.record = r->execute_(tx);
                if (!r->result_.record) r->result_.storage = database_.rollback();
                else r->result_.storage = database_.commit();
                if (!r->result_.storage) failed_ = true;
                r->result_.sequence = database_.committed_sequence();
            }
            if (!failed_ && io_.pending != -1 && !database_.prepare_next_group()) failed_ = true;
            bool durable = io_.finish();
            // A failed append may leave a partial frame. Do not acknowledge any
            // successful transaction from this group or serve further reads/writes.
            bool uncertain = failed_ || !durable;
            failed_ = uncertain;
            for (std::size_t i = 0; i < size; ++i) {
                auto& r = *batch[i];
                if (uncertain && r.result_) r.result_.storage = std::unexpected(storage_error::durability_uncertain);
                complete(r);
            }
        }
    }
};
} // namespace ctdb
