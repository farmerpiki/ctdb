#pragma once
#include <ctdb/database.hpp>
#include <ctdb/decimal.hpp>
#include <ctdb/storage_io.hpp>
#include <bit>
#include <algorithm>
#include <limits>
#include <atomic>
#include <initializer_list>
#include <utility>
#include <memory>
#include <ranges>
#include <charconv>

namespace ctdb {
enum class storage_error {
    io, invalid_path, invalid_format, schema_mismatch, corrupt_data,
    capacity, constraint_violation, readers_active, durability_uncertain,
    not_open, already_open, transaction_active, no_transaction, locked, log_capacity, recovery_required
};
using storage_status = std::expected<void, storage_error>;
namespace detail::disk {
// Fixed capacity covers both uint64 decimal values, separators and the suffix.
template<std::size_t N>
constexpr void temporary_name(std::array<char,80>& out,char const (&prefix)[N],std::uint64_t pid,std::uint64_t sequence) {
    constexpr auto digits=std::numeric_limits<std::uint64_t>::digits10+1;
    static_assert(N-1+2*digits+1+4+1<=80);
    auto cursor=std::copy_n(prefix,N-1,out.data());
    cursor=std::to_chars(cursor,cursor+digits,pid).ptr;
    *cursor++='-';
    cursor=std::to_chars(cursor,cursor+digits,sequence).ptr;
    cursor=std::ranges::copy(std::string_view(".tmp"),cursor).out;
    *cursor='\0';
}
template<sql::fixed_string Prefix,int Access>int create_temporary(int directory,std::array<char,80>& name) {
    static std::atomic<std::uint64_t> generation{};
    for(unsigned attempt=0;attempt<128;++attempt) {
        temporary_name(name,Prefix.data,static_cast<std::uint64_t>(platform::getpid()),generation.fetch_add(1,std::memory_order_relaxed)+1);
        auto const fd=platform::openat(directory,name.data(),Access | platform::create | platform::exclusive | platform::close_on_exec,0600);
        if(fd>=0 || platform::error_number()!=platform::already_exists)return fd;
    }
    return -1;
}
inline constexpr std::uint64_t basis = 14695981039346656037ull;
constexpr void hash_byte(std::uint64_t& hash, unsigned char byte) {
    hash = (hash ^ byte) * 1099511628211ull;
}
// One little-endian word codec serves buffered I/O, bounded cursors and
// hashing. Reject invalid widths before any byte transfer or shift.
constexpr std::uint64_t transfer_word(std::uint64_t value,unsigned width,bool& good,auto&& transfer) {
    if(!good || width>sizeof(value)){good=false;return 0;}
    std::uint64_t result{};
    for(unsigned i=0;i<width && good;++i)
        result|=std::uint64_t(transfer(static_cast<unsigned char>(value>>(8*i))))<<(8*i);
    return result;
}
constexpr void hash_word(std::uint64_t& hash,std::uint64_t value) {
    bool good=true;
    (void)transfer_word(value,sizeof(value),good,[&](unsigned char byte){hash_byte(hash,byte);return byte;});
}
struct descriptor {
    int value = -1;
    explicit descriptor(int fd = -1) noexcept : value(fd) {}
    ~descriptor() { reset(); }
    descriptor(descriptor const&) = delete;
    descriptor& operator=(descriptor const&) = delete;
    [[nodiscard]] int release() noexcept {return std::exchange(value,-1);}
    void reset(int fd = -1) noexcept {
        if (fd == value) return;
        if (auto const old = std::exchange(value,fd); old >= 0) platform::close(old);
    }
};
// Fixed buffering keeps serialization independent of stdio/heap allocation.
struct stream {
    int fd;
    bool writing;
    storage_io* io = nullptr;
    platform::file_offset offset = 0; // Absolute start; descriptor position is never consulted.
    bool good = true;
    bool io_error = false;
    std::array<unsigned char, 16384> buffer{};
    std::size_t position{}, end{};
    std::uint64_t hash = basis;
    std::uint64_t transferred{};
    void flush() {
        std::size_t sent = 0;
        while (good && sent < position) {
            auto n = io ? io->write_at(fd, buffer.data() + sent, position - sent, offset + static_cast<platform::file_offset>(transferred - position + sent))
                        : platform::pwrite(fd, buffer.data() + sent, position - sent, offset + static_cast<platform::file_offset>(transferred - position + sent));
            if (n < 0 && platform::error_number() == platform::interrupted) continue;
            if (n <= 0) { good = false; io_error = true; break; }
            sent += static_cast<std::size_t>(n);
        }
        position = 0;
    }
    bool flush_and_sync() {
        if (!good) return false;
        if (io) {
            if (io->write_sync(fd, buffer.data(), position, offset + static_cast<platform::file_offset>(transferred - position)) < 0) good = false;
            position = 0;
        } else {
            flush();
            int result = -1;
            if (good) do { result = platform::fsync(fd); } while (result < 0 && platform::error_number() == platform::interrupted);
            if (result < 0) good = false;
        }
        if (!good) io_error = true;
        return good;
    }
    bool refill() {
        if (!good) return false;
        if (position != end) return true;
        platform::io_result n;
        do { n = platform::pread(fd, buffer.data(), buffer.size(), offset + static_cast<platform::file_offset>(transferred)); } while (n < 0 && platform::error_number() == platform::interrupted);
        if (n <= 0) { good = false; io_error = n < 0; return false; }
        position = 0; end = static_cast<std::size_t>(n);
        return true;
    }
    unsigned char byte(unsigned char value = 0, bool checksum = true) {
        if (!good) return 0;
        if (writing) {
            if (position == buffer.size()) flush();
            if (!good) return 0;
            buffer[position++] = value;
        } else {
            if (!refill()) return 0;
            value = buffer[position++];
        }
        ++transferred;
        if (checksum) hash_byte(hash, value);
        return value;
    }
    std::uint64_t number(std::uint64_t value = 0, unsigned bytes = 8, bool checksum = true) {
        return transfer_word(value,bytes,good,[&](unsigned char part){return byte(part,checksum);});
    }
    // Validate preallocated space a buffer at a time. Padding is not hashed;
    // the reduction lets the compiler vectorize the all-zero check.
    bool consume_zeroes(std::uint64_t count) {
        while (good && count) {
            if (!refill()) return false;
            auto size = static_cast<std::size_t>(std::min<std::uint64_t>(count, end - position));
            unsigned char combined{};
            for (std::size_t i = 0; i < size; ++i) combined |= buffer[position + i];
            if (combined) return false;
            count -= size; position += size; transferred += size;
        }
        return count == 0;
    }
    bool at_end() {
        if (position != end) return false;
        unsigned char extra;
        platform::io_result n;
        do { n = platform::pread(fd, &extra, 1, offset + static_cast<platform::file_offset>(transferred)); } while (n < 0 && platform::error_number() == platform::interrupted);
        if (n < 0) io_error = true;
        return n == 0;
    }
};
template<class T> consteval unsigned type_code() {
    if constexpr (ctdb::detail::nullable_type(^^T)) return 64 + type_code<ctdb::detail::scalar_t<T>>();
    else if constexpr (std::same_as<T, std::string_view>) return 1;
    else if constexpr (std::same_as<T, character_view>) return 3;
    else if constexpr (std::same_as<T, varchar_view>) return 4;
    else if constexpr (std::same_as<T, name_view>) return 43;
    else if constexpr (std::same_as<T, bool>) return 2;
    else if constexpr (std::same_as<T, bytea_view>) return 5;
    else if constexpr (ctdb::detail::packed_bits<T>) return T::varying?41:15;
    else if constexpr (ctdb::detail::fixed_scalar<T>) return T::storage_code;
    else if constexpr (std::same_as<T, time_value>) return 6;
    else if constexpr (std::same_as<T, date_value>) return 7;
    else if constexpr (std::same_as<T, timestamp_value>) return 8;
    else if constexpr (std::same_as<T, zoned_timestamp_value>) return 45;
    else if constexpr (std::same_as<T, floating_value>) return 9;
    else if constexpr (std::same_as<T, decimal_value>) return 10;
    else if constexpr (std::same_as<T, real_value>) return 11;
    else {
        static_assert(std::is_integral_v<T> && sizeof(T) <= 8,
            "ctdb persistence: supported fields are <=64-bit integers, bool and bounded text");
        return (std::is_signed_v<T> ? 16 : 32) + sizeof(T);
    }
}
template<class Schema> consteval std::uint64_t schema_id() {
    std::uint64_t hash = basis;
    auto number = [&](std::uint64_t n) { hash_word(hash,n); };
    auto text = [&](std::string_view s) { number(s.size()); for (auto c : s) hash_byte(hash, c); };
    number(Schema::size);
    template for (constexpr auto index : std::views::iota(std::size_t{0}, Schema::size)) {
        text(Schema::names[index]);
        if constexpr(Schema::template has_checks<index>) {
            using Definition=typename Schema::template relation_type<index>;
            text("checks");number(Definition::definition.check_count);
            for(auto const& check:std::span(Definition::definition.checks).first(Definition::definition.check_count)) {
                text(check.identifier.view());text(Definition::sql_text.substr(check.begin,check.size));number(check.enforced);
            }
        }
        using Row = typename ctdb::detail::database_row<Schema, index>::type;
        number(ctdb::detail::members<Row>().size());
        template for (constexpr auto field : std::define_static_array(ctdb::detail::members<Row>())) {
            using T = [:std::meta::type_of(field):];
            text(ctdb::sql::column_name_of(field)); number(type_code<T>());
            number(!std::meta::annotations_of_with_type(field, ^^primary_key).empty());
            template for(constexpr auto annotation:std::define_static_array(std::meta::annotations_of_with_type(field,^^unique_key))) {
                constexpr auto key=std::meta::extract<unique_key>(annotation);
                text("unique");number(key.group);number(key.nulls_not_distinct);
            }
            if constexpr(ctdb::detail::bit_type(ctdb::detail::scalar_type(^^T)))number(ctdb::detail::bit_capacity(ctdb::detail::scalar_type(^^T)));
            template for(constexpr auto annotation:std::define_static_array(std::meta::annotations_of_with_type(field,^^bit_limit))) {
                constexpr auto limit=std::meta::extract<bit_limit>(annotation);text("bit-limit");number(limit.width);number(limit.varying);
            }
            if constexpr (ctdb::detail::borrowed_payload_type(^^T)) number(ctdb::detail::text_capacity(field));
            if constexpr (ctdb::detail::normalized_text_type(^^T)) number(ctdb::detail::character_width(field));
            if constexpr ((ctdb::detail::scalar_type(^^T)==^^ctdb::time_value) || (ctdb::detail::scalar_type(^^T)==^^ctdb::timestamp_value)) number(ctdb::detail::time_precision_of(field));
            constexpr auto identity=ctdb::detail::identity_of(field);
            if constexpr (identity.mode!=sql::detail::identity_mode::none) {
                text("identity"); number(static_cast<std::uint64_t>(identity.mode));
                number(identity.start); number(identity.increment); number(identity.cache);
            }
            constexpr auto literal=sql::detail::default_of(field);
            if constexpr (literal.kind != sql::detail::default_kind::none) {
                text("default"); number(static_cast<std::uint64_t>(literal.kind));
                number(static_cast<std::uint64_t>(literal.integer)); text(literal.text());
            }
            auto refs = std::meta::annotations_of_with_type(field, ^^sql::references);
            number(refs.size());
            for (auto a : refs) { auto r = std::meta::extract<sql::references>(a); text(r.table.view()); text(r.column.view()); number(r.group); number(r.match_full); }
        }
    }
    return hash;
}
template<class T, class Output> void write_value(Output& output, T const& value) {
    if constexpr (ctdb::detail::nullable_type(^^T)) {
        output.byte(value.has_value());
        if (value) write_value(output,*value);
    } else if constexpr (ctdb::detail::borrowed_payload_type(^^T)) {
        auto const raw=ctdb::detail::raw_text(value);
        output.number(raw.size());
        for (unsigned char c:raw) output.byte(c);
    } else if constexpr (ctdb::detail::packed_bits<T>) {
        output.number(value.size(),4);
        for(auto byte:std::span(value.bytes).first((value.size()+7)/8))output.byte(byte);
    } else if constexpr (ctdb::detail::fixed_scalar<T>) output.number(value.storage_bits(),T::storage_bytes);
    else if constexpr (std::same_as<T,time_value>) output.number(static_cast<std::uint64_t>(value.microseconds),8);
    else if constexpr (std::same_as<T,date_value>) output.number(std::bit_cast<std::uint32_t>(value.days),4);
    else if constexpr (std::same_as<T,zoned_timestamp_value>) output.number(std::bit_cast<std::uint64_t>(value.utc.microseconds),8);
    else if constexpr (std::same_as<T,timestamp_value>) output.number(std::bit_cast<std::uint64_t>(value.microseconds),8);
    else if constexpr (std::same_as<T,floating_value>) output.number(std::bit_cast<std::uint64_t>(value.value),8);
    else if constexpr (std::same_as<T,real_value>) output.number(std::bit_cast<std::uint32_t>(value.value),4);
    else if constexpr (std::same_as<T,decimal_value>) {
        std::array<char,decimal_value::text_capacity> bytes{};
        auto const converted=value.to_chars(bytes.data(),bytes.data()+bytes.size());
        output.number(converted.ptr-bytes.data());
        for(unsigned char byte:std::string_view(bytes.data(),converted.ptr))output.byte(byte);
    }
    else output.number(static_cast<std::uint64_t>(value),sizeof(T));
}
// The caller must validate logical inputs before serialization. Stream CHAR
// normalization directly so excess spaces never need an oversized staging row.
template<class Row, class Output> void write_row(Output& output, Row const& row) {
    template for (constexpr auto field : std::define_static_array(ctdb::detail::members<Row>())) {
        auto const& value=row.[:field:];
        if constexpr(ctdb::detail::normalized_text_type(std::meta::type_of(field))) {
            if constexpr(ctdb::detail::nullable_type(std::meta::type_of(field)))output.byte(value.has_value());
            if(ctdb::detail::present(value)) {
                auto const normalized=*ctdb::detail::normalize_column_text<field>(ctdb::detail::raw_text(ctdb::detail::unbox(value)));
                output.number(normalized.prefix.size()+normalized.padding);
                for(unsigned char byte:normalized.prefix)output.byte(byte);
                for(std::size_t i=0;i<normalized.padding;++i)output.byte(' ');
            }
        } else if constexpr(ctdb::detail::temporal_member(field)) {
            if constexpr(ctdb::detail::nullable_type(std::meta::type_of(field)))output.byte(value.has_value());
            if(ctdb::detail::present(value))write_value(output,ctdb::detail::normalize_temporal_value<field>(ctdb::detail::unbox(value)));
        } else write_value(output,value);
    }
}
template<class T, class Input, class Stored> bool read_value(Input& input, Stored& destination) {
    if constexpr (ctdb::detail::nullable_type(^^T)) {
        auto const tag=input.byte();
        if (!input.good || tag>1) return false;
        if (!tag) { destination.reset(); return true; }
        return read_value<ctdb::detail::scalar_t<T>>(input,destination.emplace());
    } else if constexpr (ctdb::detail::borrowed_payload_type(^^T)) {
        auto const size=input.number();
        if (!input.good || size>destination.bytes.size()) return false;
        for (std::size_t i=0;i<size;++i) destination.bytes[i]=static_cast<char>(input.byte());
        destination.size=size;
    } else if constexpr (ctdb::detail::packed_bits<T>) {
        auto const count=input.number(0,4);
        if(!input.good || count>T::capacity)return false;
        destination={};destination.length=static_cast<typename T::size_type>(count);
        for(auto& byte:std::span(destination.bytes).first((count+7)/8))byte=static_cast<unsigned char>(input.byte());
        if(!destination.canonical())return false;
    } else if constexpr (std::same_as<T,decimal_value>) {
        auto const size=input.number();
        if(!input.good || size>decimal_value::text_capacity)return false;
        std::array<char,decimal_value::text_capacity> bytes{};
        for(std::size_t i=0;i<size;++i)bytes[i]=static_cast<char>(input.byte());
        if(!input.good)return false;
        auto parsed=decimal_value::parse(std::string_view(bytes.data(),size));
        if(!parsed)return false;
        destination=*parsed;
    } else {
        auto const value=input.number(0,[] {if constexpr(ctdb::detail::fixed_scalar<T>)return T::storage_bytes;else return sizeof(T);}());
        if constexpr (ctdb::detail::fixed_scalar<T>) {
            destination=T::from_storage(value);
        } else if constexpr (std::same_as<T,date_value>) {
            destination.days=std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(value));
        } else if constexpr (std::same_as<T,zoned_timestamp_value>) {
            destination.utc.microseconds=std::bit_cast<std::int64_t>(value);
            if(!valid_timestamp(destination))return false;
        } else if constexpr (std::same_as<T,timestamp_value>) {
            destination.microseconds=std::bit_cast<std::int64_t>(value);
            if(!valid_timestamp(destination))return false;
        } else if constexpr (std::same_as<T,floating_value>) {
            destination.value=std::bit_cast<double>(value);
        } else if constexpr (std::same_as<T,real_value>) {
            destination.value=std::bit_cast<float>(static_cast<std::uint32_t>(value));
        } else if constexpr (std::same_as<T,time_value>) {
            if(value>86'400'000'000ULL)return false;
            destination.microseconds=static_cast<std::int64_t>(value);
        } else if constexpr (std::same_as<T,bool>) {
            if (value>1) return false;
            destination=value!=0;
        } else destination=std::bit_cast<T>(static_cast<std::make_unsigned_t<T>>(value));
    }
    return input.good;
}
template<class Row, class Input> bool read_row(Input& input, typename ctdb::detail::layout<Row>::type& storage, Row& row) {
    using codec=ctdb::detail::row_codec<Row>;
    template for (constexpr auto field : codec::fields) {
        using T=[:std::meta::type_of(field.source):];
        if (!read_value<T>(input,storage.[:field.stored:])) return false;
    }
    if (!input.good) return false;
    row=codec::view(storage);
    // WAL edits hold logical inputs; CHAR padding is applied when they are
    // inserted during replay. Validate without requiring canonical stored bytes.
    return bool(codec::validate(row));
}

// Validate all fragments before writing. Fragments must not overlap each
// other's destination ranges; a single fragment may overlap its destination.
[[nodiscard]] constexpr bool c_string(std::span<char> output,std::initializer_list<std::string_view> parts) {
    if(output.empty())return false;
    std::size_t size{};
    for(auto part:parts) {
        if(part.find('\0')!=part.npos || part.size()>output.size()-1-size)return false;
        size+=part.size();
    }
    auto cursor=output.data();
    for(auto part:parts) {
        if(!part.empty())std::char_traits<char>::move(cursor,part.data(),part.size());
        cursor+=part.size();
    }
    *cursor='\0';return true;
}
struct path_parts {
    std::array<char, 4096> directory{}, filename{};
    bool assign(std::string_view path) {
        if (path.empty() || path.size() >= directory.size() || path.find('\0') != path.npos) return false;
        auto slash = path.rfind('/');
        auto dir = slash == path.npos ? std::string_view(".") : slash == 0 ? path.substr(0, 1) : path.substr(0, slash);
        auto file = slash == path.npos ? path : path.substr(slash + 1);
        if (file.empty() || file == "." || file == "..") return false;
        return c_string(directory,{dir}) && c_string(filename,{file});
    }
};
} // namespace detail::disk

// Explicit durable checkpoints. Two preallocated databases provide failure-atomic restore.
// Linux/POSIX local filesystems; single-threaded, externally serialized writers.
template<class Schema, std::size_t... Capacities> class persistent_database : private detail::database_engine {
    using memory_database = database<Schema, Capacities...>;
    std::array<memory_database, 2> databases_{};
    unsigned active_{};
    decltype(auto) current(this auto& self) noexcept { return (self.databases_[self.active_]); }
    bool has_readers() const { return database_readers(databases_[0]) || database_readers(databases_[1]); }
    static constexpr auto fingerprint = detail::disk::schema_id<Schema>();
    static constexpr std::uint64_t magic = 0x3150414e53445443ull; // CTDSNAP1
    storage_status write_snapshot(int fd) const {
        detail::disk::stream out{fd, true};
        out.number(magic); out.number(1); out.number(fingerprint); out.number(Schema::size);
        std::apply([&](auto const&... tables) {
            ([&] { out.number(tables.size()); tables.for_each([&](auto row) { detail::disk::write_row(out, row); }); }(), ...);
        }, database_tables(current()));
        database_sequences(current()).write(out);
        out.number(out.hash, 8, false); out.flush();
        if (!out.good) return std::unexpected(storage_error::io);
        return {};
    }
    storage_status read_snapshot(int fd, memory_database& staging) {
        detail::disk::stream in{fd, false};
        auto file_magic = in.number(), version = in.number(), schema = in.number(), tables = in.number();
        if (!in.good) return std::unexpected(in.io_error ? storage_error::io : storage_error::corrupt_data);
        if (file_magic != magic || version != 1) return std::unexpected(storage_error::invalid_format);
        if (schema != fingerprint || tables != Schema::size) return std::unexpected(storage_error::schema_mismatch);
        storage_status result;
        std::apply([&](auto&... table) {
            ([&] {
                if (!result) return;
                auto count = in.number();
                if (!in.good) { result = std::unexpected(storage_error::corrupt_data); return; }
                using Table = std::remove_reference_t<decltype(table)>;
                if (count > Table::capacity) { result = std::unexpected(storage_error::capacity); return; }
                for (std::uint64_t i = 0; i < count; ++i) {
                    using Row = typename Table::row_type;
                    [[indeterminate]] typename ctdb::detail::layout<Row>::type storage;
                    Row row{};
                    if (!detail::disk::read_row<Row>(in, storage, row)) { result = std::unexpected(storage_error::corrupt_data); return; }
                    if (!table.insert(row)) { result = std::unexpected(storage_error::constraint_violation); return; }
                }
            }(), ...);
        }, database_tables(staging));
        if (in.io_error) return std::unexpected(storage_error::io);
        if (!result) return result;
        if (!database_sequences(staging).read(in)) return std::unexpected(in.io_error ? storage_error::io : storage_error::corrupt_data);
        auto checksum = in.hash;
        auto stored = in.number(0, 8, false);
        if (!in.good || stored != checksum || !in.at_end())
            return std::unexpected(in.io_error ? storage_error::io : storage_error::corrupt_data);
        // Validate references only after every relation is populated (forward/cyclic refs).
        template for (constexpr auto index : std::views::iota(std::size_t{0}, Schema::size)) {
            std::get<index>(database_tables(staging)).for_each_while([&](auto row) {
                if (!Schema::template validate_checks<index>(row) || !database_references<index>(staging,row)) result = std::unexpected(storage_error::constraint_violation);
                return bool(result);
            });
        }
        return result;
    }
public:
    template<sql::fixed_string Table, sql::fixed_string Column> [[nodiscard]] auto nextval() { return current().template nextval<Table,Column>(); }
    template<sql::fixed_string Table, sql::fixed_string Column> [[nodiscard]] status setval(typename memory_database::template sequence_type<Table,Column> value, bool called=true) { return current().template setval<Table,Column>(value,called); }
    template<sql::fixed_string Table, sql::fixed_string Column>
    [[nodiscard]] auto sequence_position() const noexcept { return current().template sequence_position<Table,Column>(); }
    persistent_database() = default;
    persistent_database(persistent_database const&) = delete;
    persistent_database& operator=(persistent_database const&) = delete;
    auto view() const & { return current().view(); }
    auto view() const && = delete;
    template<sql::fixed_string Name> auto const& get_table() const & { return current().template get_table<Name>(); }
    template<sql::fixed_string Name> auto const& get_table() const && = delete;
    template<sql::fixed_string Name> [[nodiscard]] status insert(typename memory_database::template row_type<Name> const& row) {
        return current().template insert<Name>(row);
    }
    template<sql::fixed_string Name> [[nodiscard]] status replace(typename memory_database::template key_type<Name> key,
                                                    typename memory_database::template row_type<Name> const& row) {
        return current().template replace<Name>(key, row);
    }
    template<sql::fixed_string Name> [[nodiscard]] status erase(typename memory_database::template key_type<Name> key) {
        return current().template erase<Name>(key);
    }
    [[nodiscard]] storage_status checkpoint(std::string_view path) const {
        if (has_readers()) return std::unexpected(storage_error::readers_active);
        detail::disk::path_parts parts;
        if (!parts.assign(path)) return std::unexpected(storage_error::invalid_path);
        detail::disk::descriptor dir(platform::open(parts.directory.data(), platform::read_only | platform::directory | platform::close_on_exec));
        if (dir.value < 0) return std::unexpected(storage_error::io);
        // Exclusive temporary creation; stale files are never truncated or reused.
        std::array<char, 80> temporary{};
        auto const fd=detail::disk::create_temporary<".ctdb-",platform::write_only>(dir.value,temporary);
        if (fd < 0) return std::unexpected(storage_error::io);
        detail::disk::descriptor file(fd);
        auto result = write_snapshot(fd);
        if (result && platform::fsync(fd) != 0) result = std::unexpected(storage_error::io);
        if (result && platform::renameat(dir.value, temporary.data(), dir.value, parts.filename.data()) != 0)
            result = std::unexpected(storage_error::io);
        if (!result) { platform::unlinkat(dir.value, temporary.data(), 0); return result; }
        if (platform::fsync(dir.value) != 0) return std::unexpected(storage_error::durability_uncertain);
        return {};
    }
    [[nodiscard]] storage_status restore(std::string_view path) {
        if (has_readers()) return std::unexpected(storage_error::readers_active);
        detail::disk::path_parts parts;
        if (!parts.assign(path)) return std::unexpected(storage_error::invalid_path);
        detail::disk::descriptor dir(platform::open(parts.directory.data(), platform::read_only | platform::directory | platform::close_on_exec));
        if (dir.value < 0) return std::unexpected(storage_error::io);
        detail::disk::descriptor file(platform::openat(dir.value, parts.filename.data(), platform::read_only | platform::close_on_exec | platform::no_follow | platform::nonblocking));
        if (file.value < 0) return std::unexpected(storage_error::io);
        platform::file_status metadata{};
        if (platform::fstat(file.value, &metadata) != 0) return std::unexpected(storage_error::io);
        if (!platform::is_regular_file(metadata.st_mode)) return std::unexpected(storage_error::invalid_format);
        auto& staging = databases_[1 - active_];
        std::destroy_at(&staging); std::construct_at(&staging);
        auto result = read_snapshot(file.value, staging);
        if (result) active_ = 1 - active_;
        return result;
    }
};
} // namespace ctdb
