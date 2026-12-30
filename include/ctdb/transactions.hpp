#pragma once
#include <ctdb/persistence.hpp>

namespace ctdb::detail::disk {
template<bool Writing> struct byte_cursor {
    std::span<std::conditional_t<Writing,unsigned char,unsigned char const>> bytes;
    static constexpr bool writing=Writing;
    std::size_t position{};
    bool good = true;
    constexpr unsigned char byte(unsigned char value = 0) {
        if (!good || position >= bytes.size()) { good = false; return 0; }
        if constexpr (Writing) bytes[position] = value;
        return bytes[position++];
    }
    constexpr std::uint64_t number(std::uint64_t value = 0, unsigned width = 8) {
        if (!good || width>8 || position>bytes.size() || width>bytes.size()-position) { good=false; return 0; }
        return transfer_word(value,width,good,[&](unsigned char part){return byte(part);});
    }
};
using byte_reader=byte_cursor<false>;
using byte_writer=byte_cursor<true>;
template<class Row> consteval std::size_t minimum_row_bytes() {
    std::size_t result{};
    template for(constexpr auto field:std::define_static_array(ctdb::detail::members<Row>())) {
        using T=[:std::meta::type_of(field):];
        if constexpr(ctdb::detail::nullable_type(^^T))++result;
        else if constexpr(ctdb::detail::borrowed_payload_type(^^T))result+=sizeof(std::uint64_t);
        else if constexpr(ctdb::detail::packed_bits<T>)result+=4;
        else result+=sizeof(T);
    }
    return result;
}
constexpr std::uint64_t word_hash(std::initializer_list<std::uint64_t> words) {
    auto result = basis;
    for (auto word : words) hash_word(result,word);
    return result;
}
// Every encoded byte is 1..16. A zero byte is unwritten preallocated space,
// including the first unwritten byte of a torn final append. This costs 2x the
// logical WAL bytes but avoids a separate per-commit end-pointer write/barrier.
struct nonzero_stream {
    stream& raw;
    bool writing;
    bool good = true, io_error = false, end_of_log = false;
    std::uint64_t hash = basis, transferred{};
    unsigned char byte(unsigned char value = 0, bool checksum = true) {
        if (!good) return 0;
        if (writing) {
            raw.byte((value >> 4) + 1, false); raw.byte((value & 15) + 1, false);
            good = raw.good; io_error = raw.io_error;
        } else {
            unsigned char parts[2]{};
            for (auto& part : parts) {
                part = raw.byte(0, false);
                if (!raw.good) {
                    good = false; io_error = raw.io_error;
                    end_of_log = !io_error; return 0;
                }
                if (part == 0) { good = false; end_of_log = true; return 0; }
                if (part > 16) { good = false; return 0; }
            }
            value = static_cast<unsigned char>(((parts[0] - 1) << 4) | (parts[1] - 1));
        }
        ++transferred;
        if (checksum) hash_byte(hash, value);
        return value;
    }
    std::uint64_t number(std::uint64_t value = 0, unsigned width = 8, bool checksum = true) {
        return transfer_word(value,width,good,[&](unsigned char part){return byte(part,checksum);});
    }
    void flush() { raw.flush(); good = raw.good; io_error = raw.io_error; }
};
inline bool sync(int fd, storage_io* io = nullptr, bool directory = false) {
    int result;
    do { result = io ? io->sync(fd, directory) : platform::fsync(fd); } while (result < 0 && platform::error_number() == platform::interrupted);
    return result == 0;
}
} // namespace ctdb::detail::disk

namespace ctdb::detail {
// The mutation layer can share a row's durability barrier without attaching its
// declarations to this module or exposing deferred sequence allocation publicly.
class transaction_engine {
protected:
    template<sql::fixed_string Table,sql::fixed_string Column,class Engine>
    static auto row_sequence(Engine& engine) {return engine.template nextval_for_row<Table,Column>();}
};
}

namespace ctdb {
struct wal_options {
    // Zero keeps the append-only format. Nonzero initializes real zero-filled
    // storage in chunks of this many bytes, with a separately encoded WAL end.
    std::size_t preallocate_bytes = 0;
    // Optional group-commit lookahead: initialize this much spare space before
    // the current group's barrier, for use by subsequent groups. Zero is on-demand.
    std::size_t preallocate_ahead_bytes = 0;
};
// One writer, explicit transactions, durable redo log. No runtime heap allocation.
// TransactionBytes bounds encoded edits per transaction, not the total WAL size.
template<class Schema, std::size_t TransactionBytes, std::size_t... Capacities>
class transactional_database : private detail::database_engine {
    static_assert(TransactionBytes > 0);
    using memory_database = database<Schema, Capacities...>;
    std::array<memory_database, 2> databases_{};
    std::array<unsigned char, TransactionBytes> edits_{};
    std::array<std::uint64_t, detail::sequence_bank<Schema>::definitions.size()> durable_sequence_high_{};
    storage_io* io_ = nullptr;
    wal_options options_{};
    bool preallocated_{};
    platform::file_offset logical_end_{}, physical_end_{};
    unsigned active_{};
    bool transaction_{}, poisoned_{}, pending_sequence_{};
    detail::disk::descriptor fd_, directory_fd_;
    std::array<char, 4096> filename_{};
    std::size_t used_{};
    std::uint64_t sequence_{};
    static constexpr std::uint64_t magic = 0x314c415742445443ull; // CTDBWAL1
    static constexpr std::uint64_t frame_magic = 0x31584e5442445443ull;
    static constexpr std::uint64_t commit_magic = 0x31544d4342445443ull;
    static constexpr std::uint64_t base_magic = 0x3145534142445443ull;
    static constexpr auto fingerprint = detail::disk::schema_id<Schema>();
    enum class operation : unsigned char { insert = 1, replace = 2, erase = 3, reserve_sequence = 4, set_sequence = 5 };
    decltype(auto) current(this auto& self) noexcept { return (self.databases_[self.active_]); }
    decltype(auto) working(this auto& self) noexcept { return (self.databases_[1-self.active_]); }
    bool readers() const { return database_readers(databases_[0]) || database_readers(databases_[1]); }
    template<std::size_t I> static consteval auto name() {
        constexpr auto text=Schema::names[I];
        char value[text.size()+1]{};
        std::ranges::copy(text,value);
        return sql::fixed_string(value);
    }
    static void reset(memory_database& db) { std::destroy_at(&db); std::construct_at(&db); }
    // Only startup/rollback copy the database. Successful commits replay their edits.
    static void clone(memory_database const& from, memory_database& to) {
        reset(to);
        database_sequences(to)=database_sequences(from);
        template for (constexpr auto i : std::views::iota(std::size_t{0}, Schema::size)) {
            std::get<i>(database_tables(from)).for_each([&](auto row) {
                // Same schema/capacities; source rows already validated. Populate before FK checks.
                (void)std::get<i>(database_tables(to)).insert(row);
            });
        }
    }
    template<class Key> static Key key_from_bits(std::uint64_t value) {
        if constexpr (std::same_as<Key, bool>) return value != 0;
        else return std::bit_cast<Key>(static_cast<std::make_unsigned_t<Key>>(value));
    }
    storage_status apply(memory_database& target, std::size_t size) {
        detail::disk::byte_reader input{std::span(edits_).first(size)};
        while (input.good && input.position < size) {
            auto op = static_cast<operation>(input.byte());
            auto table = input.number(), key = input.number();
            if (op==operation::reserve_sequence || op==operation::set_sequence) {
                auto& bank=database_sequences(target);
                const auto called=op==operation::set_sequence ? input.byte() : 1;
                if (!input.good || table>=bank.states.size() || called>1) return std::unexpected(storage_error::corrupt_data);
                if (op==operation::reserve_sequence && key<bank.states[table].high) return std::unexpected(storage_error::corrupt_data);
                if (!bank.states[table].restore(bank.definitions[table],key,called)) return std::unexpected(storage_error::corrupt_data);
                continue;
            }
            if (!input.good || table >= Schema::size || op < operation::insert || op > operation::erase)
                return std::unexpected(storage_error::corrupt_data);
            status result;
            template for (constexpr auto i : std::views::iota(std::size_t{0}, Schema::size)) {
                if (table == i) {
                    using Row = typename memory_database::template row_type<name<i>()>;
                    using Key = typename memory_database::template key_type<name<i>()>;
                    auto typed_key = key_from_bits<Key>(key);
                    if (op == operation::erase) {
                        if constexpr(detail::keyed<Row>)result = target.template erase<name<i>()>(typed_key);
                        else return std::unexpected(storage_error::corrupt_data);
                    }
                    else {
                        [[indeterminate]] typename detail::layout<Row>::type storage;
                        Row row{};
                        if (!detail::disk::read_row<Row>(input, storage, row)) return std::unexpected(storage_error::corrupt_data);
                        if (op == operation::insert) result = target.template insert<name<i>()>(row);
                        else {
                            if constexpr(detail::keyed<Row>)result = target.template replace<name<i>()>(typed_key, row);
                            else return std::unexpected(storage_error::corrupt_data);
                        }
                    }
                }
            }
            if (!result) return std::unexpected(result.error() == error::capacity ? storage_error::capacity : storage_error::constraint_violation);
        }
        if (!input.good) return std::unexpected(storage_error::corrupt_data);
        return {};
    }
    status can_edit() const {
        if (poisoned_) return std::unexpected(error::recovery_required);
        if (!transaction_ || fd_.value < 0) return std::unexpected(error::transaction_required);
        if (readers()) return std::unexpected(error::readers_active);
        return {};
    }
    template<sql::fixed_string Name, operation Op>
    status edit(typename memory_database::template key_type<Name> key,
                typename memory_database::template row_type<Name> const* row) {
        if (auto result = can_edit(); !result) return result;
        if constexpr(Op!=operation::erase) {
            using Row=typename memory_database::template row_type<Name>;
            if(auto valid=detail::row_codec<Row>::validate(*row);!valid)return valid;
        }
        constexpr auto minimum=[] consteval {
            constexpr std::size_t header=1+2*sizeof(std::uint64_t);
            if constexpr(Op==operation::erase)return header;
            else return header+detail::disk::minimum_row_bytes<typename memory_database::template row_type<Name>>();
        }();
        if(used_>edits_.size() || edits_.size()-used_<minimum)return std::unexpected(error::transaction_capacity);
        detail::disk::byte_writer output{std::span(edits_).subspan(used_)};
        output.byte(static_cast<unsigned char>(Op));
        output.number(database_index<Name,memory_database>()); output.number(static_cast<std::uint64_t>(key));
        if constexpr (Op != operation::erase) detail::disk::write_row(output, *row);
        if (!output.good) return std::unexpected(error::transaction_capacity);
        status result;
        if constexpr (Op == operation::insert) result = working().template insert<Name>(*row);
        else if constexpr (Op == operation::replace) result = working().template replace<Name>(key, *row);
        else result = working().template erase<Name>(key);
        if (result) used_ += output.position;
        return result;
    }
    static bool named_inode(int fd, int directory, char const* filename) {
        platform::file_status opened{}, named{};
        return platform::fstat(fd, &opened) == 0 &&
            platform::fstatat(directory, filename, &named, platform::symlink_no_follow) == 0 &&
            opened.st_dev == named.st_dev && opened.st_ino == named.st_ino;
    }
    // Initialize actual blocks, not merely sparse length or unwritten extents.
    bool zeroes(int fd, platform::file_offset first, platform::file_offset last) const {
        std::array<unsigned char, 65536> zero{};
        while (first < last) {
            auto size = static_cast<std::size_t>(std::min<platform::file_offset>(last - first, zero.size()));
            auto n = io_ ? io_->write_at(fd, zero.data(), size, first) : platform::pwrite(fd, zero.data(), size, first);
            if (n < 0 && platform::error_number() == platform::interrupted) continue;
            if (n <= 0) return false;
            first += n;
        }
        return true;
    }
    bool reserve(int fd, platform::file_offset needed, platform::file_offset& physical) const {
        if (!preallocated_ || needed <= physical) return true;
        auto chunk = options_.preallocate_bytes ? options_.preallocate_bytes : 16 * 1024 * 1024;
        auto maximum = static_cast<std::uint64_t>(std::numeric_limits<platform::file_offset>::max());
        if (chunk > maximum || static_cast<std::uint64_t>(needed) > maximum - (chunk - 1)) return false;
        auto target = static_cast<platform::file_offset>((static_cast<std::uint64_t>(needed) + chunk - 1) / chunk * chunk);
        if (!zeroes(fd, physical, target)) return false;
        physical = target;
        return true;
    }
    template<class Output> void base_body(Output& out) const {
        out.number(sequence_); out.number(Schema::size);
        std::apply([&](auto const&... tables) {
            ([&] { out.number(tables.size()); tables.for_each([&](auto row) { detail::disk::write_row(out, row); }); }(), ...);
        }, database_tables(current()));
        // A compacted baseline must retain the WAL lookahead, not the value
        // currently visible through the sequence's SQL CACHE setting.
        for (const auto i : std::views::iota(std::size_t{0}, durable_sequence_high_.size())) {
            out.number(durable_sequence_high_[i]);
            out.byte(database_sequences(current()).states[i].called);
        }
        out.number(out.hash, 8, false); out.number(base_magic, 8, false); out.flush();
    }
    storage_status write_base(int fd, platform::file_offset& written) const {
        detail::disk::stream out{fd, true, io_};
        auto version = preallocated_ ? 4 : 2;
        out.number(magic); out.number(version); out.number(fingerprint);
        out.number(detail::disk::word_hash({magic, static_cast<std::uint64_t>(version), fingerprint}));
        if (preallocated_) { detail::disk::nonzero_stream encoded{out, true}; base_body(encoded); }
        else base_body(out);
        if (!out.good) return std::unexpected(storage_error::io);
        written = static_cast<platform::file_offset>(out.transferred);
        return {};
    }
    template<class Input> storage_status read_base(Input& in, std::uint64_t& sequence) {
        sequence = in.number();
        if (in.number() != Schema::size || !in.good)
            return std::unexpected(in.io_error ? storage_error::io : storage_error::corrupt_data);
        storage_status result;
        std::apply([&](auto&... tables) {
            ([&] {
                if (!result) return;
                auto count = in.number();
                using Table = std::remove_reference_t<decltype(tables)>;
                using Row = typename Table::row_type;
                if (!in.good) { result = std::unexpected(storage_error::corrupt_data); return; }
                if (count > Table::capacity) { result = std::unexpected(storage_error::capacity); return; }
                for (std::uint64_t i = 0; i < count; ++i) {
                    [[indeterminate]] typename detail::layout<Row>::type storage; Row row{};
                    if (!detail::disk::read_row<Row>(in, storage, row)) {
                        result = std::unexpected(storage_error::corrupt_data); return;
                    }
                    if (!tables.insert(row)) { result = std::unexpected(storage_error::constraint_violation); return; }
                }
            }(), ...);
        }, database_tables(working()));
        if (in.io_error) return std::unexpected(storage_error::io);
        if (!result) return result;
        if (!database_sequences(working()).read(in)) return std::unexpected(in.io_error ? storage_error::io : storage_error::corrupt_data);
        auto expected = in.hash;
        auto checksum = in.number(0, 8, false), marker = in.number(0, 8, false);
        if (!in.good || checksum != expected || marker != base_magic)
            return std::unexpected(in.io_error ? storage_error::io : storage_error::corrupt_data);
        // Baselines may contain cyclic or forward references; validate after all tables load.
        template for (constexpr auto i : std::views::iota(std::size_t{0}, Schema::size)) {
            std::get<i>(database_tables(working())).for_each_while([&](auto row) {
                if (!Schema::template validate_checks<i>(row) || !database_references<i>(working(),row)) result = std::unexpected(storage_error::constraint_violation);
                return bool(result);
            });
        }
        return result;
    }
    // Decode one transaction independently of its physical encoding. False is
    // an interrupted frame; the caller owns EOF/padding/truncation policy.
    template<class Input>
    std::expected<bool, storage_error> recover_frame(Input& in, std::uint64_t& sequence,
                                                    std::optional<std::uint64_t> remaining = {}) {
        auto tag = in.number(), id = in.number(), length = in.number(), header_hash = in.number();
        if (!in.good) {
            if (in.io_error) return std::unexpected(storage_error::io);
            return false;
        }
        if (tag != frame_magic || sequence == std::numeric_limits<std::uint64_t>::max() ||
            id != sequence + 1 || header_hash != detail::disk::word_hash({tag, id, length}))
            return std::unexpected(storage_error::corrupt_data);
        // A valid append header can advertise an unfinished payload. Test that
        // before the transaction budget, matching interrupted-append recovery.
        if (remaining && (*remaining < 16 || length > *remaining - 16)) return false;
        if (length > TransactionBytes) return std::unexpected(storage_error::log_capacity);
        auto hash = header_hash;
        for (std::size_t i = 0; i < length && in.good; ++i) {
            edits_[i] = in.byte(); detail::disk::hash_byte(hash, edits_[i]);
        }
        auto stored_hash = in.number(), committed = in.number();
        if (!in.good) {
            if (in.io_error) return std::unexpected(storage_error::io);
            return false;
        }
        if (hash != stored_hash || committed != commit_magic)
            return std::unexpected(storage_error::corrupt_data);
        if (auto result = apply(working(), length); !result) return std::unexpected(result.error());
        ++sequence;
        return true;
    }
    storage_status recover_preallocated(detail::disk::stream& raw, int fd, platform::file_offset size,
                                         std::uint64_t version, std::uint64_t& sequence) {
        detail::disk::nonzero_stream in{raw, false};
        if (version == 4) if (auto result = read_base(in, sequence); !result) return result;
        platform::file_offset position = static_cast<platform::file_offset>(raw.transferred);
        while (position < size) {
            auto result = recover_frame(in, sequence);
            if (!result) return std::unexpected(result.error());
            if (!*result) break;
            position = static_cast<platform::file_offset>(raw.transferred);
        }
        if (in.io_error) return std::unexpected(storage_error::io);
        if (!in.good && !in.end_of_log) return std::unexpected(storage_error::corrupt_data);
        // A zero inside a completed record cannot silently hide subsequent bytes.
        // Read errors are not EOF. The untouched reserve must be entirely zero.
        auto dirty_end = static_cast<platform::file_offset>(raw.transferred);
        if (!raw.consume_zeroes(static_cast<std::uint64_t>(size) - raw.transferred))
            return std::unexpected(raw.io_error ? storage_error::io : storage_error::corrupt_data);
        // Erase only the interrupted frame prefix; never recycle stale suffixes.
        if (dirty_end > position && !zeroes(fd, position, dirty_end)) return std::unexpected(storage_error::io);
        if (!detail::disk::sync(fd, io_)) return std::unexpected(storage_error::io);
        logical_end_ = position; physical_end_ = size;
        return {};
    }
    storage_status recover(int fd, platform::file_offset size, std::uint64_t& sequence) {
        detail::disk::stream in{fd, false};
        auto file_magic = in.number(), version = in.number(), schema = in.number(), checksum = in.number();
        if (!in.good) return std::unexpected(in.io_error ? storage_error::io : storage_error::corrupt_data);
        if (file_magic != magic || (version < 1 || version > 4) || checksum != detail::disk::word_hash({file_magic, version, schema}))
            return std::unexpected(storage_error::invalid_format);
        if (schema != fingerprint) return std::unexpected(storage_error::schema_mismatch);
        reset(working()); sequence = 0;
        preallocated_ = version >= 3;
        if (preallocated_) return recover_preallocated(in, fd, size, version, sequence);
        if (version == 2) {
            if (auto result = read_base(in, sequence); !result) return result;
        }
        platform::file_offset position = static_cast<platform::file_offset>(in.transferred);
        while (size - position >= 32) {
            auto result = recover_frame(in, sequence, static_cast<std::uint64_t>(size - position - 32));
            if (!result) return std::unexpected(result.error());
            if (!in.good) return std::unexpected(in.io_error ? storage_error::io : storage_error::corrupt_data);
            if (!*result) break;
            position = static_cast<platform::file_offset>(in.transferred);
        }
        // Remove incomplete tail under exclusive lock, then durably establish recovered state.
        if (position != size && platform::ftruncate(fd, position) != 0) return std::unexpected(storage_error::io);
        if (!detail::disk::sync(fd, io_)) return std::unexpected(storage_error::io);
        logical_end_ = physical_end_ = position;
        return {};
    }
    storage_status connect(std::string_view path, bool create) {
        if (fd_.value >= 0) return std::unexpected(storage_error::already_open);
        if (readers()) return std::unexpected(storage_error::readers_active);
        detail::disk::path_parts parts;
        if (!parts.assign(path)) return std::unexpected(storage_error::invalid_path);
        detail::disk::descriptor dir(platform::open(parts.directory.data(), platform::read_only | platform::directory | platform::close_on_exec));
        if (dir.value < 0) return std::unexpected(storage_error::io);
        auto flags = platform::read_write | platform::close_on_exec | platform::no_follow | platform::nonblocking;
        if (create) flags |= platform::create | platform::exclusive;
        detail::disk::descriptor file(platform::openat(dir.value, parts.filename.data(), flags, 0600));
        if (file.value < 0) return std::unexpected(storage_error::io);
        platform::file_status metadata{};
        if (platform::fstat(file.value, &metadata) != 0) return std::unexpected(storage_error::io);
        if (!platform::is_regular_file(metadata.st_mode)) return std::unexpected(storage_error::invalid_format);
        if (platform::flock(file.value, platform::lock_exclusive | platform::lock_nonblocking) != 0)
            return std::unexpected(platform::error_number() == platform::would_block ? storage_error::locked : storage_error::io);
        // An opener may have acquired the old inode after a compactor replaced it.
        // Never recover or write that unlinked generation.
        if (!named_inode(file.value, dir.value, parts.filename.data())) return std::unexpected(storage_error::io);
        std::uint64_t sequence{};
        if (create) {
            detail::disk::stream out{file.value, true, io_};
            preallocated_ = options_.preallocate_bytes != 0;
            auto version = preallocated_ ? 3ull : 1ull;
            out.number(magic); out.number(version); out.number(fingerprint);
            out.number(detail::disk::word_hash({magic, version, fingerprint})); out.flush();
            logical_end_ = physical_end_ = 32;
            if (!out.good || !reserve(file.value, logical_end_ + 1, physical_end_) || !detail::disk::sync(file.value, io_) || !detail::disk::sync(dir.value, io_, true))
                return std::unexpected(storage_error::durability_uncertain);
            reset(working());
        } else {
            if (auto result = recover(file.value, metadata.st_size, sequence); !result) return result;
            // Also settles a previous create whose directory sync had an uncertain outcome.
            if (!detail::disk::sync(dir.value, io_, true)) return std::unexpected(storage_error::durability_uncertain);
        }
        active_ = 1 - active_;
        clone(current(), working());
        for (const auto i : std::views::iota(std::size_t{0}, durable_sequence_high_.size()))
            durable_sequence_high_[i] = database_sequences(current()).states[i].high;
        used_ = 0; transaction_ = false; poisoned_ = false; pending_sequence_ = false; sequence_ = sequence;
        fd_.reset(file.release());
        directory_fd_.reset(dir.release()); filename_ = parts.filename;
        return {};
    }
    storage_status append_frame(std::span<unsigned char const> payload, bool synchronize = true) {
        if (sequence_ == std::numeric_limits<std::uint64_t>::max()) return std::unexpected(storage_error::log_capacity);
        const auto frame_bytes = (static_cast<std::uint64_t>(payload.size()) + 48) * (preallocated_ ? 2 : 1);
        if (frame_bytes >= static_cast<std::uint64_t>(std::numeric_limits<platform::file_offset>::max() - logical_end_))
            return std::unexpected(storage_error::log_capacity);
        if (!reserve(fd_.value, logical_end_ + static_cast<platform::file_offset>(frame_bytes) + 1, physical_end_)) {
            poisoned_ = true; transaction_ = false;
            return std::unexpected(storage_error::durability_uncertain);
        }
        detail::disk::stream raw{fd_.value, true, io_, logical_end_};
        auto write_frame = [&](auto& out) {
            const auto id = sequence_ + 1;
            auto hash = detail::disk::word_hash({frame_magic, id, payload.size()});
            out.number(frame_magic); out.number(id); out.number(payload.size()); out.number(hash);
            for (const auto byte : payload) { out.byte(byte); detail::disk::hash_byte(hash, byte); }
            out.number(hash); out.number(commit_magic);
        };
        if (preallocated_) { detail::disk::nonzero_stream encoded{raw, true}; write_frame(encoded); }
        else write_frame(raw);
        // Any append/sync failure is ambiguous. Never append again until close/open recovery.
        bool written;
        if (synchronize) written = raw.flush_and_sync();
        else { raw.flush(); written = raw.good; }
        if (!written) {
            poisoned_ = true; transaction_ = false;
            return std::unexpected(storage_error::durability_uncertain);
        }
        logical_end_ += static_cast<platform::file_offset>(frame_bytes);
        if (!preallocated_) physical_end_ = logical_end_;
        ++sequence_;
        pending_sequence_ = !synchronize;
        return {};
    }
    // Settle sequence-only statements and rollbacks before returning to callers.
    storage_status settle_sequences() {
        if (!pending_sequence_) return {};
        if (!detail::disk::sync(fd_.value, io_)) {
            poisoned_ = true; transaction_ = false;
            return std::unexpected(storage_error::durability_uncertain);
        }
        pending_sequence_ = false;
        return {};
    }

public:
    using schema_type = Schema;
    static_assert(detail::sequence_bank<Schema>::definitions.empty() || TransactionBytes>=18, "ctdb: sequences require at least 18 WAL edit bytes");
    template<sql::fixed_string Table, sql::fixed_string Column> using sequence_type = typename memory_database::template sequence_type<Table,Column>;
    template<sql::fixed_string Table, sql::fixed_string Column>
    [[nodiscard]] std::expected<sequence_type<Table,Column>,error> nextval() {
        return allocate_sequence<Table,Column>(false);
    }
private:
    friend class detail::transaction_engine;
    // SQL-generated values remain private until statement completion. Keep the
    // independent reservation frame, but let its row commit supply the barrier.
    template<sql::fixed_string Table, sql::fixed_string Column>
    [[nodiscard]] auto nextval_for_row() {
        if (!transaction_) return std::expected<sequence_type<Table,Column>,error>(std::unexpected(error::transaction_required));
        return allocate_sequence<Table,Column>(true);
    }
    template<sql::fixed_string Table, sql::fixed_string Column>
    [[nodiscard]] std::expected<sequence_type<Table,Column>,error> allocate_sequence(bool defer) {
        if (poisoned_) return std::unexpected(error::recovery_required);
        if (fd_.value<0) return std::unexpected(error::transaction_required);
        if (!defer) if (auto settled = settle_sequences(); !settled) return std::unexpected(error::recovery_required);
        constexpr auto i=detail::sequence_bank<Schema>::template index<Table,Column>();
        auto& state=database_sequences(current()).states[i];
        constexpr auto definition=detail::sequence_bank<Schema>::definitions[i];
        if (state.exhausted) return std::unexpected(error::sequence_exhausted);
        if (!state.called || state.next>state.high) {
            const auto high=state.reservation(definition);
            if (!state.called || high>durable_sequence_high_[i]) {
                // PostgreSQL-style WAL lookahead is independent of SQL CACHE.
                // Only generated rows need it: an aborted/skipped row has no
                // commit barrier with which to share a new reservation.
                constexpr std::uint64_t lookahead=32;
                const auto ahead=defer ? std::max(definition.options.cache,lookahead) : definition.options.cache;
                const auto count=std::min(ahead-1,(definition.maximum-state.next)/definition.options.increment);
                const auto durable_high=state.next+count*definition.options.increment;
                std::array<unsigned char,17> bytes{};
                detail::disk::byte_writer output{bytes};
                output.byte(static_cast<unsigned char>(operation::reserve_sequence)); output.number(i); output.number(durable_high);
                if (!append_frame(bytes, !defer)) { poisoned_=true; return std::unexpected(error::recovery_required); }
                durable_sequence_high_[i]=durable_high;
            }
            state.high=high; state.called=true;
        }
        const auto value=state.consume(definition);
        database_sequences(working()).states[i]=state;
        return static_cast<sequence_type<Table,Column>>(value);
    }
public:
    template<sql::fixed_string Table, sql::fixed_string Column>
    [[nodiscard]] status setval(sequence_type<Table,Column> value, bool called=true) {
        if (poisoned_) return std::unexpected(error::recovery_required);
        if (fd_.value<0) return std::unexpected(error::transaction_required);
        constexpr auto i=detail::sequence_bank<Schema>::template index<Table,Column>();
        detail::sequence_state state;
        if (!state.restore(detail::sequence_bank<Schema>::definitions[i],static_cast<std::uint64_t>(value),called)) return std::unexpected(error::sequence_exhausted);
        std::array<unsigned char,18> bytes{};
        detail::disk::byte_writer output{bytes};
        output.byte(static_cast<unsigned char>(operation::set_sequence)); output.number(i); output.number(static_cast<std::uint64_t>(value)); output.byte(called);
        if (!append_frame(bytes)) { poisoned_=true; return std::unexpected(error::recovery_required); }
        database_sequences(current()).states[i]=database_sequences(working()).states[i]=state;
        durable_sequence_high_[i]=state.high;
        return {};
    }
    template<sql::fixed_string Table, sql::fixed_string Column>
    [[nodiscard]] auto sequence_position() const noexcept { return current().template sequence_position<Table,Column>(); }
    transactional_database() = default;
    // The caller-owned transport must outlive this database.
    explicit transactional_database(wal_options options) : options_(options) {}
    explicit transactional_database(storage_io& io, wal_options options = {}) : io_(&io), options_(options) {}
    // Descriptor members release resources; unsaved edits never enter the log.
    transactional_database(transactional_database const&) = delete;
    transactional_database& operator=(transactional_database const&) = delete;
    [[nodiscard]] storage_status create(std::string_view path) { return connect(path, true); }
    [[nodiscard]] storage_status open(std::string_view path) { return connect(path, false); }
    [[nodiscard]] storage_status close() {
        if (readers()) return std::unexpected(storage_error::readers_active);
        fd_.reset();
        directory_fd_.reset();
        transaction_ = false; used_ = 0;
        return {};
    }
    bool is_open() const noexcept { return fd_.value >= 0; }
    bool in_transaction() const noexcept { return transaction_; }
    bool needs_recovery() const noexcept { return poisoned_; }
    std::uint64_t committed_sequence() const noexcept { return sequence_; }
    std::size_t transaction_bytes() const noexcept { return used_; }
    // Valid physical WAL bytes versus the file's initialized reservation.
    std::uint64_t wal_bytes() const noexcept { return logical_end_; }
    std::uint64_t wal_file_bytes() const noexcept { return physical_end_; }
    bool preallocated_wal() const noexcept { return preallocated_; }
    // Read-your-writes. committed_view() explicitly reads the last published commit.
    auto view() const & { return (transaction_ ? working() : current()).view(); }
    auto view() const && = delete;
    auto committed_view() const & { return current().view(); }
    auto committed_view() const && = delete;
    template<sql::fixed_string Name> auto const& get_table() const & {
        return (transaction_ ? working() : current()).template get_table<Name>();
    }
    template<sql::fixed_string Name> auto const& get_table() const && = delete;
    [[nodiscard]] storage_status begin() {
        if (poisoned_) return std::unexpected(storage_error::recovery_required);
        if (fd_.value < 0) return std::unexpected(storage_error::not_open);
        if (transaction_) return std::unexpected(storage_error::transaction_active);
        if (readers()) return std::unexpected(storage_error::readers_active);
        transaction_ = true; used_ = 0;
        return {};
    }
    [[nodiscard]] storage_status rollback() {
        if (poisoned_) return std::unexpected(storage_error::recovery_required);
        if (!transaction_) return std::unexpected(storage_error::no_transaction);
        if (readers()) return std::unexpected(storage_error::readers_active);
        if (auto settled = settle_sequences(); !settled) return settled;
        // Accepted row edits alone diverge the replicas. Sequence operations
        // mirror both copies independently and still need the settlement above.
        if (used_ != 0) clone(current(), working());
        used_ = 0; transaction_ = false;
        return {};
    }
    template<sql::fixed_string Name> [[nodiscard]] status insert(typename memory_database::template row_type<Name> const& row) {
        using Row=typename memory_database::template row_type<Name>;
        if constexpr(detail::keyed<Row>)return edit<Name, operation::insert>(row.[:detail::key_member<Row>():], &row);
        else return edit<Name, operation::insert>(0,&row);
    }
    template<sql::fixed_string Name> [[nodiscard]] status replace(typename memory_database::template key_type<Name> key,
                                                     typename memory_database::template row_type<Name> const& row) requires(detail::keyed<typename memory_database::template row_type<Name>>) {
        return edit<Name, operation::replace>(key, &row);
    }
    template<sql::fixed_string Name> [[nodiscard]] status erase(typename memory_database::template key_type<Name> key) requires(detail::keyed<typename memory_database::template row_type<Name>>) {
        return edit<Name, operation::erase>(key, nullptr);
    }
    // Replace all history with a streamed committed baseline, independent of edit capacity.
    [[nodiscard]] storage_status compact() {
        if (poisoned_) return std::unexpected(storage_error::recovery_required);
        if (fd_.value < 0) return std::unexpected(storage_error::not_open);
        if (transaction_) return std::unexpected(storage_error::transaction_active);
        if (readers()) return std::unexpected(storage_error::readers_active);
        if (!named_inode(fd_.value, directory_fd_.value, filename_.data())) return std::unexpected(storage_error::io);
        std::array<char, 80> temporary{};
        auto const replacement=detail::disk::create_temporary<".ctdb-wal-",platform::read_write>(directory_fd_.value,temporary);
        if (replacement < 0) return std::unexpected(storage_error::io);
        detail::disk::descriptor file(replacement);
        storage_status result;
        // Hold locks on both generations across publication. Keep the new lock afterward.
        if (platform::flock(file.value, platform::lock_exclusive | platform::lock_nonblocking) != 0) result = std::unexpected(storage_error::io);
        platform::file_offset next_end = -1, next_physical = -1;
        if (result) result = write_base(file.value, next_end);
        if (result) {
            next_physical = next_end;
            if (next_end < 0 || !reserve(file.value, next_end + 1, next_physical)) result = std::unexpected(storage_error::io);
        }
        if (result && !detail::disk::sync(file.value, io_)) result = std::unexpected(storage_error::io);
        if (result && platform::renameat(directory_fd_.value, temporary.data(), directory_fd_.value, filename_.data()) != 0)
            result = std::unexpected(storage_error::io);
        if (!result) { platform::unlinkat(directory_fd_.value, temporary.data(), 0); return result; }
        // The replacement is now visible. Continue only after the rename is durable.
        bool durable = detail::disk::sync(directory_fd_.value, io_, true);
        fd_.reset(file.release());
        logical_end_ = next_end; physical_end_ = next_physical;
        if (!durable) {
            poisoned_ = true;
            return std::unexpected(storage_error::durability_uncertain);
        }
        return {};
    }
    // Called at a group boundary, after staging edits and before its barrier.
    // Through the group transport sync is deferred into that same barrier.
    [[nodiscard]] storage_status prepare_next_group() {
        if (poisoned_) return std::unexpected(storage_error::recovery_required);
        if (fd_.value < 0) return std::unexpected(storage_error::not_open);
        if (transaction_) return std::unexpected(storage_error::transaction_active);
        if (readers()) return std::unexpected(storage_error::readers_active);
        if (!preallocated_ || !options_.preallocate_ahead_bytes) return {};
        auto available = static_cast<std::uint64_t>(std::numeric_limits<platform::file_offset>::max() - logical_end_);
        if (options_.preallocate_ahead_bytes >= available) return std::unexpected(storage_error::log_capacity);
        auto needed = logical_end_ + static_cast<platform::file_offset>(options_.preallocate_ahead_bytes) + 1;
        if (needed <= physical_end_) return {};
        if (!reserve(fd_.value, needed, physical_end_) || !detail::disk::sync(fd_.value, io_)) {
            poisoned_ = true;
            return std::unexpected(storage_error::durability_uncertain);
        }
        return {};
    }
    [[nodiscard]] storage_status commit() {
        if (poisoned_) return std::unexpected(storage_error::recovery_required);
        if (!transaction_) return std::unexpected(storage_error::no_transaction);
        if (readers()) return std::unexpected(storage_error::readers_active);
        if (used_ == 0) {
            if (auto settled = settle_sequences(); !settled) return settled;
            transaction_ = false; return {};
        }
        if (auto result=append_frame(std::span(edits_).first(used_)); !result) {
            if (!poisoned_) if (auto settled = settle_sequences(); !settled) return settled;
            return result;
        }
        // Both copies were identical at begin. Replay the same validated edits into the mirror.
        if (!apply(current(), used_)) {
            poisoned_ = true; transaction_ = false;
            return std::unexpected(storage_error::durability_uncertain);
        }
        active_ = 1 - active_; used_ = 0; transaction_ = false;
        return {};
    }
};
} // namespace ctdb
