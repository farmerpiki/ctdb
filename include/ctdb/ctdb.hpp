#pragma once

#include <ctdb/character.hpp>
#include <ctdb/bit_string.hpp>
#include <ctdb/fixed_scalar.hpp>
#include <ctdb/bytea.hpp>
#include <ctdb/time.hpp>
#include <ctdb/date.hpp>
#include <ctdb/timestamp.hpp>
#include <ctdb/detail/utf8.hpp>
#include <array>
#include <algorithm>
#include <ranges>
#include <concepts>
#include <cstddef>
#include <expected>
#include <functional>
#include <limits>
#include <numeric>
#include <meta>
#include <optional>
#include <string_view>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

namespace ctdb {
struct floating_value;
struct real_value;
class decimal_value;
struct primary_key {};
// Members sharing a group form one unique key; NULLs are distinct by default.
struct unique_key {std::size_t group;bool nulls_not_distinct=false;};
struct max_bytes { std::size_t value; };
struct time_precision {unsigned value;};
struct bit_limit {std::size_t width;bool varying;};
enum class error {
    capacity, duplicate_key, text_too_long, readers_active, not_found, key_change,
    workspace_exhausted, invalid_pagination, numeric_overflow,
    foreign_key_violation, referenced_row, transaction_required, transaction_capacity, recovery_required, overlapping_mutation, sequence_exhausted, cardinality_violation, invalid_pattern, invalid_text_encoding, not_null_violation, division_by_zero, substring_error, invalid_parameter, invalid_text_representation, invalid_datetime_format, datetime_overflow, check_violation, invalid_width_bucket_argument, invalid_power_argument, invalid_log_argument, invalid_regular_expression, invalid_escape_usage, bit_length_mismatch, invalid_bit_index, null_value_not_allowed, unsupported_value
};
using status = std::expected<void, error>;

namespace detail {
consteval bool nullable_type(std::meta::info type) {
    type=std::meta::dealias(type);
    return std::meta::has_template_arguments(type) && std::meta::template_of(type)==^^std::optional;
}
consteval auto scalar_type(std::meta::info type) {
    type=std::meta::dealias(type);
    return nullable_type(type) ? std::meta::dealias(std::meta::template_arguments_of(type)[0]) : type;
}
template<class T> using scalar_t=[:scalar_type(^^T):];
constexpr bool present(auto const& value) {
    if constexpr (nullable_type(^^std::remove_cvref_t<decltype(value)>)) return value.has_value();
    else return true;
}
constexpr decltype(auto) unbox(auto const& value) {
    if constexpr (nullable_type(^^std::remove_cvref_t<decltype(value)>)) return *value;
    else return (value);
}

consteval bool owned_text_type(std::meta::info type) {
    if(type==std::meta::info{})return false;
    type=scalar_type(type);
    return std::meta::has_template_arguments(type) && std::meta::template_of(type)==^^text_value;
}
consteval bool borrowed_text_type(std::meta::info type) {
    if(type==std::meta::info{})return false;
    type=scalar_type(type);
    return owned_text_type(type) || type==std::meta::dealias(^^std::string_view) || type==^^character_view || type==^^varchar_view || type==^^name_view;
}
consteval bool binary_type(std::meta::info type) {
    return type!=std::meta::info{} && scalar_type(type)==^^bytea_view;
}
consteval bool borrowed_payload_type(std::meta::info type) {
    return borrowed_text_type(type) || binary_type(type);
}
consteval std::size_t character_width(std::meta::info member) {
    auto const annotations=std::meta::annotations_of_with_type(member,^^character_limit);
    if(annotations.size()>1)throw "ctdb: repeated character_limit";
    if(annotations.empty())return 0;
    auto const width=std::meta::extract<character_limit>(annotations.front()).value;
    if(!width || ((scalar_type(std::meta::type_of(member))!=^^character_view) && (scalar_type(std::meta::type_of(member))!=^^varchar_view)))throw "ctdb: character_limit requires CHAR/VARCHAR and a positive width";
    return width;
}
consteval unsigned time_precision_of(std::meta::info member) {
    auto const annotations=std::meta::annotations_of_with_type(member,^^time_precision);
    if(annotations.empty())return 6;
    if(annotations.size()!=1 || ((scalar_type(std::meta::type_of(member))!=^^ctdb::time_value) && (scalar_type(std::meta::type_of(member))!=^^ctdb::timestamp_value)))
        throw "ctdb: time_precision requires a TIME or TIMESTAMP field";
    auto const precision=std::meta::extract<time_precision>(annotations.front()).value;
    if(precision>6)throw "ctdb: TIME precision must be 0..6";
    return precision;
}
struct character_storage {std::string_view prefix;std::size_t padding{};};
constexpr std::expected<character_storage,error> normalize_character(std::string_view value,std::size_t width,std::size_t capacity,bool pad=true) {
    std::size_t count{},end{};
    for(std::size_t at=0;at<value.size();) {
        auto const scalar=read_utf8(value,at);
        if(!scalar.valid)return std::unexpected(error::invalid_text_encoding);
        if(!width || count<width)end=scalar.next;
        else if(scalar.value!=U' ')return std::unexpected(error::text_too_long);
        ++count;at=scalar.next;
    }
    auto const padding=pad && count<width ? width-count : 0;
    if(end>capacity || padding>capacity-end)return std::unexpected(error::text_too_long);
    return character_storage{value.substr(0,end),padding};
}
constexpr std::expected<character_storage,error> normalize_name(std::string_view value,std::size_t capacity) {
    if(!valid_utf8(value))return std::unexpected(error::invalid_text_encoding);
    auto const prefix=name_view(value).raw();
    if(prefix.size()>capacity)return std::unexpected(error::text_too_long);
    return character_storage{prefix,0};
}
consteval bool normalized_text_type(std::meta::info type) {
    type=scalar_type(type);
    return type==^^character_view || type==^^varchar_view || type==^^name_view;
}
template<std::size_t N> struct text {
    // All char objects exist, but only [0,size) is initialized and readable.
    // User-provided construction avoids value-initializing the inactive tail.
    std::array<char, N> bytes;
    std::size_t size=0;
    constexpr text() noexcept {}
    constexpr text(text const& other) noexcept : text() { assign(other.view()); }
    constexpr text& operator=(text const& other) noexcept {
        if (this!=&other) assign(other.view());
        return *this;
    }
    constexpr void assign(std::string_view source) noexcept {
        std::ranges::copy(source, bytes.begin());
        size = source.size();
    }
    constexpr std::string_view view() const noexcept { return {bytes.data(), size}; }
};

template<class Row> consteval auto members() {
    return std::meta::nonstatic_data_members_of(^^Row, std::meta::access_context::current());
}
template<class Row> consteval auto key_member() {
    auto result = std::meta::info{};
    unsigned count = 0;
    for (auto member : members<Row>()) {
        if (!std::meta::annotations_of_with_type(member, ^^primary_key).empty()) {
            result = member;
            ++count;
        }
    }
    if (count > 1) throw "ctdb: record must have at most one primary_key";
    return result;
}
template<class Row> inline constexpr bool keyed=key_member<Row>()!=std::meta::info{};
template<class Row> consteval auto key_type_info() {
    if constexpr(keyed<Row>)return std::meta::type_of(key_member<Row>());
    else return ^^typename std::uint64_t;
}
template<class Row>using key_type=[:key_type_info<Row>():];
consteval std::size_t text_capacity(std::meta::info member) {
    auto annotations = std::meta::annotations_of_with_type(member, ^^max_bytes);
    if (annotations.size() != 1) throw "ctdb: borrowed text requires exactly one max_bytes annotation";
    auto size = std::meta::extract<max_bytes>(annotations[0]).value;
    if (!size) throw "ctdb: max_bytes must be positive";
    return size;
}

template<std::meta::info Member>
constexpr auto normalize_column_text(std::string_view value) {
    constexpr auto width=character_width(Member),capacity=text_capacity(Member);
    constexpr bool pad=scalar_type(std::meta::type_of(Member))==^^character_view;
    if constexpr(scalar_type(std::meta::type_of(Member))==^^name_view)return normalize_name(value,capacity);
    else return normalize_character(value,width,capacity,pad);
}

consteval bool temporal_member(std::meta::info member) {
    auto const type=scalar_type(std::meta::type_of(member));
    return type==^^time_value || type==^^timestamp_value;
}
template<std::meta::info Member>
constexpr auto normalize_temporal_value(auto const& value) noexcept {
    constexpr auto precision=time_precision_of(Member);
    if constexpr(scalar_type(std::meta::type_of(Member))==^^time_value)
        return round_time(value,precision);
    else return round_timestamp(value,precision);
}

// Shared ownership conversion. Source order is preserved, so member mapping is
// generated once without name searches. Projection rows need no table key.
template<class Row> struct row_codec {
    static constexpr bool normalizes_text=[] consteval {
        for(auto member:members<Row>())if(normalized_text_type(std::meta::type_of(member)))return true;
        return false;
    }();
    static constexpr bool normalizes_temporal=[] consteval {
        for(auto member:members<Row>())
            if(temporal_member(member) && time_precision_of(member)<6)return true;
        return false;
    }();
    static constexpr bool normalizes_assignment=normalizes_text || normalizes_temporal;
    struct stored_type;
    consteval {
        std::vector<std::meta::info> fields;
        for (auto member : members<Row>()) {
            auto type=std::meta::type_of(member);
            if (borrowed_payload_type(type)) {
                auto owned=std::meta::substitute(^^text, {std::meta::reflect_constant(text_capacity(member))});
                type=nullable_type(type) ? std::meta::substitute(^^std::optional,{owned}) : owned;
            }
            fields.push_back(std::meta::data_member_spec(type, {.name=std::meta::identifier_of(member)}));
        }
        std::meta::define_aggregate(^^stored_type, fields);
    }
    struct member_pair { std::meta::info source, stored; };
    static consteval auto mapping() {
        std::vector<member_pair> result;
        const auto source=members<Row>(), stored=members<stored_type>();
        for (std::size_t i=0;i<source.size();++i) result.push_back({source[i],stored[i]});
        return result;
    }
    static constexpr auto fields=std::define_static_array(mapping());
    static constexpr status validate(Row const& row) noexcept {
        template for (constexpr auto field : fields) {
            if constexpr(bit_type(scalar_type(std::meta::type_of(field.source)))) {
                auto const& value=row.[:field.source:];
                if(present(value)) {
                    auto const& bits=unbox(value);
                    if(!bits.canonical())
                        return std::unexpected(error::bit_length_mismatch);
                    template for(constexpr auto annotation:std::define_static_array(std::meta::annotations_of_with_type(field.source,^^bit_limit))) {
                        constexpr auto limit=std::meta::extract<bit_limit>(annotation);
                        if(limit.width && (limit.varying?bits.size()>limit.width:bits.size()!=limit.width))return std::unexpected(limit.varying?error::text_too_long:error::bit_length_mismatch);
                    }
                }
            }
            if constexpr(scalar_type(std::meta::type_of(field.source))==^^ctdb::date_value) {
                auto const& value=row.[:field.source:];
                if(present(value) && !valid_date(unbox(value)))
                    return std::unexpected(error::datetime_overflow);
            }
            if constexpr(scalar_type(std::meta::type_of(field.source))==^^ctdb::time_value) {
                auto const& value=row.[:field.source:];
                if(present(value) && (unbox(value).microseconds<0 || unbox(value).microseconds>86'400'000'000))
                    return std::unexpected(error::datetime_overflow);
            }
            if constexpr(scalar_type(std::meta::type_of(field.source))==^^ctdb::zoned_timestamp_value) {
                auto const& value=row.[:field.source:];
                if(present(value) && !valid_timestamp(unbox(value)))return std::unexpected(error::datetime_overflow);
            }
            if constexpr(scalar_type(std::meta::type_of(field.source))==^^ctdb::timestamp_value) {
                auto const& value=row.[:field.source:];
                if(present(value) && (!valid_timestamp(unbox(value)) || !valid_timestamp(round_timestamp(unbox(value),time_precision_of(field.source)))))
                    return std::unexpected(error::datetime_overflow);
            }
            if constexpr (borrowed_payload_type(std::meta::type_of(field.source))) {
                auto const& value=row.[:field.source:];
                if(present(value)) {
                    auto const raw=raw_text(unbox(value));
                    if constexpr(normalized_text_type(std::meta::type_of(field.source))) {
                        auto const normalized=normalize_column_text<field.source>(raw);
                        if(!normalized)return std::unexpected(normalized.error());
                    } else if(raw.size()>text_capacity(field.source))return std::unexpected(error::text_too_long);
                }
            }
        }
        return {};
    }
    // SQL staging keeps borrowed text in its existing owner. Share temporal
    // assignment rules with storage, validating before any rounding arithmetic.
    static constexpr status normalize_temporal(Row& row) noexcept {
        if constexpr(normalizes_temporal) {
            if(auto valid=validate(row);!valid)return valid;
            template for(constexpr auto field:fields) {
                if constexpr(temporal_member(field.source)) {
                    auto& value=row.[:field.source:];
                    if constexpr(nullable_type(std::meta::type_of(field.source))) {
                        if(value)*value=normalize_temporal_value<field.source>(*value);
                    } else value=normalize_temporal_value<field.source>(value);
                }
            }
        }
        return {};
    }
    // Validate before encoding. Returning owned storage stages aliased input
    // before a caller overwrites the original record.
    // Destination must not overlap any borrowed source text. Use encode first
    // when replacement can alias the destination (including cross-field swaps).
    static constexpr void assign_unaliased(stored_type& destination, Row const& row) noexcept {
        template for (constexpr auto field : fields) {
            if constexpr (borrowed_payload_type(std::meta::type_of(field.source))) {
                auto& target=destination.[:field.stored:];
                auto const& source=row.[:field.source:];
                auto assign=[](auto& target,auto const& value) {
                    if constexpr(normalized_text_type(std::meta::type_of(field.source))) {
                        auto const normalized=*normalize_column_text<field.source>(raw_text(value));
                        target.assign(normalized.prefix);
                        std::ranges::fill(std::span(target.bytes).subspan(target.size,normalized.padding),' ');
                        target.size+=normalized.padding;
                    } else target.assign(value);
                };
                if constexpr (nullable_type(std::meta::type_of(field.source))) {
                    if (source) assign(target.emplace(),*source);
                    else target.reset();
                } else assign(target,source);
            } else if constexpr(temporal_member(field.source)) {
                auto const& source=row.[:field.source:];
                auto& target=destination.[:field.stored:];
                if constexpr(nullable_type(std::meta::type_of(field.source))) {
                    if(source)target=normalize_temporal_value<field.source>(*source);else target.reset();
                } else target=normalize_temporal_value<field.source>(source);
            } else destination.[:field.stored:]=row.[:field.source:];
        }
    }
    static constexpr stored_type encode(Row const& row) noexcept {
        // Every scalar and live text byte is assigned before publication. The
        // inactive tail is never read or copied; opt out of C++26 erroneous-byte
        // initialization for this internal staging object only.
        [[indeterminate]] stored_type result;
        assign_unaliased(result,row);
        return result;
    }
    template<std::meta::info Member>
    static constexpr decltype(auto) project_field(stored_type const& stored) noexcept {
        constexpr auto field=*std::ranges::find(fields,Member,&member_pair::source);
        auto const& value=stored.[:field.stored:];
        if constexpr(!borrowed_payload_type(std::meta::type_of(Member)))return (value);
        else if constexpr(nullable_type(std::meta::type_of(Member))) {
            using Value=[:std::meta::type_of(Member):];
            return value?Value{value->view()}:Value{};
        } else {
            using Value=[:std::meta::type_of(Member):];
            return Value(value.view());
        }
    }
    static constexpr Row view(stored_type const& stored) noexcept {
        Row result{};
        template for (constexpr auto field : fields) {
            // Never copy a disengaged optional's inactive scalar payload.
            if constexpr(nullable_type(std::meta::type_of(field.source))) {
                if(stored.[:field.stored:])result.[:field.source:]=project_field<field.source>(stored);
            } else result.[:field.source:]=project_field<field.source>(stored);
        }
        return result;
    }
};

template<class Row> struct layout {
    static_assert(std::is_aggregate_v<Row>, "ctdb: rows must be aggregates");
    static_assert(std::is_copy_constructible_v<Row> && std::is_copy_assignable_v<Row> && std::is_trivially_destructible_v<Row>,
        "ctdb: rows must be copyable and trivially destructible");
    using type=typename row_codec<Row>::stored_type;
    consteval {
        if (!std::meta::bases_of(^^Row, std::meta::access_context::current()).empty())
            throw "ctdb: base classes are not supported";
        for (auto member : members<Row>()) {
            if (std::meta::is_bit_field(member)) throw "ctdb: bit-fields are not supported";
            if (std::meta::has_default_member_initializer(member))
                throw "ctdb: default member initializers are not supported";
            if (std::meta::is_const_type(std::meta::type_of(member)) || std::meta::is_volatile_type(std::meta::type_of(member)))
                throw "ctdb: const/volatile fields are not supported";
            auto field_type = scalar_type(std::meta::type_of(member));
            if (borrowed_payload_type(field_type)) {
                (void)text_capacity(member);
                (void)character_width(member);
            } else {
                if (!bit_type(field_type) && !fixed_scalar_type(field_type) && !std::meta::is_arithmetic_type(field_type) && (field_type!=^^ctdb::time_value) && (field_type!=^^ctdb::date_value) && (field_type!=^^ctdb::timestamp_value) && (field_type!=^^ctdb::zoned_timestamp_value) && (field_type!=^^ctdb::floating_value) && (field_type!=^^ctdb::real_value) && (field_type!=^^ctdb::decimal_value))
                    throw "ctdb: this PoC supports arithmetic fields and bounded borrowed text fields";
                if (std::meta::is_const_type(field_type) || std::meta::is_volatile_type(field_type))
                    throw "ctdb: const/volatile fields are not supported";
                if (!std::meta::annotations_of_with_type(member, ^^max_bytes).empty())
                    throw "ctdb: max_bytes applies only to borrowed text fields";
            }

        }
    }
};

template<class Row, std::meta::info Member> consteval bool belongs() {
    for (auto m : members<Row>()) if (m == Member) return true;
    return false;
}

template<class Stored, std::meta::info Member> consteval auto stored_member() {
    for (auto m : members<Stored>())
        if (std::meta::identifier_of(m) == std::meta::identifier_of(Member)) return m;
    throw "ctdb: storage member missing";
}

template<class Row, std::meta::info... Fields> struct projection {
    static_assert(sizeof...(Fields) > 0, "ctdb: select at least one field");
    static_assert((belongs<Row, Fields>() && ...), "ctdb: projected field belongs to another record");
    struct type;
    consteval {
        std::vector<std::meta::info> specs;
        std::vector<std::string_view> names;
        for (auto m : {Fields...}) {
            auto name = std::meta::identifier_of(m);
            for (auto previous : names)
                if (previous == name) throw "ctdb: duplicate projection name";
            names.push_back(name);
            std::vector<std::meta::info> annotations;
            if (borrowed_payload_type(std::meta::type_of(m)))
                annotations.push_back(std::meta::reflect_constant(max_bytes{text_capacity(m)}));
            specs.push_back(std::meta::data_member_spec(std::meta::type_of(m), {.name = name, .annotations=annotations}));
        }
        std::meta::define_aggregate(^^type, specs);
    }
};
} // namespace detail

// Single-threaded, stable-slot table. All dynamic capacity is chosen in its type.
// Callbacks borrow views; retaining them after the callback is unsupported.
namespace detail {
struct unique_definition {
    std::size_t group;
    bool nulls_not_distinct;
    std::vector<std::meta::info> fields;
};
consteval auto unique_definitions(std::meta::info row) {
    std::vector<unique_definition> result;
    for(auto field:std::meta::nonstatic_data_members_of(row,std::meta::access_context::current()))for(auto annotation:std::meta::annotations_of_with_type(field,^^unique_key)) {
        auto const key=std::meta::extract<unique_key>(annotation);
        auto found=std::ranges::find(result,key.group,&unique_definition::group);
        if(found==result.end())result.push_back({key.group,key.nulls_not_distinct,{field}});
        else {
            if(found->nulls_not_distinct!=key.nulls_not_distinct)throw "ctdb: inconsistent UNIQUE NULL semantics";
            if(std::ranges::contains(found->fields,field))throw "ctdb: repeated UNIQUE member";
            found->fields.push_back(field);
        }
    }
    return result;
}
template<class Row> consteval auto unique_definitions() {return unique_definitions(^^Row);}
template<class Row,std::meta::info... Fields> consteval bool complete_unique_key() {
    if constexpr(sizeof...(Fields)==0 || !std::is_class_v<Row>)return false;
    else {
        constexpr std::array requested{Fields...};
        for(std::size_t i=0;i<requested.size();++i)
            for(std::size_t j=0;j<i;++j)if(requested[i]==requested[j])return false;
        for(auto const& definition:unique_definitions<Row>())
            if(definition.fields.size()==requested.size() && (std::ranges::contains(definition.fields,Fields) && ...))return true;
        return false;
    }
}
template<class Row,std::size_t Index> struct unique_projection {
    static constexpr bool nulls_not_distinct=unique_definitions<Row>()[Index].nulls_not_distinct;
    static constexpr auto fields=std::define_static_array(unique_definitions<Row>()[Index].fields);
    template<std::meta::info Field,bool Stored>
    static constexpr decltype(auto) value(auto const& row) noexcept {
        if constexpr(Stored)return row_codec<Row>::template project_field<Field>(row);
        else return (row.[:Field:]);
    }
    template<bool Stored=false> static constexpr bool indexed(auto const& row) noexcept {
        if constexpr(!nulls_not_distinct)
            template for(constexpr auto field:fields)if(!present(value<field,Stored>(row)))return false;
        return true;
    }
    template<bool Stored=false> static std::size_t hash(auto const& row) noexcept {
        std::size_t result{};
        template for(constexpr auto field:fields) {
            auto const& key=value<field,Stored>(row);
            auto const part=[&] -> std::size_t {
                if(!present(key))return 0;
                auto const& scalar=unbox(key);
                using T=std::remove_cvref_t<decltype(scalar)>;
                if constexpr(std::convertible_to<T,std::string_view>)return std::hash<std::string_view>{}(std::string_view(scalar));
                else if constexpr(std::same_as<T,time_value> || std::same_as<T,timestamp_value>)
                    return std::hash<std::int64_t>{}(scalar.microseconds);
                else if constexpr(std::same_as<T,zoned_timestamp_value>)return std::hash<std::int64_t>{}(scalar.utc.microseconds);
                else if constexpr(std::same_as<T,date_value>)return std::hash<std::int32_t>{}(scalar.days);
                else if constexpr(packed_bits<T>)return scalar.hash();
                else if constexpr(fixed_scalar<T>)return std::hash<std::uint64_t>{}(scalar.storage_bits());
                else return std::hash<T>{}(scalar);
            }();
            result^=part+0x9e3779b9+(result<<6)+(result>>2);
        }
        return result;
    }
    template<bool LeftStored=false,bool RightStored=false> static constexpr bool equal(auto const& left,auto const& right) noexcept {
        template for(constexpr auto field:fields)
            if(value<field,LeftStored>(left)!=value<field,RightStored>(right))return false;
        return true;
    }
};
} // namespace detail

template<class Row, std::size_t Capacity> class table {
    static_assert(Capacity > 0);
    static_assert(Capacity <= (std::numeric_limits<std::size_t>::max() - 1) / 2);
public:
    using row_type = Row;
    static constexpr auto key = detail::key_member<Row>();
    using key_type = detail::key_type<Row>;
    static_assert(std::integral<key_type>, "ctdb: PoC primary keys must be integral");
    static constexpr auto capacity = Capacity;
private:
    using stored_type = typename detail::layout<Row>::type;
    static constexpr std::size_t index_size = Capacity * 2 + 1;
    static constexpr auto empty = std::numeric_limits<std::size_t>::max();
    static constexpr auto unique_count=detail::unique_definitions<Row>().size();
    std::array<std::array<std::size_t,index_size>,unique_count> unique_indexes_{};
    std::array<stored_type, Capacity> rows_{};
    std::array<bool, Capacity> live_{};
    std::array<std::size_t, Capacity> next_free_{};
    [[no_unique_address]] std::array<std::size_t, detail::keyed<Row>?index_size:0> index_{};
    std::size_t free_head_{};
    std::size_t size_{};
    mutable std::size_t readers_{};

    struct read_guard {
        table const& owner;
        explicit read_guard(table const& t) noexcept : owner(t) { ++owner.readers_; }
        ~read_guard() { --owner.readers_; }
        read_guard(read_guard const&) = delete;
    };
    static std::size_t bucket(key_type value) noexcept { return std::hash<key_type>{}(value) % index_size; }
    key_type stored_key(std::size_t slot) const noexcept {
        return rows_[slot].[:detail::stored_member<stored_type, key>():];
    }
    // A probe identifies either the existing key or its first empty bucket.
    // Inserts reuse that position instead of walking the cluster a second time.
    inline std::size_t key_bucket(key_type value) const noexcept {
        auto pos = bucket(value);
        for (std::size_t n = 0; n < index_size; ++n) {
            auto const slot = index_[pos];
            if (slot == empty || stored_key(slot) == value) return pos;
            pos = (pos + 1) % index_size;
        }
        std::unreachable(); // The index has more buckets than the row pool.
    }
    inline std::size_t locate(key_type value) const noexcept {
        auto const pos=key_bucket(value);
        return index_[pos]==empty?empty:pos;
    }
    static constexpr std::size_t probe_distance(std::size_t home,std::size_t position) noexcept {
        return position>=home?position-home:position+index_size-home;
    }
    // Close the hole only when it lies on an entry's probe path. Row slots stay
    // fixed, and every unsuccessful lookup can still stop at an empty bucket.
    static void erase_index_entry(std::array<std::size_t,index_size>& index,std::size_t hole,auto home_bucket) noexcept {
        for(auto next=(hole+1)%index_size;index[next]!=empty;next=(next+1)%index_size) {
            auto const home=home_bucket(index[next]);
            if(probe_distance(home,hole)<probe_distance(home,next)) {
                index[hole]=index[next];hole=next;
            }
        }
        index[hole]=empty;
    }
    using unique_selection=std::array<bool,unique_count>;
    static constexpr unique_selection all_unique_indexes=[] consteval {
        unique_selection selected;selected.fill(true);return selected;
    }();
    static constexpr unique_selection changed_unique_indexes(stored_type const& old,stored_type const& replacement) noexcept {
        unique_selection selected{};
        template for(constexpr auto i:std::views::iota(std::size_t{},unique_count)) {
            using projection=detail::unique_projection<Row,i>;
            auto const before=projection::template indexed<true>(old);
            auto const after=projection::template indexed<true>(replacement);
            selected[i]=before!=after || (before && !projection::template equal<true,true>(old,replacement));
        }
        return selected;
    }
    template<std::meta::info... Fields,class Probe> std::size_t unique_conflict(Probe const& row,std::size_t excluded=empty,
        unique_selection const& selected=all_unique_indexes) const noexcept {
        constexpr bool stored=std::same_as<Probe,stored_type>;
        auto conflict=empty;
        template for(constexpr auto i:std::views::iota(std::size_t{0},unique_count)) {
            using projection=detail::unique_projection<Row,i>;
            constexpr bool matches=sizeof...(Fields)==0 ||
                (sizeof...(Fields)==projection::fields.size() && (std::ranges::contains(projection::fields,Fields) && ...));
            if constexpr(matches) if(selected[i] && conflict==empty && projection::template indexed<stored>(row)) {
                auto pos=projection::template hash<stored>(row)%index_size;
                for(std::size_t n=0;n<index_size;++n,pos=(pos+1)%index_size) {
                    auto const slot=unique_indexes_[i][pos];
                    if(slot==empty)break;
                    if(slot!=excluded && projection::template equal<stored,true>(row,rows_[slot])) {conflict=slot;break;}
                }
            }
        }
        return conflict;
    }
    template<bool Remove> void update_unique_indexes(std::size_t slot,unique_selection const& selected=all_unique_indexes) noexcept {
        template for(constexpr auto i:std::views::iota(std::size_t{0},unique_count)) {
            using projection=detail::unique_projection<Row,i>;
            if(selected[i] && projection::template indexed<true>(rows_[slot])) {
                auto pos=projection::template hash<true>(rows_[slot])%index_size;
                for(std::size_t n=0;n<index_size;++n,pos=(pos+1)%index_size) {
                    auto& entry=unique_indexes_[i][pos];
                    if constexpr(Remove) {
                        if(entry==slot) {
                            erase_index_entry(unique_indexes_[i],pos,[&](std::size_t candidate) {
                                return projection::template hash<true>(rows_[candidate])%index_size;
                            });
                            break;
                        }
                    } else if(entry==empty) {entry=slot;break;}
                }
            }
        }
    }
    using codec=detail::row_codec<Row>;
    static status validate(Row const& row) noexcept { return codec::validate(row); }
    static stored_type encode(Row const& row) noexcept { return codec::encode(row); }
    Row view(std::size_t slot) const noexcept { return codec::view(rows_[slot]); }

public:
    table() noexcept {
        index_.fill(empty);
        for(auto& index:unique_indexes_)index.fill(empty);
        std::ranges::iota(next_free_,std::size_t{1});
    }
    table(table const&) = delete;
    table& operator=(table const&) = delete;
    table(table&&) = delete;
    table& operator=(table&&) = delete;
    std::size_t size() const noexcept { return size_; }
    bool contains(key_type value) const noexcept requires(detail::keyed<Row>) { return locate(value) != empty; }
    // Validate storage bounds independently of uniqueness or foreign-key checks.
    [[nodiscard]] static status validate_record(Row const& row) noexcept { return validate(row); }

    // Equality lookup borrows key values as supplied: query keys must never be
    // assignment-truncated to a column's storage width.
    template<std::meta::info... Fields,class Visitor>
    bool with_unique(Row const& probe,Visitor&& visitor) const
        requires(detail::complete_unique_key<Row,Fields...>()) {
        read_guard guard{*this};
        auto const slot=unique_conflict<Fields...>(probe);
        if(slot==empty)return false;
        std::invoke(visitor,view(slot));
        return true;
    }

    // Empty field pack probes every arbiter (ON CONFLICT DO NOTHING).
    template<std::meta::info... Fields> std::expected<std::optional<key_type>,error> conflicting_key(Row const& row) const noexcept requires(detail::keyed<Row>) {
        if(auto valid=validate(row);!valid)return std::unexpected(valid.error());
        if constexpr(detail::keyed<Row> && (sizeof...(Fields)==0 || (sizeof...(Fields)==1 && ((Fields==key) && ...))))
            if(contains(row.[:key:]))return row.[:key:];
        auto probe=[&](auto const& normalized)->std::optional<key_type> {
            auto const slot=unique_conflict<Fields...>(normalized);
            if(slot==empty)return std::nullopt;
            return stored_key(slot);
        };
        if constexpr(unique_count && codec::normalizes_assignment) {
            [[indeterminate]] auto staged=encode(row);
            return probe(staged);
        } else return probe(row);
    }

    status insert(Row const& row) noexcept {
        if (readers_) return std::unexpected(error::readers_active);
        if (auto s = validate(row); !s) return s;
        auto pos=empty;
        if constexpr(detail::keyed<Row>) {
            pos=key_bucket(row.[:key:]);
            if(index_[pos]!=empty)return std::unexpected(error::duplicate_key);
        }
        if (size_ == Capacity) return std::unexpected(error::capacity);
        auto slot = free_head_;
        if constexpr(unique_count) {
            [[indeterminate]] auto staged=encode(row);
            if(unique_conflict(staged)!=empty)return std::unexpected(error::duplicate_key);
            rows_[slot]=staged;
            update_unique_indexes<false>(slot);
        } else codec::assign_unaliased(rows_[slot],row);
        free_head_ = next_free_[slot];
        live_[slot] = true;
        if constexpr(detail::keyed<Row>)index_[pos] = slot;
        ++size_;
        return {};
    }
    inline status replace(key_type value, Row const& row) noexcept requires(detail::keyed<Row>) {
        if (readers_) return std::unexpected(error::readers_active);
        auto pos = locate(value);
        if (pos == empty) return std::unexpected(error::not_found);
        if (row.[:key:] != value) return std::unexpected(error::key_change);
        if (auto s = validate(row); !s) return s;
        // Stage before publishing; fixed text storage needs no heap or free-list churn.
        [[indeterminate]] auto staged = encode(row);
        auto const slot=index_[pos];
        auto const selected=changed_unique_indexes(rows_[slot],staged);
        if constexpr(unique_count) {
            if(unique_conflict(staged,slot,selected)!=empty)return std::unexpected(error::duplicate_key);
            update_unique_indexes<true>(slot,selected);
        }
        rows_[slot] = staged;
        if constexpr(unique_count)update_unique_indexes<false>(slot,selected);
        return {};
    }
    status erase(key_type value) noexcept requires(detail::keyed<Row>) {
        if (readers_) return std::unexpected(error::readers_active);
        auto pos = locate(value);
        if (pos == empty) return std::unexpected(error::not_found);
        auto slot = index_[pos];
        if constexpr(unique_count)update_unique_indexes<true>(slot);
        erase_index_entry(index_,pos,[&](std::size_t candidate){return bucket(stored_key(candidate));});
        live_[slot] = false;
        next_free_[slot] = free_head_;
        free_head_ = slot;
        --size_;
        return {};
    }
    bool has_readers() const noexcept { return readers_ != 0; }
    // Return false if the visitor requested an early stop; guards still unwind.
    template<class Visitor> bool for_each_while(Visitor&& visitor) const {
        read_guard guard{*this};
        for (std::size_t slot = 0; slot < Capacity; ++slot)
            if (live_[slot] && !std::invoke(visitor, view(slot))) return false;
        return true;
    }
    template<class Visitor> void for_each(Visitor&& visitor) const {
        for_each_while([&](Row row) { std::invoke(visitor,std::move(row)); return true; });
    }
    template<class Visitor> bool with_key(key_type value, Visitor&& visitor) const requires(detail::keyed<Row>) {
        read_guard guard{*this};
        auto pos = locate(value);
        if (pos == empty) return false;
        std::invoke(visitor, view(index_[pos]));
        return true;
    }
    // Hold a table-wide read scope, including across a multi-table join.
    template<class Function> void read_scope(Function&& function) const {
        read_guard guard{*this};
        std::invoke(function);
    }
};

// A compile-time scan/filter/projection plan; only the threshold is runtime data.
template<class Row, std::meta::info Filter, std::meta::info... Fields> struct select_ge {
    static_assert(detail::belongs<Row, Filter>(), "ctdb: filter field belongs to another record");
    using parameter_type = [:std::meta::type_of(Filter):];
    static_assert(std::is_arithmetic_v<parameter_type>, "ctdb: ge filter requires an arithmetic field");
    using result_type = typename detail::projection<Row, Fields...>::type;
    template<std::size_t N, class Visitor>
    bool for_each_while(table<Row, N> const& source, parameter_type minimum, Visitor&& visitor) const {
        return source.for_each_while([&](Row row) {
            if (!(row.[:Filter:] >= minimum)) return true;
            result_type result{};
            template for (constexpr auto field : std::array{Fields...}) {
                constexpr auto target = detail::stored_member<result_type, field>();
                result.[:target:] = row.[:field:];
            }
            return static_cast<bool>(std::invoke(visitor, std::as_const(result)));
        });
    }
    template<std::size_t N, class Visitor>
    void for_each(table<Row, N> const& source, parameter_type minimum, Visitor&& visitor) const {
        for_each_while(source,minimum,[&](auto const& row) { std::invoke(visitor,row); return true; });
    }
};

// Foreign-key-side scan + primary-key lookup; unmatched rows are omitted (inner join).
template<std::meta::info LeftKey, std::meta::info RightKey> struct indexed_join {
    using left_row = [:std::meta::parent_of(LeftKey):];
    using right_row = [:std::meta::parent_of(RightKey):];
    static_assert(detail::belongs<left_row, LeftKey>() && detail::belongs<right_row, RightKey>());
    static_assert(RightKey == detail::key_member<right_row>(), "ctdb: right join key must be the primary key");
    static_assert(detail::scalar_type(std::meta::type_of(LeftKey)) == std::meta::dealias(std::meta::type_of(RightKey)), "ctdb: join key types must match");
    template<std::size_t L, std::size_t R, class Visitor>
    bool for_each_while(table<left_row, L> const& left, table<right_row, R> const& right, Visitor&& visitor) const {
        bool completed = true;
        right.read_scope([&] {
            completed = left.for_each_while([&](left_row l) {
                bool proceed = true;
                if (detail::present(l.[:LeftKey:])) right.with_key(detail::unbox(l.[:LeftKey:]), [&](right_row r) { proceed = static_cast<bool>(std::invoke(visitor, l, r)); });
                return proceed;
            });
        });
        return completed;
    }
    template<std::size_t L, std::size_t R, class Visitor>
    void for_each(table<left_row, L> const& left, table<right_row, R> const& right, Visitor&& visitor) const {
        for_each_while(left,right,[&](auto l,auto r) { std::invoke(visitor,l,r); return true; });
    }
};
} // namespace ctdb
