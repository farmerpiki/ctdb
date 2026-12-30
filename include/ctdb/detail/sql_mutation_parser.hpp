#pragma once
#include <ctdb/sql.hpp>
namespace ctdb::sql::mutation_detail {
using namespace ctdb::sql::detail;
using span=query_span;
using step=cte_step;
using program=cte_program;
constexpr program parse_program(std::string_view sql) {return parse_ctes(sql);}
constexpr operand scalar(parser& p) {
    if (p.take("default")) return {.kind=operand_kind::default_value};
    auto const begin=p.current.begin;select_statement syntax;
    auto const index=parse_scalar(p,syntax);
    auto const node=syntax.scalars[index];
    if(node.kind==scalar_kind::leaf) {
        auto value=node.value;
        if(value.kind==operand_kind::column) {value.begin=begin;value.size=p.current.begin-begin;}
        return value;
    }
    return {.kind=operand_kind::expression,.begin=begin,.size=p.current.begin-begin};
}

struct assignment { name column; operand value; };
enum class kind { select, update, erase, values, insert_select };
struct mutation {
    kind operation{}; name table, alias;
    bool has_returning{}, explicit_columns{}, default_values{}, override_system{}, override_user{}, conflict_nothing{}, conflict_update{};
    std::array<name,max_columns> conflict_columns{};std::size_t conflict_count{};
    bool has_source{};
    relation_ref source_relation{};
    std::array<assignment, 64> assignments{}; std::size_t assignment_count{};
    std::array<name, 64> columns{}; std::size_t column_count{};
    std::array<operand, 256> cells{}; std::size_t cell_count{}, row_count{}, value_columns{};
    span source{}, returning{}, conflict_where{};
};
constexpr void assignments(parser& p, mutation& result) {
    auto const column=[&] {
        if(result.assignment_count==result.assignments.size())throw "ctdb SQL: too many assignments";
        result.assignments[result.assignment_count++].column=p.identifier();
    };
    do {
        auto const first=result.assignment_count;
        bool const grouped=p.take(token_kind::left_paren);
        if(grouped) {
            do {column();} while(p.take(token_kind::comma));
            p.expect(token_kind::right_paren);
        } else column();
        p.expect(token_kind::equal);
        if(grouped) {
            bool const explicit_row=p.take("row");
            if(!explicit_row && result.assignment_count-first==1)
                throw "ctdb SQL: single-column grouped assignment requires ROW";
            p.expect(token_kind::left_paren);
        }
        for(std::size_t i=first;i<result.assignment_count;++i) {
            if(i!=first)p.expect(token_kind::comma);
            result.assignments[i].value=scalar(p);
        }
        if(grouped)p.expect(token_kind::right_paren);
    } while (p.take(token_kind::comma));
}
constexpr bool conflict_clause(parser const& input) {
    auto lookahead = input;
    if (!lookahead.take("on") || !lookahead.take("conflict")) return false;
    // A JOIN may use an alias named conflict: ON conflict.id = ... .
    return lookahead.current.kind != token_kind::dot;
}
constexpr bool values_query_source(parser p) {
    query_scan scan;
    while(p.current.kind!=token_kind::end && p.current.kind!=token_kind::semicolon) {
        if(scan.boundary()) {
            if(p.keyword("returning") || conflict_clause(p))break;
            if(p.keyword("union") || p.keyword("intersect") || p.keyword("except") || query_tail(p))return true;
        }
        scan.advance(p);
    }
    return false;
}
constexpr span query_source(parser& p) {
    span result{.begin=p.current.begin};query_scan scan;
    while(p.current.kind!=token_kind::end && p.current.kind!=token_kind::semicolon) {
        if(scan.boundary() && (p.keyword("returning") || conflict_clause(p)))break;
        scan.advance(p);
    }
    if(scan.depth)throw "ctdb SQL: unterminated query expression";
    result.end=p.current.begin;return result;
}
constexpr bool parenthesized_query(parser p) {
    if(!p.take(token_kind::left_paren))return false;
    return p.keyword("select") || p.keyword("values") || p.keyword("table") || p.keyword("with") || p.current.kind==token_kind::left_paren;
}
constexpr void parse_insert_columns(parser& p,mutation& result) {
    result.explicit_columns=!parenthesized_query(p) && p.take(token_kind::left_paren);
    if(!result.explicit_columns)return;
    do {
        if(result.column_count==result.columns.size())throw "ctdb SQL: too many insert columns";
        result.columns[result.column_count++]=p.identifier();
    } while(p.take(token_kind::comma));
    p.expect(token_kind::right_paren);
}
constexpr void parse_insert_values(parser& p,mutation& result) {
    do {
        p.expect(token_kind::left_paren);std::size_t count{};
        do {
            if(result.cell_count==result.cells.size())throw "ctdb SQL: VALUES supports at most 256 cells";
            result.cells[result.cell_count++]=scalar(p);++count;
        } while(p.take(token_kind::comma));
        p.expect(token_kind::right_paren);
        if((result.explicit_columns && count!=result.column_count) || (result.row_count && count!=result.value_columns))
            throw "ctdb SQL: VALUES arity mismatch";
        result.value_columns=count;++result.row_count;
    } while(p.take(token_kind::comma));
}
constexpr void parse_insert(parser& p,mutation& result) {
    p.expect("insert");p.expect("into");result.table=p.identifier();
    if(p.take("as"))result.alias=p.identifier();
    parse_insert_columns(p,result);
    if(p.take("overriding")) {
        if(p.take("system"))result.override_system=true;
        else {p.expect("user");result.override_user=true;}
        p.expect("value");
    }
    if(p.take("default")) {
        p.expect("values");result.operation=kind::values;result.default_values=true;result.row_count=1;
    } else if(p.keyword("values") && !values_query_source(p)) {
        p.advance();result.operation=kind::values;parse_insert_values(p,result);
    } else {
        result.operation=kind::insert_select;
        if(!p.keyword("select") && !p.keyword("table") && !p.keyword("values") && !p.keyword("with") && p.current.kind!=token_kind::left_paren)
            throw "ctdb SQL: INSERT requires VALUES, SELECT or TABLE";
        result.source=query_source(p);
    }
}
constexpr void parse_mutation_source(parser& p,mutation& result) {
    if(!((result.operation==kind::erase && p.take("using")) || (result.operation==kind::update && p.take("from"))))return;
    result.has_source=true;result.source_relation=parse_relation(p);
    if(p.current.kind==token_kind::comma || p.keyword("join") || p.keyword("inner") || p.keyword("left") || p.keyword("right") || p.keyword("full") || p.keyword("cross"))
        throw result.operation==kind::erase ? "ctdb SQL: DELETE USING supports one source relation" : "ctdb SQL: UPDATE FROM supports one source relation";
    if(result.operation==kind::update)
        for(auto& assignment:std::span(result.assignments).first(result.assignment_count))
            if(assignment.value.kind==operand_kind::column)assignment.value.kind=operand_kind::expression;
}
constexpr void parse_until_returning(parser& p,span& clause,char const* empty_error) {
    clause.begin=p.current.begin;
    while(!p.keyword("returning") && p.current.kind!=token_kind::end && p.current.kind!=token_kind::semicolon)p.advance();
    clause.end=p.current.begin;
    if(clause.begin==clause.end)throw empty_error;
}
constexpr void parse_conflict(parser& p,mutation& result) {
    if(!((result.operation==kind::values || result.operation==kind::insert_select) && p.take("on")))return;
    p.expect("conflict");
    if(p.take(token_kind::left_paren)) {
        do {
            if(result.conflict_count==max_columns)throw "ctdb SQL: too many conflict columns";
            auto const column=p.identifier();
            if(std::ranges::contains(std::span(result.conflict_columns).first(result.conflict_count),column))
                throw "ctdb SQL: repeated conflict column";
            result.conflict_columns[result.conflict_count++]=column;
        } while(p.take(token_kind::comma));
        p.expect(token_kind::right_paren);
    }
    p.expect("do");
    if(p.take("nothing"))result.conflict_nothing=true;
    else {
        p.expect("update");
        if(!result.conflict_count)throw "ctdb SQL: DO UPDATE requires a conflict target";
        result.conflict_update=true;
        p.expect("set");assignments(p,result);
        if(p.take("where"))parse_until_returning(p,result.conflict_where,"ctdb SQL: empty conflict WHERE");
    }
}
constexpr void parse_returning(parser& p,mutation& result) {
    result.has_returning=p.take("returning");
    if(!result.has_returning){p.finish();return;}
    if(p.keyword("distinct") || p.keyword("all"))throw "ctdb SQL: RETURNING does not accept SELECT modifiers";
    result.returning.begin=p.current.begin;
    while(p.current.kind!=token_kind::end && p.current.kind!=token_kind::semicolon)p.advance();
    result.returning.end=p.current.begin;p.finish();
}
constexpr mutation parse_mutation(std::string_view sql) {
    parser p(sql); mutation result;
    if (p.keyword("select") || p.keyword("values") || p.keyword("table") || p.keyword("with") || p.current.kind==token_kind::left_paren) { result.operation = kind::select; return result; }
    if (p.take("update")) {
        result.operation = kind::update; result.table = p.identifier();
        if (p.take("as")) result.alias = p.identifier();
        else if (!p.keyword("set")) result.alias = p.identifier();
        p.expect("set");
        assignments(p, result);
    } else if (p.take("delete")) {
        result.operation = kind::erase; p.expect("from"); result.table = p.identifier();
        if (p.take("as")) result.alias = p.identifier();
        else if ((p.current.kind == token_kind::identifier || p.current.kind == token_kind::quoted_identifier) && !p.keyword("where") && !p.keyword("using") && !p.keyword("returning")) result.alias = p.identifier();
    } else parse_insert(p,result);
    parse_mutation_source(p,result);
    if (result.operation == kind::update || result.operation == kind::erase) {
        if(p.take("where"))parse_until_returning(p,result.source,"ctdb SQL: empty mutation WHERE");
    }
    parse_conflict(p,result);
    parse_returning(p,result);
    return result;
}
template<class Target,class Source> consteval auto source_sql(mutation const& m, std::string_view sql,bool returning_source=false,name target={}) {
    text result;
    if (m.operation == kind::insert_select) result.add(sql.substr(m.source.begin, m.source.end - m.source.begin));
    else {
        result.add("SELECT ");
        if(m.has_source && (m.operation==kind::update || returning_source)) {
            std::size_t index{};
            auto const project=[&](std::meta::info row,name alias) {
                for(auto field:std::meta::nonstatic_data_members_of(row,std::meta::access_context::current())) {
                    if(index)result.add(",");
                    result.quoted(alias);result.add(".");result.quoted(make_name(ctdb::sql::column_name_of(field)));
                    result.add(" AS ");result.quoted(parameter_name(++index));
                }
            };
            project(^^Target,m.alias.size?m.alias:m.table);project(^^Source,m.source_relation.alias);
        } else {
            if(m.has_source) {result.quoted(m.alias.size?m.alias:m.table);result.add(".");}
            result.add("*");
        }
        result.add(" FROM ");result.quoted(target.size?target:m.table);
        if (m.alias.size || target.size) { result.add(" AS "); result.quoted(m.alias.size?m.alias:m.table); }
        if(m.has_source) {
            result.add(" INNER JOIN ");result.quoted(m.source_relation.table);
            result.add(" AS ");result.quoted(m.source_relation.alias);
            // INNER JOIN ON and USING's WHERE select the same pairs. Keeping
            // the predicate here lets the shared planner choose key lookups.
            result.add(" ON ");
            if(m.source.end>m.source.begin)result.add(sql.substr(m.source.begin,m.source.end-m.source.begin));
            else result.add("TRUE");
        } else if (m.operation == kind::values) result.add(" WHERE FALSE");
        else if (m.source.end > m.source.begin) { result.add(" WHERE "); result.add(sql.substr(m.source.begin, m.source.end - m.source.begin)); }
    }
    return result;
}
constexpr auto returning_sql(mutation const& m, std::string_view sql,bool with_source=false) {
    text result; result.add("SELECT "); if (m.has_returning) result.add(sql.substr(m.returning.begin, m.returning.end - m.returning.begin)); else result.add("*");
    if(with_source) {
        result.add(" FROM __ctdb_target AS ");result.quoted(m.alias.size?m.alias:m.table);
        result.add(" CROSS JOIN __ctdb_source AS ");result.quoted(m.source_relation.alias);
    } else {
        result.add(" FROM ");result.quoted(m.table);
        if(m.alias.size) {result.add(" AS ");result.quoted(m.alias);}
    }
    return result;
}
// Bind both namespaces even for target-only output. Capture source data only
// when RETURNING actually references it; retain the target-only execution path.
template<class Catalog,std::size_t Target=Catalog::size> consteval bool returning_uses_source(mutation const& m,std::string_view sql) {
    if(!m.has_source || !m.has_returning)return false;
    detail::plan plan;
    plan.syntax=parse_select(returning_sql(m,sql).view());
    plan.syntax.relations[1]=m.source_relation;plan.syntax.relation_count=2;
    for(std::size_t relation=0;relation<2;++relation) {
        if(relation==0 && Target<Catalog::size){plan.tables[0]=Target;continue;}
        auto const table=plan.syntax.relations[relation].table.view();
        std::size_t index{};
        while(index<Catalog::size && Catalog::names[index]!=table)++index;
        if(index==Catalog::size)throw "ctdb SQL: unknown relation";
        plan.tables[relation]=index;
    }
    bool uses_source=false;
    auto const check=[&](column_ref const& column) {
        if(column.expression==max_scalar_nodes)uses_source|=resolve<Catalog>(plan,column).relation==1;
    };
    for(auto const& selection:std::span(plan.syntax.selections).first(plan.syntax.selection_count)) {
        if(!selection.star && selection.expression==max_scalar_nodes && !selection.aggregate_star)check(selection.column);
        else if(selection.star) {
            auto const qualifier=selection.column.qualifier;
            if(!qualifier.size || qualifier==plan.syntax.relations[1].alias)uses_source=true;
            else if(qualifier!=plan.syntax.relations[0].alias)throw "ctdb SQL: unknown column or relation qualifier";
        }
    }
    for(auto const& node:std::span(plan.syntax.scalars).first(plan.syntax.scalar_count))
        if(node.kind==scalar_kind::leaf && node.value.kind==operand_kind::column)check(node.value.column);
    for(auto const& condition:std::span(plan.syntax.conditions).first(plan.syntax.condition_count)) {
        check(condition.left);
        if(!unary_comparison(condition.op) && condition.right.kind==operand_kind::column)check(condition.right.column);
    }
    return uses_source;
}
} // namespace ctdb::sql::mutation_detail
