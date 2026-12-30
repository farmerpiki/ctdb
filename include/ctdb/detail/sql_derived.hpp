#pragma once
namespace ctdb::sql::detail {
// Slice only relation positions. The lexer keeps comments, strings and quoted
// identifiers out of the structural scan; each child is compiled independently.
struct derived_source {
    std::size_t begin{},end{},query_begin{},query_end{},column_count{};
    name alias{};
    std::array<name,max_columns> columns{};
};
constexpr derived_source find_derived(std::string_view sql) {
    parser p(sql);derived_source first;
    std::size_t join_depth{};
    query_scan scan;bool from=false,source=false,complex=false,plain_values=false;
    while(p.current.kind!=token_kind::end) {
        if(scan.boundary() && source) {
            source=false;
            if(p.current.kind==token_kind::left_paren) {
                if(!starts_query_source(p)) {
                    ++join_depth;complex=true;source=true;p.advance();continue;
                }
                derived_source item;item.begin=p.current.begin;p.advance();
                if(!p.keyword("select") && !p.keyword("values") && !p.keyword("table") && !p.keyword("with") && p.current.kind!=token_kind::left_paren)
                    throw "ctdb SQL: derived source requires SELECT, VALUES or TABLE";
                bool const values=p.keyword("values");item.query_begin=p.current.begin;
                std::size_t nested=1;
                while(nested) {
                    if(p.current.kind==token_kind::end)throw "ctdb SQL: unterminated derived source";
                    if(p.current.kind==token_kind::semicolon)throw "ctdb SQL: semicolon inside derived source";
                    if(nested==1 && (p.keyword("union") || p.keyword("intersect") || p.keyword("except") || p.keyword("order") || p.keyword("limit") || p.keyword("offset") || p.keyword("fetch")))complex=true;
                    if(p.current.kind==token_kind::left_paren)++nested;
                    if(p.current.kind==token_kind::right_paren)--nested;
                    if(nested)p.advance();
                }
                item.query_end=p.current.begin;p.advance();
                (void)p.take("as");item.alias=p.identifier();
                if(p.take(token_kind::left_paren)) {
                    do {
                        if(item.column_count==max_columns)throw "ctdb SQL: too many derived column aliases";
                        item.columns[item.column_count++]=p.identifier();
                    } while(p.take(token_kind::comma));
                    p.expect(token_kind::right_paren);
                }
                item.end=p.current.begin;
                if(!first.end){first=item;plain_values=values;}
                else complex=true;
                continue;
            }
        }
        if(scan.boundary()) {
            if(join_depth && p.current.kind==token_kind::right_paren) {
                --join_depth;p.advance();continue;
            }
            if(p.keyword("from")){from=true;source=true;}
            else if(p.keyword("join") || (from && p.current.kind==token_kind::comma)){source=true;complex=true;}
            else if(p.keyword("where") || p.keyword("group") || p.keyword("having") || p.keyword("order") || p.keyword("limit") || p.keyword("offset") || p.keyword("fetch"))from=false;
        }
        scan.advance(p);
    }
    // Preserve the allocation- and scratch-free direct VALUES path.
    return plain_values && !complex?derived_source{}:first;
}

// A sized random-access view over projected workspace members. Sorting swaps
// only that member, leaving child row headers and child scratch untouched.
template<std::ranges::view Range> requires(std::ranges::random_access_range<Range> && std::ranges::sized_range<Range>)
struct workspace_view : std::ranges::view_interface<workspace_view<Range>> {
    Range range;
    std::size_t count{};
    constexpr workspace_view(Range value,std::size_t size):range(std::move(value)),count(size){}
    constexpr auto begin(this auto&& self)
        requires std::ranges::random_access_range<decltype((self.range))> {return std::ranges::begin(self.range);}
    constexpr auto end(this auto&& self)
        requires std::ranges::random_access_range<decltype((self.range))> {return self.begin()+static_cast<std::ptrdiff_t>(self.count);}
    constexpr std::size_t size() const{return count;}
    constexpr auto first(std::size_t n) const {auto result=*this;result.count=n;return result;}
};
template<class Range,class Member> constexpr auto workspace_member(Range& range,Member member) {
    auto projected=range|std::views::transform(member);
    return workspace_view(std::move(projected),range.size());
}
template<class Query,std::size_t Slot>struct empty_workspace {};
template<class Query,std::size_t Slot=0>using source_workspace_type=std::conditional_t<Query::needs_workspace,typename Query::workspace_type,empty_workspace<Query,Slot>>;
template<class Query,class Range,class Member>auto source_workspace(Range& range,Member member) {
    if constexpr(Query::needs_workspace)return workspace_member(range,member);
    else return std::span<typename Query::workspace_type>{};
}
template<class Row,class Range> struct borrowed_rows {
    using row_type=Row;
    Range& rows;std::size_t count{};
    template<class F>bool for_each_while(F&& f) const {
        for(std::size_t i=0;i<count;++i)if(!std::invoke(f,std::as_const(rows[i])))return false;
        return true;
    }
    template<class F>void read_scope(F&& f) const{std::invoke(std::forward<F>(f));}
};
template<fixed_string SQL,class Catalog,auto Source=find_derived(SQL.view()),bool SetOrdering=false> struct derived_definition {
    static constexpr auto inner_text=normalize(SQL.view().substr(Source.query_begin,Source.query_end-Source.query_begin));
    using inner=query<fixed<inner_text.sql>(),Catalog>;
    static_assert(Source.column_count<=ctdb::detail::members<typename inner::result_type>().size(),"ctdb SQL: more derived column names than output columns");
    using columns=projected_columns<inner,Catalog,Source>;
    using row_type=typename columns::row_type;
    static constexpr auto source_name=source_relation_name<Catalog>();
    using catalog_type=extended_catalog<Catalog,row_type,source_name>;
    static constexpr auto outer_text=[] consteval {
        text result;result.add(SQL.view().substr(0,Source.begin));result.quoted(source_name);
        result.add(" AS ");result.quoted(Source.alias);result.add(" ");result.add(SQL.view().substr(Source.end));
        return normalize(result.view());
    }();
    using outer=std::conditional_t<SetOrdering,basic_query<fixed<outer_text.sql>(),catalog_type,true>,query<fixed<outer_text.sql>(),catalog_type>>;
    static constexpr auto node_kind=query_node_kind::derived;
    static constexpr bool is_set_expression=false;
};
// Named CTEs and derived tables compose through the same lazy source seam.
template<fixed_string SQL,class Catalog,class Definition>struct source_query : query_execution {
    using inner=typename Definition::inner;
    using outer=typename Definition::outer;
    using columns=typename Definition::columns;
    using row_type=typename Definition::row_type;
    using catalog_type=typename Definition::catalog_type;
    using binding_catalog=catalog_type;
    static constexpr auto inner_text=Definition::inner_text,outer_text=Definition::outer_text;
    // This leaf plan belongs only to the final adapter, not the query tree.
    static constexpr auto const& local_plan=outer::local_plan;
    static constexpr auto node_kind=Definition::node_kind;
    using input_nodes=std::tuple<inner,outer>;
    static constexpr bool contains_aggregates=inner::contains_aggregates || outer::contains_aggregates;
    static constexpr std::string_view sql_text=SQL.view();
    using signature=composed_parameters<query_part<inner,inner_text>,query_part<outer,outer_text>>;
    using parameters=typename signature::parameters;
    static constexpr auto parameter_count=signature::parameter_count;
    static constexpr bool is_set_expression=Definition::is_set_expression;
    static constexpr auto literal_sql_text=outer::literal_sql_text;
    static consteval std::optional<operand> unresolved_literal(std::size_t index){return outer::unresolved_literal(index);}
    using result_type=typename outer::result_type;
    static constexpr bool reads_input_rows=outer::reads_input_rows;
    static constexpr bool reads_source=outer::read_tables[Catalog::size];
    static constexpr auto materialization=[] consteval {
        if constexpr(reads_source && outer::needs_workspace && columns::owns_payload)return materialization_reason::payload_lifetime;
        else if constexpr(outer::template source_uses<Catalog::size>()>1)return materialization_reason::reused_source;
        else return materialization_reason::none;
    }();
    static constexpr bool materializes_source=materialization!=materialization_reason::none;
    static constexpr bool access_transparent=columns::preserves_access && projected_columns<outer,catalog_type,derived_source{}>::preserves_access
        && !(materializes_source && columns::owns_payload);
    template<class Database> static consteval bool key_access_available() {
        if constexpr(!access_transparent)return false;
        else return inner::template key_access_available<Database>();
    }
    template<std::meta::info Field> static consteval auto output_origin(){return outer::template output_origin<Field>();}
    template<class Database,std::meta::info... Fields> static consteval bool unique_access_available() {
        if constexpr(!access_transparent)return false;
        else return inner::template unique_access_available<Database,columns::template input_field<outer::template output_origin<Fields>()>()...>();
    }
    template<std::size_t Slot> static consteval std::size_t source_uses() {
        return outer::template source_uses<Slot>() + outer::template source_uses<Catalog::size>()*inner::template source_uses<Slot>();
    }
    static constexpr auto read_tables=[] consteval {
        std::array<bool,Catalog::size> result{};
        if(reads_input_rows)for(std::size_t i=0;i<Catalog::size;++i)result[i]=(reads_source && inner::read_tables[i]) || outer::read_tables[i];
        return result;
    }();
    static std::expected<bool,error> execution_needs_input(parameters const& params) {
        return outer::execution_needs_input(source_parameters<outer,outer_text>(params));
    }
    struct workspace_type {
        [[no_unique_address]] std::conditional_t<materializes_source,row_type,empty_workspace<inner,0>> row{};
        [[no_unique_address]] std::conditional_t<reads_source,source_workspace_type<inner>,empty_workspace<inner,1>> child{};
        [[no_unique_address]] source_workspace_type<outer> parent{};
    };
    static constexpr bool needs_workspace=materializes_source || (reads_source && inner::needs_workspace) || outer::needs_workspace;
    static constexpr bool requires_checked_execution=materializes_source || inner::requires_checked_execution || outer::requires_checked_execution;
    static constexpr bool uses_primary_key_lookup=outer::uses_primary_key_lookup,uses_unique_key_lookup=outer::uses_unique_key_lookup;
    static constexpr bool uses_primary_key_join=outer::uses_primary_key_join;
    static constexpr bool uses_reverse_primary_key_join=outer::uses_reverse_primary_key_join;
    static constexpr bool uses_unique_key_join=outer::uses_unique_key_join;
    static constexpr bool uses_reverse_unique_key_join=outer::uses_reverse_unique_key_join;
    static consteval std::size_t output_capacity(std::size_t capacity,bool=false) {
        if constexpr(outer::template preserves_source_bound<Catalog::size>())
            capacity=inner::output_capacity(capacity);
        return outer::output_capacity(capacity);
    }
    template<std::size_t BaseTables>static consteval std::size_t output_capacity_for_base(std::size_t capacity) {
        return output_capacity(capacity);
    }
    template<std::size_t Table>static consteval bool preserves_source_bound() {return false;}
    static consteval std::size_t scratch_capacity(std::size_t capacity) {
        auto const input=[](std::size_t n) consteval {
            if constexpr(outer::template preserves_source_bound<Catalog::size>())return inner::output_capacity(n);
            else return n;
        }(capacity);
        return std::max({capacity,materializes_source?inner::output_capacity(capacity):std::size_t{},
            reads_source?inner::scratch_capacity(capacity):std::size_t{},outer::scratch_capacity(input)});
    }
    template<execution_phase Phase,class Database,class Work> struct source_runner {
        Database const& db;
        typename inner::parameters params;
        Work work;
        // This runner lives only inside the parent's pinned read scope. Never
        // share its validation across executions or different probe candidates.
        mutable bool validated=false;
        template<execution_phase Stage,class F> status run_child(F visitor) const {
            return query_execution_access::run<Stage,inner>(db,params,stopping_sink{[&](auto const& row) {
                auto const header=columns::rename(row);return emit(visitor,header);
            }},work);
        }
        template<class F> status operator()(F visitor) const {
            if constexpr(Phase==execution_phase::validated || !inner::requires_checked_execution)
                return run_child<Phase>(std::move(visitor));
            else {
                if(validated)return run_child<execution_phase::validated>(std::move(visitor));
                auto const result=run_child<execution_phase::checked>(std::move(visitor));
                if(result)validated=true;
                return result;
            }
        }
        template<class F> status by_key(ctdb::detail::key_type<row_type> key,F visitor) const
            requires(columns::preserves_access && ctdb::detail::keyed<row_type> && inner::template key_access_available<Database>()) {
            auto request=access_request{key_access{key},stopping_sink{[&](auto const& row) {
                auto const header=columns::rename(row);return emit(visitor,header);
            }}};
            return query_execution_access::run<Phase,inner>(db,params,request,work);
        }
        template<std::meta::info... Fields,class F> status by_unique(row_type const& probe,F visitor) const
            requires(columns::preserves_access && ctdb::detail::complete_unique_key<row_type,Fields...>() &&
                inner::template unique_access_available<Database,columns::template input_field<Fields>()...>()) {
            typename inner::result_type key{};
            template for(constexpr auto field:std::array{Fields...})key.[:columns::template input_field<field>():]=probe.[:field:];
            auto request=access_request{unique_access<typename inner::result_type,columns::template input_field<Fields>()...>{key},stopping_sink{[&](auto const& row) {
                auto const header=columns::rename(row);return emit(visitor,header);
            }}};
            return query_execution_access::run<Phase,inner>(db,params,request,work);
        }
    };

    template<class... Tables,class F>[[nodiscard]] status execute_workspace(database_view<Catalog,Tables...> const& db,
        parameters const params,F&& visitor,auto work) const {
        return execute_stage<execution_phase::checked>(db,params,std::forward<F>(visitor),work);
    }
private:
    friend struct query_execution_access;
    template<execution_phase Phase,class... Tables,class F>[[nodiscard]] status execute_stage(database_view<Catalog,Tables...> const& db,
        parameters const params,F&& visitor,auto work) const {
        auto const needed=execution_needs_input(params);
        if(!needed)return std::unexpected(needed.error());
        status result;
        // Pin base payloads through the final parent callback. Child headers
        // stay callback-scoped unless the materialization policy requires storage.
        auto run=[&] {
            auto rows=[&] {
                if constexpr(materializes_source)return workspace_member(work,&workspace_type::row);
                else return std::span<row_type>{};
            }();
            auto parent=source_workspace<outer>(work,&workspace_type::parent);
            auto execute_parent=[&](auto const& source,status const& source_error=status{}) {
                auto const executed=query_execution_access::run<Phase,outer>(append_view<catalog_type>(db,source),
                    source_parameters<outer,outer_text>(params),forward_access(visitor,stopping_sink{[&](auto const& row){return bool(source_error) && emit(result_visitor(visitor),row);}}),parent);
                return !source_error?source_error:executed;
            };
            if constexpr(!materializes_source) {
                auto child=source_workspace<inner>(work,&workspace_type::child);
                status source_error;
                source_runner<Phase,decltype(db),decltype(child)> runner{db,source_parameters<inner,inner_text>(params),child};
                query_rows<row_type,decltype(runner)> source{std::move(runner),source_error};
                result=execute_parent(source,source_error);
                return;
            }
            else {
            std::size_t count{};bool enough=true;
            if constexpr(materializes_source)if(*needed) {
                auto child=source_workspace<inner>(work,&workspace_type::child);
                result=query_execution_access::run<Phase,inner>(db,source_parameters<inner,inner_text>(params),stopping_sink{[&](auto const& row) {
                    if(count==rows.size()){enough=false;return false;}
                    rows[count++]=columns::rename(row);
                    return true;
                }},child);
            }
            if(!result)return;
            if(!enough){result=std::unexpected(error::workspace_exhausted);return;}
            if constexpr(!columns::owns_payload) {
                auto child=source_workspace<inner>(work,&workspace_type::child);
                status source_error;
                source_runner<execution_phase::validated,decltype(db),decltype(child)> runner{db,source_parameters<inner,inner_text>(params),child};
                cached_query_rows<row_type,decltype(runner),decltype(rows.first(count))> source{std::move(runner),source_error,rows.first(count)};
                result=execute_parent(source,source_error);
            } else {
                borrowed_rows<row_type,decltype(rows)> source{rows,count};
                result=execute_parent(source);
            }
            }
        };
        if(*needed)pin_sources<read_tables>(db,run);else run();
        return result;
    }
};
template<fixed_string SQL,class Catalog,auto Source=find_derived(SQL.view()),bool SetOrdering=false>
using derived_query=source_query<SQL,Catalog,derived_definition<SQL,Catalog,Source,SetOrdering>>;
} // namespace ctdb::sql::detail
#include <ctdb/detail/sql_sets.hpp>
#include <ctdb/detail/sql_with.hpp>
#include <ctdb/detail/sql_input_source.hpp>
#include <ctdb/detail/sql_series.hpp>
namespace ctdb::sql::detail {
consteval int query_category(std::string_view sql) {
    if(parser(sql).keyword("with"))return 4;
    auto const shape=split_set(sql);
    if(shape.operation!=set_operation::none)return 2;
    if(shape.grouped)return 3;
    if(find_input_source(sql).end)return 5;
    if(find_series(sql).end)return 6;
    return find_derived(sql).end!=0?1:0;
}
template<fixed_string SQL,class Catalog,int Category=query_category(SQL.view())>struct query_dispatch:basic_query<SQL,Catalog>{};
template<fixed_string SQL,class Catalog>struct query_dispatch<SQL,Catalog,6>:series_query<SQL,Catalog>{};
template<fixed_string SQL,class Catalog>struct query_dispatch<SQL,Catalog,5>:query<fixed<lower_input_source<SQL>()>(),Catalog>{};
template<fixed_string SQL,class Catalog>struct query_dispatch<SQL,Catalog,1>:derived_query<SQL,Catalog>{};
template<fixed_string SQL,class Catalog>struct query_dispatch<SQL,Catalog,2>:set_query<SQL,Catalog>{};
template<fixed_string SQL,class Catalog>struct query_dispatch<SQL,Catalog,4>:with_query<SQL,Catalog>{};
template<fixed_string SQL,class Catalog>struct query_dispatch<SQL,Catalog,3>:grouped_query<SQL,Catalog>::implementation{};
}
namespace ctdb::sql {
template<fixed_string SQL,class Catalog>struct query:detail::query_dispatch<SQL,Catalog>{};
}
