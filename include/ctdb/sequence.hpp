#pragma once
#include <ctdb/sql_schema.hpp>
#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <meta>
#include <ranges>
#include <vector>

namespace ctdb {
template<class T> struct sequence_position { T value; bool is_called; };
}
namespace ctdb::detail {
consteval auto identity_of(std::meta::info member) {
    const auto annotations = std::meta::annotations_of_with_type(member, ^^sql::identity);
    if (annotations.size() > 1) throw "ctdb: repeated identity annotation";
    return annotations.empty() ? sql::detail::identity_options{} : std::meta::extract<sql::identity>(annotations.front()).options;
}
struct sequence_definition {
    std::size_t table{}, column{};
    sql::detail::identity_options options;
    std::uint64_t maximum{};
};
template<class Schema> consteval auto sequence_definitions() {
    std::vector<sequence_definition> result;
    for (const auto table : std::views::iota(std::size_t{0}, Schema::size)) {
        const auto fields = std::meta::nonstatic_data_members_of(Schema::row(table), std::meta::access_context::current());
        for (const auto column : std::views::iota(std::size_t{0}, fields.size())) {
            const auto options = identity_of(fields[column]);
            if (options.mode == sql::detail::identity_mode::none) continue;
            const auto type = std::meta::dealias(std::meta::type_of(fields[column]));
            std::uint64_t maximum{};
            if (type == std::meta::dealias(^^typename std::int16_t)) maximum = std::numeric_limits<std::int16_t>::max();
            else if (type == std::meta::dealias(^^typename std::int32_t)) maximum = std::numeric_limits<std::int32_t>::max();
            else if (type == std::meta::dealias(^^typename std::int64_t)) maximum = std::numeric_limits<std::int64_t>::max();
            else throw "ctdb: identity requires int16_t, int32_t or int64_t";
            if (!options.start || options.start > maximum || !options.increment || options.increment > maximum || !options.cache)
                throw "ctdb: invalid sequence options";
            result.push_back({table, column, options, maximum});
        }
    }
    return result;
}
// high is the SQL cache's last reserved value during normal operation. The
// transactional engine separately tracks WAL lookahead; recovery restores high
// to that durable mark and skips any unused values.
struct sequence_state {
    std::uint64_t next{}, high{};
    bool called{}, exhausted{};
    [[nodiscard]] constexpr std::uint64_t reservation(sequence_definition const& definition) const noexcept {
        const auto count = std::min(definition.options.cache - 1, (definition.maximum - next) / definition.options.increment);
        return next + count * definition.options.increment;
    }
    [[nodiscard]] constexpr std::uint64_t consume(sequence_definition const& definition) noexcept {
        const auto value = next;
        if (definition.options.increment > definition.maximum - next) exhausted = true;
        else next += definition.options.increment;
        return value;
    }
    [[nodiscard]] constexpr bool restore(sequence_definition const& definition, std::uint64_t reserved, bool was_called = true) noexcept {
        if (!reserved || reserved > definition.maximum) return false;
        high = reserved; called = was_called; exhausted = false; next = reserved;
        if (was_called) {
            if (definition.options.increment > definition.maximum - reserved) exhausted = true;
            else next += definition.options.increment;
        }
        return true;
    }
};
template<class Schema> struct sequence_bank {
    static constexpr auto definitions = std::define_static_array(sequence_definitions<Schema>());
    std::array<sequence_state, definitions.size()> states{};
    constexpr sequence_bank() {
        for (const auto i : std::views::iota(std::size_t{0}, states.size()))
            states[i].next = states[i].high = definitions[i].options.start;
    }
    template<sql::fixed_string Table, sql::fixed_string Column> static consteval std::size_t index() {
        for (const auto i : std::views::iota(std::size_t{0}, definitions.size())) {
            const auto& definition = definitions[i];
            const auto members = std::meta::nonstatic_data_members_of(Schema::row(definition.table), std::meta::access_context::current());
            if (Schema::names[definition.table] == Table.view() && ctdb::sql::column_name_of(members[definition.column]) == Column.view()) return i;
        }
        throw "ctdb: column has no sequence";
    }
    template<sql::fixed_string Table, sql::fixed_string Column> static consteval auto value_type() {
        const auto& definition = definitions[index<Table, Column>()];
        return std::meta::type_of(std::meta::nonstatic_data_members_of(Schema::row(definition.table), std::meta::access_context::current())[definition.column]);
    }
    template<class Output> void write(Output& output) const {
        for (const auto& state : states) {
            output.number(state.high);
            output.byte(state.called);
        }
    }
    template<class Input> bool read(Input& input) {
        for (const auto i : std::views::iota(std::size_t{0}, states.size())) {
            const auto high = input.number(); const auto called = input.byte();
            if (called > 1 || !states[i].restore(definitions[i], high, called)) return false;
        }
        return input.good;
    }
};
}
