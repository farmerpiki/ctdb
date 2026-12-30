#pragma once
#include <ctdb/sql_mutation.hpp>

namespace ctdb::sql {
namespace detail {
struct create_as_syntax {
    name table;
    std::array<name,max_columns> columns{};
    std::size_t column_count{},query_begin{};
};
constexpr create_as_syntax parse_create_as(std::string_view sql) {
    parser p(sql);create_as_syntax result;
    p.expect("create");p.expect("table");result.table=p.identifier();
    if(p.take(token_kind::left_paren)) {
        do {
            if(result.column_count==max_columns)throw "ctdb SQL: too many CREATE TABLE AS columns";
            result.columns[result.column_count++]=p.identifier();
        } while(p.take(token_kind::comma));
        p.expect(token_kind::right_paren);
    }
    p.expect("as");result.query_begin=p.current.begin;
    return result;
}
}
// Schema creation is static. Population reuses the transactional INSERT SELECT
// pipeline, including staging, capacity checks, rollback and WAL persistence.
template<fixed_string SQL,class SourceCatalog>struct create_table_as {
    static constexpr auto syntax=detail::parse_create_as(SQL.view());
    static constexpr std::string_view sql_text=SQL.view();
    static constexpr auto table_name(){return syntax.table.view();}
    static_assert(!std::ranges::contains(SourceCatalog::names,table_name()),"ctdb SQL: CREATE TABLE AS target already exists");
    static constexpr auto source_sql=detail::make_text(SQL.view().substr(syntax.query_begin));
    using source_query=query<detail::fixed<source_sql>(),SourceCatalog>;
    struct row_type;
    consteval {
        auto const source=ctdb::detail::members<typename source_query::result_type>();
        if(syntax.column_count>source.size())throw "ctdb SQL: too many CREATE TABLE AS column names";
        std::vector<detail::name> labels;
        for(std::size_t i=0;i<source.size();++i) {
            auto const label=i<syntax.column_count?syntax.columns[i]:detail::make_name(column_name_of(source[i]));
            if(std::ranges::contains(labels,label))throw "ctdb SQL: duplicate CREATE TABLE AS column name";
            labels.push_back(label);
        }
        auto const names=detail::cpp_names(labels);
        std::vector<std::meta::info> fields;
        for(std::size_t i=0;i<source.size();++i) {
            auto const scalar=detail::scalar_type(std::meta::type_of(source[i]));
            // Query result rows do not yet expose complete SQL type modifiers.
            // Reject rather than silently losing a CHAR/VARCHAR length limit.
            if(scalar==^^ctdb::character_view || scalar==^^ctdb::varchar_view)
                throw "ctdb SQL: CREATE TABLE AS requires CHAR/VARCHAR to be cast to TEXT";
            std::vector<std::meta::info> annotations{std::meta::reflect_constant(column_name{labels[i]})};
            if(ctdb::detail::borrowed_payload_type(scalar))
                annotations.push_back(std::meta::reflect_constant(ctdb::max_bytes{ctdb::detail::text_capacity(source[i])}));
            fields.push_back(std::meta::data_member_spec(detail::optional_scalar(scalar),{.name=names[i].owned(),.annotations=annotations}));
        }
        std::meta::define_aggregate(^^row_type,fields);
    }
    static constexpr auto population_sql=[] consteval {
        detail::text sql;sql.add("INSERT INTO ");sql.quoted(syntax.table);sql.add(" ");sql.add(source_sql.view());return sql;
    }();
    template<class DestinationCatalog>using population=statement<detail::fixed<population_sql>(),DestinationCatalog>;
};
}
