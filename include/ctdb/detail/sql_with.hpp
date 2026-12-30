#pragma once
namespace ctdb::sql::detail {
constexpr bool read_query(std::string_view sql) {
    parser p(sql);
    return p.keyword("select") || p.keyword("values") || p.keyword("table") ||
        p.keyword("with") || p.current.kind==token_kind::left_paren;
}
template<fixed_string SQL,class Catalog,auto Program=parse_ctes(SQL.view())>struct with_definition {
    static_assert(Program.count>1,"ctdb SQL: WITH requires a CTE and a query");
    static constexpr auto head=Program.steps[0];
    static constexpr auto inner_text=normalize(SQL.view().substr(head.sql.begin,head.sql.end-head.sql.begin));
    consteval {
        if(!read_query(inner_text.sql.view()))
            throw "ctdb SQL: data-modifying CTE requires the top-level statement API";
    }
    using inner=query<fixed<inner_text.sql>(),Catalog>;
    using columns=projected_columns<inner,Catalog,head>;
    using row_type=typename columns::row_type;
    // A declaration becomes visible only after its own query has been bound.
    // Shadowed relations keep their physical slots for already-bound readers.
    using catalog_type=extended_catalog<Catalog,row_type,head.identifier,true>;
    static constexpr auto outer_text=[] consteval {
        text tail;
        if(Program.count>2) {
            tail.add("WITH ");
            tail.add(SQL.view().substr(Program.steps[1].begin));
        } else tail.add(SQL.view().substr(Program.steps[1].sql.begin));
        return normalize(tail.view());
    }();
    using outer=query<fixed<outer_text.sql>(),catalog_type>;
    static constexpr auto node_kind=query_node_kind::with;
    static constexpr bool is_set_expression=outer::is_set_expression;
};
template<fixed_string SQL,class Catalog>
using with_query=source_query<SQL,Catalog,with_definition<SQL,Catalog>>;
}
