#pragma once
#include <ctdb/ctdb.hpp>
#include <ctdb/detail/sql_names.hpp>

namespace ctdb::sql::detail {
enum class identity_mode { none, serial, by_default, always };
struct identity_options { identity_mode mode{}; std::uint64_t start=1, increment=1, cache=1; constexpr bool operator==(identity_options const&) const = default; };
enum class default_kind { none, integer, boolean, text, null_value };
}

namespace ctdb::sql {
// SQL labels need not be valid or unique C++ identifiers.
struct column_name { detail::name value; };
consteval std::string_view column_name_of(std::meta::info member) {
    auto const annotations=std::meta::annotations_of_with_type(member,^^column_name);
    if(annotations.size()>1)throw "ctdb SQL: repeated column name annotation";
    if(annotations.empty())return std::meta::identifier_of(member);
    return std::define_static_string(std::meta::extract<column_name>(annotations.front()).value.owned());
}
}
namespace ctdb::sql {
// Shared annotations for SQL-generated and handwritten schemas.
struct identity {
    detail::identity_options options;
    constexpr explicit identity(detail::identity_options value = {.mode=detail::identity_mode::by_default}) : options(value) {}
};
struct literal_default {
    detail::default_kind kind{};
    std::int64_t integer{};
    char const* bytes=nullptr;
    std::size_t size{};
    constexpr std::string_view text() const { return size ? std::string_view(bytes,size) : std::string_view{}; }
};
namespace detail {
using ctdb::detail::nullable_type;
using ctdb::detail::present;
using ctdb::detail::unbox;
consteval auto scalar_type(std::meta::info type) {
    auto const value=ctdb::detail::scalar_type(type);
    return ctdb::detail::owned_text_type(value)?std::meta::template_arguments_of(value)[1]:value;
}
consteval literal_default default_of(std::meta::info member) {
    const auto annotations=std::meta::annotations_of_with_type(member, ^^literal_default);
    if (annotations.size()>1) throw "ctdb SQL: repeated default annotation";
    if (annotations.empty()) return {};
    const auto value=std::meta::extract<literal_default>(annotations.front());
    const auto type=scalar_type(std::meta::type_of(member));
    if (!std::meta::annotations_of_with_type(member, ^^identity).empty())
        throw "ctdb SQL: DEFAULT conflicts with identity or SERIAL";
    if (value.kind==default_kind::null_value) {
        if (!nullable_type(std::meta::type_of(member))) throw "ctdb SQL: NULL default requires a nullable column";
    } else if (value.kind==default_kind::text) {
        if(ctdb::detail::bit_type(type)) {
            auto const parsed=ctdb::inspect_bits(value.text());
            auto const width=ctdb::detail::bit_capacity(type);
            if(parsed.invalid || parsed.count>width || (!ctdb::detail::bit_varying(type) && parsed.count!=width))throw "ctdb SQL: invalid BIT default";
            return value;
        }
        if (!ctdb::detail::borrowed_text_type(type)) throw "ctdb SQL: DEFAULT literal type mismatch";
        if ((!ctdb::detail::normalized_text_type(type)) && value.size>ctdb::detail::text_capacity(member)) throw "ctdb SQL: DEFAULT text exceeds byte budget";
        if(ctdb::detail::normalized_text_type(type) && !(type==^^ctdb::name_view?ctdb::detail::normalize_name(value.text(),ctdb::detail::text_capacity(member)):ctdb::detail::normalize_character(value.text(),ctdb::detail::character_width(member),ctdb::detail::text_capacity(member),type==^^ctdb::character_view)))
            throw "ctdb SQL: DEFAULT CHAR value exceeds width or is invalid UTF8";
    } else if (value.kind==default_kind::boolean) {
        if (type!=^^bool || (value.integer!=0 && value.integer!=1)) throw "ctdb SQL: DEFAULT literal type mismatch";
    } else if (value.kind==default_kind::integer) {
        if (type==std::meta::dealias(^^typename std::int16_t)) {
            if (value.integer<std::numeric_limits<std::int16_t>::min() || value.integer>std::numeric_limits<std::int16_t>::max()) throw "ctdb SQL: DEFAULT integer exceeds column range";
        } else if (type==std::meta::dealias(^^typename std::int32_t)) {
            if (value.integer<std::numeric_limits<std::int32_t>::min() || value.integer>std::numeric_limits<std::int32_t>::max()) throw "ctdb SQL: DEFAULT integer exceeds column range";
        } else if (type!=std::meta::dealias(^^typename std::int64_t)) throw "ctdb SQL: DEFAULT literal type mismatch";
    } else throw "ctdb SQL: invalid default annotation";
    return value;
}
}
struct references {
    detail::name table, column;
    std::size_t group=detail::max_columns;
    bool match_full{};
    consteval references(std::string_view table_name, std::string_view column_name={},
                         std::size_t key_group=detail::max_columns,bool full=false)
        : table(detail::make_name(table_name)), column(column_name.empty()?detail::name{}:detail::make_name(column_name)),group(key_group),match_full(full) {}
};

// Handwritten records can also enter a SQL catalog without being redeclared.
template<fixed_string Name, class Row> struct relation {
    using row_type = Row;
    static constexpr auto table_name() { return Name.view(); }
};
template<class... Relations> struct catalog {
    static constexpr date_order input_date_order=date_order::mdy;
    static_assert(sizeof...(Relations) > 0, "ctdb SQL: empty catalog");
    static constexpr std::size_t size = sizeof...(Relations);
    static constexpr std::array<std::string_view, size> names{Relations::table_name()...};
    template<std::size_t Index> using relation_type=Relations...[Index];
    template<std::size_t Index> static constexpr bool has_checks=[] consteval {
        using Definition=relation_type<Index>;
        if constexpr(requires {Definition::definition.check_count;})return Definition::definition.check_count!=0;
        else return false;
    }();
    template<std::size_t Index> static constexpr bool has_enforced_checks=[] consteval {
        if constexpr(has_checks<Index>) {
            using Definition=relation_type<Index>;
            return std::ranges::any_of(std::span(Definition::definition.checks).first(Definition::definition.check_count),
                [](auto const& check){return check.enforced;});
        } else return false;
    }();
    template<std::size_t Index> static status validate_checks(auto const& row) {
        if constexpr(has_checks<Index>)return relation_type<Index>::validate(row);
        else return {};
    }
    template<class R> static consteval auto reflect_row() { return ^^typename R::row_type; }
    static consteval auto row(std::size_t index) {
        return std::array{reflect_row<Relations>()...}[index];
    }
    consteval {
        template for(constexpr auto index:std::views::iota(std::size_t{},size))
            if constexpr(has_checks<index>)relation_type<index>::validate_definition();
        for (std::size_t i = 0; i < size; ++i) {
            detail::make_name(names[i]);
            for (std::size_t j = 0; j < i; ++j)
                if (names[i] == names[j]) throw "ctdb SQL: duplicate catalog table name";
        }
    }
};



template<class Catalog,date_order Order>struct configured_catalog:Catalog {
    static constexpr date_order input_date_order=Order;
};
template<class Catalog, class... Tables> struct database_view {
    using catalog_type = Catalog;
    std::tuple<Tables const&...> tables;
};
template<class Catalog, class... Tables> auto bind(Tables&... tables) {
    static_assert(sizeof...(Tables) == Catalog::size, "ctdb SQL: bind tables in catalog order");
    template for (constexpr auto i : std::views::iota(std::size_t{},sizeof...(Tables))) {
        using Table=std::remove_cv_t<Tables...[i]>;
        static_assert(std::meta::dealias(^^typename Table::row_type)==std::meta::dealias(Catalog::row(i)),
                      "ctdb SQL: bound table type does not match catalog");
    }
    return database_view<Catalog, Tables...>{{tables...}};
}

} // namespace ctdb::sql
