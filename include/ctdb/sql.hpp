#pragma once
#include <limits>

#include <ctdb/ctdb.hpp>
#include <ctdb/execution.hpp>
#include <ctdb/detail/sql_text.hpp>
#include <ctdb/detail/sql_plan.hpp>
#include <ctdb/detail/collection_aggregate.hpp>
#include <ctdb/detail/numeric_moments.hpp>
#include <ctdb/detail/text_ops.hpp>
#include <ctdb/detail/text_input.hpp>
#include <ctdb/detail/money_math.hpp>
#include <ctdb/detail/lsn_math.hpp>
#include <ctdb/detail/temporal_extract.hpp>
#include <ctdb/detail/identifier_input.hpp>
#include <ctdb/detail/bit_ops.hpp>
#include <ctdb/detail/time_input.hpp>
#include <ctdb/detail/date_input.hpp>
#include <ctdb/detail/timestamp_input.hpp>
#include <cstdint>
#include <span>
#include <tuple>
#include <optional>
#include <algorithm>
#include <charconv>
#include <stdckdint.h>

namespace ctdb::sql {
namespace detail {
template<auto Used,std::size_t Index=0,class Database,class F> void pin_sources(Database const& db,F&& f) {
    if constexpr(Index==std::tuple_size_v<decltype(db.tables)>)std::invoke(f);
    else if constexpr(Used[Index])std::get<Index>(db.tables).read_scope([&]{pin_sources<Used,Index+1>(db,f);});
    else pin_sources<Used,Index+1>(db,f);
}
}


// Positional access is always available, including duplicate SQL labels.
template<std::size_t Index> constexpr decltype(auto) get(auto&& row) {
    constexpr auto members=std::define_static_array(ctdb::detail::members<std::remove_cvref_t<decltype(row)>>());
    static_assert(Index<members.size(),"ctdb SQL: result column index out of range");
    return std::forward_like<decltype(row)>(row.[:members[Index]:]);
}
template<fixed_string Label> constexpr decltype(auto) get(auto&& row) {
    constexpr auto member=[] consteval {
        std::meta::info found{};
        for(auto field:ctdb::detail::members<std::remove_cvref_t<decltype(row)>>()) {
            if(column_name_of(field)!=Label.view())continue;
            if(found!=std::meta::info{})throw "ctdb SQL: ambiguous result label";
            found=field;
        }
        if(found==std::meta::info{})throw "ctdb SQL: unknown result label";
        return found;
    }();
    return std::forward_like<decltype(row)>(row.[:member:]);
}


namespace detail {
template<class Definition> consteval void validate_check_definition();
template<class Definition> status validate_checks(typename Definition::row_type const&);
}

// TextBytes is a physical byte budget, independent of PostgreSQL character limits.
template<fixed_string SQL, std::size_t TextBytes = 256> struct create_table {
    static_assert(TextBytes > 0, "ctdb SQL: text byte budget must be positive");
    static constexpr std::string_view sql_text = SQL.view();
    static constexpr auto definition = detail::parse_table(SQL.view());
    static constexpr auto table_name() { return definition.identifier.view(); }
    struct row_type;
    static consteval void validate_definition() {detail::validate_check_definition<create_table>();}
    static status validate(row_type const& row) {return detail::validate_checks<create_table>(row);}
    consteval {
        std::vector<std::meta::info> fields;
        std::array<detail::name,detail::max_columns> labels{};
        for(std::size_t i=0;i<definition.size;++i)labels[i]=definition.columns[i].identifier;
        auto const member_names=detail::cpp_names(std::span(labels).first(definition.size));
        for (std::size_t i = 0; i < definition.size; ++i) {
            auto const& column = definition.columns[i];
            auto type = detail::bit_data_type(column.type)?ctdb::detail::bit_type_for(column.character_width?column.character_width:std::min(TextBytes,std::size_t{131072})*8,column.type==detail::data_type::varbit):detail::reflected_type(column.type);
            if (!column.not_null) type=std::meta::substitute(^^std::optional,{type});
            std::vector<std::meta::info> annotations{std::meta::reflect_constant(column_name{column.identifier})};
            if (column.identity.mode != detail::identity_mode::none) annotations.push_back(std::meta::reflect_constant(identity{column.identity}));
            if (column.literal.kind != detail::default_kind::none) {
                literal_default value{.kind=column.literal.kind,.integer=column.literal.integer};
                if (value.kind == detail::default_kind::text) {
                    const auto decoded=detail::decode_string(SQL.view(),column.literal.begin,column.literal.size);
                    if(column.type==detail::data_type::character || column.type==detail::data_type::varchar) {
                        if(!ctdb::detail::normalize_character(decoded,column.character_width,TextBytes,column.type==detail::data_type::character))
                            throw "ctdb SQL: DEFAULT CHAR value exceeds width or is invalid UTF8";
                    } else if (column.type==detail::data_type::name_type) {
                        if(!ctdb::detail::valid_utf8(decoded) || ctdb::name_view(decoded).size()>TextBytes)throw "ctdb SQL: DEFAULT NAME exceeds byte budget or is invalid UTF8";
                    } else if (!detail::bit_data_type(column.type) && decoded.size()>TextBytes) throw "ctdb SQL: DEFAULT text exceeds byte budget";
                    value.bytes=std::define_static_string(decoded); value.size=decoded.size();
                }
                annotations.push_back(std::meta::reflect_constant(value));
            }
            for(std::size_t group=0;group<definition.unique_count;++group) {
                auto const& constraint=definition.uniques[group];
                if(std::ranges::contains(std::span(constraint.columns).first(constraint.size),i))
                    annotations.push_back(std::meta::reflect_constant(ctdb::unique_key{group,constraint.nulls_not_distinct}));
            }
            if(detail::bit_data_type(column.type))annotations.push_back(std::meta::reflect_constant(ctdb::bit_limit{column.character_width,column.type==detail::data_type::varbit}));
            if (column.primary) annotations.push_back(std::meta::reflect_constant(ctdb::primary_key{}));
            if(column.type==detail::data_type::time || column.type==detail::data_type::timestamp)
                annotations.push_back(std::meta::reflect_constant(ctdb::time_precision{static_cast<unsigned>(column.character_width-1)}));
            if(column.type==detail::data_type::character || (column.type==detail::data_type::varchar && column.character_width)) {
                if(column.type==detail::data_type::character && column.character_width>TextBytes)throw "ctdb SQL: CHAR width exceeds byte budget";
                annotations.push_back(std::meta::reflect_constant(ctdb::character_limit{column.character_width}));
            }
            if (ctdb::detail::borrowed_payload_type(detail::reflected_type(column.type)))
                annotations.push_back(std::meta::reflect_constant(ctdb::max_bytes{TextBytes}));
            for(std::size_t group=0;group<definition.foreign_count;++group) {
                auto const& constraint=definition.foreign_keys[group];
                for(std::size_t j=0;j<constraint.size;++j)if(constraint.columns[j]==i) {
                    detail::name target;
                    if(constraint.target_size) {
                        detail::parser parser(SQL.view().substr(constraint.targets[j]));target=parser.identifier();
                    }
                    annotations.push_back(std::meta::reflect_constant(references{
                        constraint.target_table.view(),target.view(),group,constraint.match_full}));
                }
            }
            fields.push_back(std::meta::data_member_spec(type,
                {.name = member_names[i].owned(), .annotations = annotations}));
        }
        std::meta::define_aggregate(^^row_type, fields);
    }
};


namespace detail {
template<class Operation,class Visitor> struct access_request {Operation operation;Visitor visitor;};
template<class T> inline constexpr bool is_access_request=false;
template<class Operation,class Visitor> inline constexpr bool is_access_request<access_request<Operation,Visitor>> = true;
template<class Visitor,class F> auto forward_access(Visitor& visitor,F replacement) {
    if constexpr(is_access_request<std::remove_cvref_t<Visitor>>)return access_request{visitor.operation,std::move(replacement)};
    else return replacement;
}
template<class Visitor> decltype(auto) result_visitor(Visitor& visitor) {
    if constexpr(is_access_request<std::remove_cvref_t<Visitor>>)return (visitor.visitor);
    else return (visitor);
}

template<std::size_t Slot,class Catalog,class Source> auto replace_view(auto const& db,Source const& source) {
    return [&]<std::size_t... I>(std::index_sequence<I...>) {
        auto select=[&]<std::size_t Index>() -> auto const& {
            if constexpr(Index==Slot)return source;
            else return std::get<Index>(db.tables);
        };
        return sql::bind<Catalog>(select.template operator()<I>()...);
    }(std::make_index_sequence<Catalog::size>{});
}

template<class Row> struct single_row {
    using row_type = Row;
    Row const& value;
    template<class F> bool for_each_while(F&& f) const { return f(value); }
    template<class Key, class F> bool with_key(Key key, F&& f) const {
        if (value.[:ctdb::detail::key_member<Row>():] != key) return false;
        f(value); return true;
    }
    template<class F> void read_scope(F&& f) const { f(); }
};
}

namespace detail {
template<class Parameters> status initialize_statement_date(Parameters& params) {
    if constexpr(requires {params.ctdb_statement_date;}) {
        if(!params.ctdb_statement_date)params.ctdb_statement_date=ctdb::current_date_utc();
        if(!params.ctdb_statement_date->finite() || !ctdb::valid_date(*params.ctdb_statement_date))
            return std::unexpected(error::datetime_overflow);
    }
    return {};
}
}
enum class query_node_kind {select,derived,set,with,table_function};
struct query_execution {
    template<class Self,class Database,class Visitor>
    [[nodiscard]] status execute(this Self const& self,Database const& db,typename Self::parameters params,
        Visitor&& visitor,std::span<typename Self::workspace_type> workspace={}) {
        if(auto clock=detail::initialize_statement_date(params);!clock)return clock;
        return self.execute_workspace(db,params,std::forward<Visitor>(visitor),workspace);
    }
    template<class Self,class Database,class Visitor>requires(Self::parameter_count==0)
    [[nodiscard]] status execute(this Self const& self,Database const& db,Visitor&& visitor,
        std::span<typename Self::workspace_type> workspace={}) {
        return self.execute(db,typename Self::parameters{},std::forward<Visitor>(visitor),workspace);
    }
};
template<fixed_string SQL, class Catalog> struct query;
template<fixed_string SQL, class Catalog,bool DefaultCOrdering=false> struct basic_query : query_execution {
    using binding_catalog=Catalog;
    static constexpr std::string_view sql_text = SQL.view();
    static constexpr auto literal_sql_text=sql_text;
    static constexpr auto plan = detail::compile<Catalog>(SQL.view(),DefaultCOrdering);
    static constexpr auto const& local_plan=plan;
    static constexpr auto grouping_masks=std::define_static_array(plan.groups.rows());
    static constexpr auto node_kind=query_node_kind::select;
    using input_nodes=std::tuple<>;
    static constexpr bool contains_aggregates=plan.aggregates;
    static constexpr bool is_set_expression=false;
    static consteval std::optional<detail::operand> unresolved_literal(std::size_t index) {
        auto const output=plan.outputs[index];
        if(output.expression!=detail::max_scalar_nodes) {
            auto const node=plan.syntax.scalars[output.expression];
            if(node.kind==detail::scalar_kind::leaf &&
               (node.value.kind==detail::operand_kind::null_value || node.value.kind==detail::operand_kind::string))return node.value;
        }
        return {};
    }
    static constexpr auto parameter_count = plan.parameter_count;
    // Diagnostics use the same bound-relation proof as the streaming executor.
    template<std::size_t Target> static constexpr auto join_access=[] consteval {
        struct access {bool primary{};detail::unique_join unique{};};
        if constexpr(plan.syntax.relation_count!=2)return access{};
        else {
            constexpr auto roots=detail::join_predicates<detail::join_where_roots(plan.syntax),plan.syntax.join_root>();
            constexpr auto bound=[] {std::array<bool,2> result{};result[1-Target]=true;return result;}();
            using Row=[:Catalog::row(plan.tables[Target]):];
            return access{detail::tree_join_source<roots,bound,Catalog>(plan,Target,ctdb::detail::key_member<Row>()).has_value(),
                detail::tree_unique_join<Catalog,plan,Target,roots,bound>()};
        }
    }();
    static constexpr bool uses_primary_key_join=join_access<plan.syntax.join==detail::join_kind::right?0:1>.primary;
    static constexpr bool uses_reverse_primary_key_join=(plan.syntax.join==detail::join_kind::right || plan.syntax.join==detail::join_kind::full) && join_access<0>.primary;
    static constexpr auto primary_key_condition = !detail::null_extended(plan.syntax,0) && plan.syntax.where_root != detail::max_boolean_nodes
        ? detail::lookup_condition<Catalog>(plan, plan.syntax.where_root) : detail::max_predicates;
    // CTE/materialized rowsets without with_key() retain the scan fallback.
    static constexpr bool uses_primary_key_lookup = primary_key_condition != detail::max_predicates;
    static constexpr auto unique_lookup=detail::unique_lookup_for<Catalog,plan>();
    static constexpr bool uses_unique_key_lookup=!uses_primary_key_lookup && unique_lookup.size!=0;
    template<std::size_t Target> static constexpr auto unique_join=join_access<Target>.unique;
    static constexpr bool uses_unique_key_join=!uses_primary_key_join &&
        unique_join<plan.syntax.join==detail::join_kind::right?0:1>.size!=0;
    static constexpr bool uses_reverse_unique_key_join=!join_access<0>.primary &&
        (plan.syntax.join==detail::join_kind::right || plan.syntax.join==detail::join_kind::full) && unique_join<0>.size!=0;
    struct distinct_reduction {detail::output_field output;std::size_t index,key;bool hidden,owns_key;};
    static constexpr auto distinct_reductions=std::define_static_array([] consteval {
        std::vector<distinct_reduction> result;
        std::size_t keys{};
        auto collect=[&](auto fields,bool hidden) {
            for(std::size_t i=0;i<fields.size();++i) {
                auto const output=fields[i];
                // Repetition cannot change these other aggregates; preserve their
                // streaming path instead of allocating distinct-key scratch.
                if(output.aggregate_distinct && (output.function==detail::aggregate::count ||
                    output.function==detail::aggregate::sum || detail::moment_aggregate(output.function) || output.function==detail::aggregate::bitwise_xor)) {
                    auto const previous=std::ranges::find_if(result,[&](auto const& entry) {
                        return detail::same_reduction_input<Catalog>(plan,entry.output,output,SQL.view());
                    });
                    bool const owns_key=previous==result.end();
                    auto const key=owns_key?keys++:previous->key;
                    result.push_back({output,i,key,hidden,owns_key});
                }
            }
        };
        collect(std::span(plan.outputs.data(),plan.output_count),false);
        collect(std::span(plan.reductions.data(),plan.reduction_count),true);
        return result;
    }());
    // An aggregate-free singleton group does not depend on FROM/WHERE rows.
    // Keep binding/type checks, but omit row evaluation and its preflight scans.
    static constexpr bool reads_input_rows = !plan.aggregates || plan.grouping_count!=0 ||
        plan.hidden_count || plan.reduction_count!=0 ||
        std::ranges::any_of(std::span(plan.outputs.data(),plan.output_count),
            [](auto const& output){return output.function!=detail::aggregate::none;});
    static constexpr auto read_tables=[] consteval {
        std::array<bool,Catalog::size> result{};
        if(reads_input_rows)for(std::size_t i=0;i<plan.syntax.relation_count;++i)result[plan.tables[i]]=true;
        return result;
    }();
    static constexpr bool has_distinct_reductions=!distinct_reductions.empty();
    struct moment_route {detail::output_field output;std::size_t owner,slot;};
    static constexpr auto moment_routes=[] consteval {
        std::array<moment_route,plan.output_count+plan.reduction_count> routes{};
        std::size_t slots{};
        for(std::size_t i=0;i<routes.size();++i) {
            auto const output=i<plan.output_count?plan.outputs[i]:plan.reductions[i-plan.output_count];
            routes[i]={output,i,detail::max_scalar_nodes};
            if(!detail::moment_aggregate(output.function))continue;
            for(std::size_t j=0;j<i;++j) {
                auto const& previous=routes[j].output;
                bool const same_transition=previous.function==output.function ||
                    (detail::statistical_aggregate(previous.function) && detail::statistical_aggregate(output.function));
                if(routes[j].slot!=detail::max_scalar_nodes && same_transition
                    && previous.aggregate_distinct==output.aggregate_distinct
                    && detail::same_reduction_input<Catalog>(plan,previous,output,SQL.view())) {
                    routes[i].owner=routes[j].owner;routes[i].slot=routes[j].slot;break;
                }
            }
            if(routes[i].owner==i)routes[i].slot=slots++;
        }
        return routes;
    }();
    static consteval bool owns_moment(std::size_t index) {return moment_routes[index].owner==index;}
    static constexpr std::size_t moment_count=[] consteval {
        std::size_t count{};
        for(std::size_t i=0;i<moment_routes.size();++i)count+=moment_routes[i].slot!=detail::max_scalar_nodes && owns_moment(i);
        return count;
    }();
    static consteval std::size_t moment_slot(std::size_t index) {return moment_routes[index].slot;}
    template<class Database> static consteval bool key_access_available() {
        if constexpr(plan.syntax.relation_count!=1)return false;
        else {
            using Table=std::remove_cvref_t<decltype(std::get<plan.tables[0]>(std::declval<Database>().tables))>;
            if constexpr(requires {typename Table::key_type;})return execution::key_lookup_source<Table,typename Table::key_type>;
            else return false;
        }
    }
    template<std::meta::info Field> static consteval auto output_origin() {
        auto const fields=ctdb::detail::members<result_type>();
        for(std::size_t i=0;i<fields.size();++i)if(fields[i]==Field)return detail::member<Catalog>(plan,plan.outputs[i].source);
        return std::meta::info{};
    }
    template<class Database,std::meta::info... Fields> static consteval bool unique_access_available() {
        if constexpr(plan.syntax.relation_count!=1)return false;
        else {
            using Table=std::remove_cvref_t<decltype(std::get<plan.tables[0]>(std::declval<Database>().tables))>;
            return execution::unique_lookup_source<Table,typename Table::row_type,output_origin<Fields>()...>;
        }
    }
    template<std::size_t Slot> static consteval std::size_t source_uses() {
        std::size_t count{};
        for(std::size_t i=0;i<plan.syntax.relation_count;++i)count+=plan.tables[i]==Slot;
        return count;
    }
    static constexpr bool needs_workspace = plan.syntax.expanded_grouping || plan.distinct_count != 0 || has_distinct_reductions || plan.grouping_count != 0 || (plan.syntax.ordering_count != 0 && !plan.aggregates);
    static constexpr bool requires_checked_execution = needs_workspace || plan.aggregates || plan.text_column_count != 0 || plan.checked_expressions ||
        plan.syntax.limit.dynamic() || plan.syntax.offset.dynamic();
    // Bounds describe delivered rows and sorting storage separately. UniqueSource
    // is supplied only by owners that bind actual base tables, never generic CTEs.
    static consteval std::size_t output_capacity(std::size_t capacity, bool unique_source=false) {
        if (plan.syntax.relation_count==0)capacity=std::min(capacity,std::max(plan.syntax.values_rows,std::size_t{1}));
        if(!plan.syntax.expanded_grouping && plan.aggregates && !plan.grouping_count)capacity=1;
        else if(unique_source && plan.syntax.relation_count==1 && (uses_primary_key_lookup || uses_unique_key_lookup))
            capacity=std::min(capacity,std::size_t{1});
        if(plan.syntax.expanded_grouping)capacity=detail::grouping_capacity(capacity,plan.groups.size);
        if (plan.syntax.limit.specified && !plan.syntax.limit.all && !plan.syntax.limit.dynamic() &&
            (!plan.syntax.with_ties || plan.syntax.limit.value==0))
            capacity=std::min(capacity,static_cast<std::size_t>(plan.syntax.limit.value));
        return capacity;
    }
    template<std::size_t BaseTables>static consteval std::size_t output_capacity_for_base(std::size_t capacity) {
        return output_capacity(capacity,plan.tables[0]<BaseTables);
    }
    template<std::size_t Table>static consteval bool preserves_source_bound() {
        return plan.syntax.relation_count==1 && plan.tables[0]==Table && (!plan.aggregates || plan.grouping_count!=0);
    }
    static consteval std::size_t scratch_capacity(std::size_t capacity) {
        if (!needs_workspace) return 0;
        if (plan.syntax.relation_count==0) capacity=std::min(capacity,std::max(plan.syntax.values_rows,std::size_t{1}));
        if(plan.syntax.expanded_grouping)return detail::grouping_capacity(capacity,plan.groups.size);
        if (plan.syntax.with_ties || plan.distinct_count || plan.grouping_count || has_distinct_reductions) return capacity;
        if (!plan.syntax.limit.all && !plan.syntax.limit.dynamic() && !plan.syntax.offset.dynamic()) {
            const auto prefix=static_cast<std::uint64_t>(plan.syntax.limit.value)+static_cast<std::uint64_t>(plan.syntax.offset.value);
            capacity=static_cast<std::size_t>(std::min<std::uint64_t>(capacity,prefix));
        }
        return capacity;
    }
    static consteval bool owns_scalar_text(std::size_t index) {
        auto const& node=plan.syntax.scalars[index];
        if(node.kind==detail::scalar_kind::float_send)return true;
        if(detail::component_scalar(node.kind))return detail::visit_scalar_component(node.kind,
            [&]<class Component>{return Component::owns_text(plan.scalars[index].type);});
        if(detail::scalar_conversion(node.kind) && detail::text_type(plan.scalars[index].type) && !detail::text_type(plan.scalars[node.first].type) && !detail::bool_type(plan.scalars[node.first].type) && detail::scalar_text_bytes(plan.scalars[node.first].type))return true;
        if(detail::scalar_conversion(node.kind) && (node.cast_type==detail::data_type::character || plan.scalars[node.first].type==^^ctdb::internal_char))return true;
        if(node.kind==detail::scalar_kind::string_function &&
           ctdb::detail::string_owns(node.function))return true;
        if(node.kind==detail::scalar_kind::string_function &&
           node.function==ctdb::detail::string_function::pattern_substring)return owns_scalar_text(node.first);
        if(node.kind==detail::scalar_kind::sql_format || node.kind==detail::scalar_kind::quote_text || node.kind==detail::scalar_kind::number_format || node.kind==detail::scalar_kind::concatenate || detail::concat_function(node.kind))return true;
        if(node.kind==detail::scalar_kind::leaf && node.value.kind==detail::operand_kind::column)
            return ctdb::detail::owned_text_type(detail::column_type<Catalog>(plan,plan.scalars[index].source));
        if(node.kind==detail::scalar_kind::reduction) {
            auto const& bound=plan.scalars[index];
            return owns_output_text(bound.selected_reduction?plan.outputs[bound.reduction]:plan.reductions[bound.reduction]);
        }
        if(node.kind==detail::scalar_kind::values_column)
            for(std::size_t row=0;row<plan.syntax.values_rows;++row)
                if(owns_scalar_text(plan.syntax.values_cells[row*plan.syntax.values_columns+node.value.integer]))return true;
        return !detail::scalar_children_match(node,[](auto child){return !owns_scalar_text(child);},[](auto){return true;});
    }
    static consteval bool owns_output_text(detail::output_field const& output) {
        if(output.function==detail::aggregate::string_agg)return true;
        if(output.expression!=detail::max_scalar_nodes)return owns_scalar_text(output.expression);
        if(output.argument!=detail::max_scalar_nodes)return owns_scalar_text(output.argument);
        if(output.function==detail::aggregate::count)return false;
        return ctdb::detail::owned_text_type(detail::column_type<Catalog>(plan,output.source));
    }
    static consteval auto physical_text_type(std::meta::info type,std::size_t bytes,bool owns) {
        if(owns && (detail::text_type(detail::scalar_type(type)) || detail::binary_type(detail::scalar_type(type)))) {
            auto const owned=std::meta::substitute(^^ctdb::text_value,{std::meta::reflect_constant(bytes),detail::scalar_type(type)});
            return detail::nullable_type(type)?std::meta::substitute(^^std::optional,{owned}):owned;
        }
        return type;
    }
    static consteval auto physical_output_type(detail::output_field const& output) {
        return physical_text_type(detail::output_type<Catalog>(plan,output),detail::output_text_bytes<Catalog>(plan,output),owns_output_text(output));
    }
    struct result_type;
    struct internal_result;
    static constexpr bool needs_statement_date=[] {
        return std::ranges::any_of(std::span(plan.syntax.scalars).first(plan.syntax.scalar_count),[](auto const& node){return node.kind==detail::scalar_kind::current_date;});
    }();
    struct parameters;
    struct reduction_state;
    struct distinct_arguments;
    struct moment_state;
    using integer_average_state=ctdb::detail::average_state<ctdb::numeric_integer>;
    using floating_average_state=ctdb::detail::average_state<double>;
    using decimal_average_state=ctdb::detail::average_state<ctdb::decimal_value>;
    struct statistical_state {
        double count{},sum{},squared{};
        template<class Value>bool append(Value value) {
            auto const input=static_cast<double>(value.value);
            auto const next_count=count+1.0;
            if(next_count==count)return false;
            auto const next_sum=sum+input;
            auto next_squared=squared;
            if(count>0.0) {
                auto const delta=input*next_count-next_sum;
                next_squared+=delta*delta/(next_count*count);
                if(std::isinf(next_sum) || std::isinf(next_squared)) {
                    if(!std::isinf(sum) && !std::isinf(input))return false;
                    next_squared=std::numeric_limits<double>::quiet_NaN();
                }
            } else if(std::isnan(input) || std::isinf(input))
                next_squared=std::numeric_limits<double>::quiet_NaN();
            count=next_count;sum=next_sum;squared=next_squared;return true;
        }
        bool merge(statistical_state const& other) {
            if(other.count==0.0)return true;
            if(count==0.0) {*this=other;return true;}
            if(other.count==1.0)return append(ctdb::floating_value(other.sum));
            auto const n=count+other.count;
            if(n==count)return false;
            double next_sum;
            if(!ctdb::detail::add_numeric(sum,other.sum,next_sum))return false;
            auto const delta=sum/count-other.sum/other.count;
            auto const next_squared=squared+other.squared+count*other.count*delta*delta/n;
            if(std::isinf(next_squared) && !std::isinf(squared) && !std::isinf(other.squared))return false;
            count=n;sum=next_sum;squared=next_squared;return true;
        }
        template<detail::aggregate Function>std::optional<ctdb::floating_value> finish() const {
            constexpr bool sample=Function==detail::aggregate::variance_sample || Function==detail::aggregate::stddev_sample;
            if(count<=(sample?1.0:0.0))return {};
            auto const variance=squared/(count-(sample?1.0:0.0));
            if constexpr(Function==detail::aggregate::stddev_population || Function==detail::aggregate::stddev_sample)
                return ctdb::floating_value(std::sqrt(variance));
            else return ctdb::floating_value(variance);
        }
    };
    consteval {
        std::vector<std::meta::info> fields;
        for (std::size_t i = 0; i < plan.output_count; ++i) {
            const auto& output=plan.outputs[i];
            const auto type=physical_output_type(output);
            std::vector<std::meta::info> annotations{std::meta::reflect_constant(column_name{output.sql_identifier})};
            if (ctdb::detail::borrowed_payload_type(type))
                annotations.push_back(std::meta::reflect_constant(ctdb::max_bytes{
                    detail::output_text_bytes<Catalog>(plan,output)}));
            fields.push_back(std::meta::data_member_spec(type,
                {.name=output.identifier.owned(),.annotations=annotations}));
        }
        std::meta::define_aggregate(^^internal_result,fields);
        fields.resize(plan.visible_count);
        std::meta::define_aggregate(^^result_type, fields);
        fields.clear();
        for (std::size_t i = 0; i < parameter_count; ++i)
            fields.push_back(std::meta::data_member_spec(detail::parameter_type<Catalog>(plan, i),
                {.name = detail::parameter_name(i + 1).owned()}));
        if constexpr(needs_statement_date)fields.push_back(std::meta::data_member_spec(^^std::optional<ctdb::date_value>,{.name="ctdb_statement_date"}));
        std::meta::define_aggregate(^^parameters, fields);
        fields.clear();
        for(std::size_t i=0;i<plan.reduction_count;++i)
            fields.push_back(std::meta::data_member_spec(physical_output_type(plan.reductions[i]),{.name=detail::parameter_name(i+1).owned()}));
        std::meta::define_aggregate(^^reduction_state,fields);
        fields.clear();
        for(std::size_t i=0;i<distinct_reductions.size();++i) {
            auto const entry=distinct_reductions[i];
            if(!entry.owns_key)continue;
            auto const output=entry.output;
            auto const type=output.argument!=detail::max_scalar_nodes?plan.scalars[output.argument].type:
                detail::column_type<Catalog>(plan,output.source);
            fields.push_back(std::meta::data_member_spec(physical_text_type(detail::optional_scalar(type),detail::output_text_bytes<Catalog>(plan,output),owns_output_text(output)),{.name=detail::parameter_name(entry.key+1).owned()}));
        }
        std::meta::define_aggregate(^^distinct_arguments,fields);
        fields.clear();
        for(std::size_t i=0;i<moment_routes.size();++i) {
            auto const& route=moment_routes[i];
            if(route.slot==detail::max_scalar_nodes || !owns_moment(i))continue;
            auto const& output=route.output;
            auto const type=output.argument!=detail::max_scalar_nodes?plan.scalars[output.argument].type:
                detail::scalar_type(detail::column_type<Catalog>(plan,output.source));
            auto const state=[&] consteval {
                if(output.function==detail::aggregate::array_agg)return std::meta::substitute(^^ctdb::detail::array_aggregate_state,{detail::aggregate_result_type<Catalog>(output.function,type)});
                if(output.function==detail::aggregate::string_agg) {
                    auto const separator=plan.syntax.scalars[output.argument].second;
                    auto const& bound=plan.scalars[separator];
                    auto const separator_type=physical_text_type(bound.nullable?detail::optional_scalar(bound.type):bound.type,bound.text_bytes,owns_scalar_text(separator));
                    return std::meta::substitute(^^ctdb::detail::string_aggregate_state,{std::meta::reflect_constant(detail::computed_text_budget<Catalog>()),separator_type});
                }
                return detail::statistical_aggregate(output.function)?
                ((type==^^ctdb::floating_value || type==^^ctdb::real_value)?^^statistical_state:^^ctdb::detail::numeric_moments):
                (type==^^ctdb::floating_value || type==^^ctdb::real_value)?^^floating_average_state:
                type==^^ctdb::decimal_value?^^decimal_average_state:^^integer_average_state;
            }();
            fields.push_back(std::meta::data_member_spec(state,{.name=detail::parameter_name(route.slot+1).owned()}));
        }
        std::meta::define_aggregate(^^moment_state,fields);
    }
    using evaluation_type=std::conditional_t<plan.visible_count==plan.output_count,result_type,internal_result>;
    static constexpr bool has_collection_states=[] consteval {
        for(auto const& route:moment_routes)if(detail::collection_aggregate(route.output.function))return true;
        return false;
    }();
    struct collection_order {std::size_t input{};};
    struct no_collection_order {};
    struct grouping_state {std::uint16_t set{};};
    struct no_grouping_state {};
    struct reduction_row {
        [[no_unique_address]] std::conditional_t<plan.syntax.expanded_grouping,grouping_state,no_grouping_state> grouping{};
        evaluation_type result{};[[no_unique_address]] reduction_state reductions{};
        [[no_unique_address]] distinct_arguments distinct{};
        [[no_unique_address]] moment_state moments{};
        [[no_unique_address]] std::conditional_t<has_collection_states,collection_order,no_collection_order> collection{};
        constexpr decltype(auto) projected(this auto& self) {return (self.result);}
    };
    using workspace_type=std::conditional_t<plan.syntax.expanded_grouping || plan.reduction_count!=0 || has_distinct_reductions || moment_count!=0,reduction_row,evaluation_type>;
private:
    struct grouped_values {evaluation_type const& row;reduction_state const& reductions;std::int64_t count{};std::uint64_t grouping_mask=std::numeric_limits<std::uint64_t>::max();};
    template<std::size_t I>static consteval auto reduction_member() {return ctdb::detail::members<reduction_state>()[I];}
    template<std::size_t I>static consteval auto moment_member() {return ctdb::detail::members<moment_state>()[I];}
    static decltype(auto) row_result(auto& row) {
        if constexpr(plan.syntax.expanded_grouping || plan.reduction_count!=0 || has_distinct_reductions || moment_count!=0)return row.projected();else return (row);
    }
    static reduction_state const& row_reductions(workspace_type const& row) {
        if constexpr(plan.reduction_count!=0)return row.reductions;
        else {static constexpr reduction_state empty{};return empty;}
    }
    template<detail::column_handle Column> static consteval auto grouped_member() {
        for(auto const& output:std::span(plan.outputs).first(plan.output_count))
            if(output.function==detail::aggregate::none && output.expression==detail::max_scalar_nodes && output.source==Column){for(auto m:ctdb::detail::members<evaluation_type>())if(std::meta::identifier_of(m)==output.identifier.view())return m;}
        throw "ctdb SQL: ungrouped column";
    }
    template<detail::column_handle Column, class Left, class Right>
    static decltype(auto) get(Left const& left, Right const& right) {
        if constexpr(std::same_as<Left,grouped_values>)return (left.row.[:grouped_member<Column>():]);
        else {
        constexpr auto member = detail::member<Catalog>(plan, Column);
        auto const& row=[&]() -> auto const& {
            if constexpr(plan.syntax.relation_count>=2)return std::get<Column.relation>(left.rows);
            else if constexpr(Column.relation==0)return left;
            else return right;
        }();
        if constexpr(detail::null_extended(plan.syntax,Column.relation)) {
            using Value=[:detail::column_type<Catalog>(plan,Column):];
            return row?Value(row->[:member:]):Value{};
        } else if constexpr(plan.syntax.relation_count>=2)return (row->[:member:]);
        else return (row.[:member:]);
        }
    }
    template<std::size_t Index> static consteval auto param_member() {
        return std::meta::nonstatic_data_members_of(^^parameters, std::meta::access_context::current())[Index];
    }
    template<detail::bound_condition Condition> static auto const& fractional_rhs_literal() {
        using Value=[:detail::condition_type<Catalog>(plan,Condition):];
        return detail::fractional_literal<Value,SQL,Condition.syntax.right>();
    }
    template<detail::bound_condition Condition>
    static constexpr decltype(auto) literal_rhs(parameters const& params) {
        constexpr auto value = Condition.syntax.right;
        if constexpr (value.kind == detail::operand_kind::parameter) return (params.[:param_member<value.parameter>():]);
        else if constexpr (value.kind == detail::operand_kind::null_value) {
            using type=[:detail::condition_type<Catalog>(plan,Condition):];
            return std::optional<type>{};
        } else if constexpr (value.kind == detail::operand_kind::decimal) {
            using Type=[:detail::condition_type<Catalog>(plan,Condition):];
            return Type(*fractional_rhs_literal<Condition>());
        } else if constexpr (value.kind == detail::operand_kind::integer) {
            using target=[:detail::condition_type<Catalog>(plan,Condition):];
            if constexpr(std::same_as<target,ctdb::oid_value>)return target{static_cast<std::uint32_t>(value.integer)};
            else if constexpr(std::same_as<target,ctdb::decimal_value>)return ctdb::decimal_value(value.integer);
            else if constexpr(std::same_as<target,ctdb::real_value>)return ctdb::real_value(value.integer);
            else if constexpr(std::same_as<target,ctdb::floating_value>)return ctdb::floating_value(value.integer);
            else {
            using type = [:detail::integer_literal_type(value.integer):];
            return static_cast<type>(value.integer);
            }
        } else if constexpr (value.kind == detail::operand_kind::boolean) return value.integer != 0;
        else {
            static constexpr auto bytes = std::define_static_string(detail::decode_string(SQL.view(), value.begin, value.size));
            using Type=[:detail::condition_type<Catalog>(plan,Condition):];
            if constexpr(std::same_as<Type,ctdb::time_value>) {
                static constexpr auto parsed=ctdb::detail::time_input(std::string_view(bytes));
                static_assert(parsed.has_value(),"ctdb SQL: invalid TIME literal");
                return *parsed;
            }
            else if constexpr(std::same_as<Type,ctdb::date_value>) {
                static constexpr auto parsed=ctdb::detail::date_input(std::string_view(bytes),Catalog::input_date_order);
                static_assert(parsed.has_value(),"ctdb SQL: invalid DATE literal");
                return *parsed;
            }
            else if constexpr(std::same_as<Type,ctdb::timestamp_value>) {
                static constexpr auto parsed=ctdb::detail::timestamp_input(std::string_view(bytes));
                static_assert(parsed.has_value(),"ctdb SQL: invalid TIMESTAMP literal");
                return *parsed;
            }
            else if constexpr(ctdb::detail::packed_bits<Type>) {
                using Bits=ctdb::bit_string<std::max(Type::capacity,ctdb::inspect_bits(std::string_view(bytes)).count)>;
                static constexpr auto parsed=Bits::parse(std::string_view(bytes));
                if constexpr(parsed)return *parsed;else return Bits{};
            }
            else if constexpr(ctdb::detail::fixed_scalar<Type>) {
                static constexpr auto parsed=ctdb::detail::text_input<Type>(std::string_view(bytes));
                // Checked execution rejects invalid input before publication.
                if constexpr(parsed)return *parsed;
                else return Type{};
            }
            else if constexpr(detail::fractional_type(^^Type))return Type(*fractional_rhs_literal<Condition>());
            else if constexpr(std::same_as<Type,ctdb::name_view> && !detail::pattern_comparison(Condition.syntax.op))return ctdb::name_view(std::string_view(bytes));
            else if constexpr(std::same_as<Type,ctdb::character_view> && !detail::pattern_comparison(Condition.syntax.op))return ctdb::character_view(std::string_view(bytes));
            else return std::string_view(bytes);
        }
    }
    template<detail::bound_condition Condition, class Left, class Right>
    static decltype(auto) rhs(Left const& left, Right const& right, parameters const& params) {
        if constexpr (detail::unary_comparison(Condition.syntax.op)) return false;
        else if constexpr (Condition.syntax.right.kind == detail::operand_kind::expression)return scalar_value<Condition.syntax.right.begin>(left,right,params);
        else if constexpr (Condition.syntax.right.kind == detail::operand_kind::column) {
            if constexpr(std::same_as<Left,grouped_values> && Condition.syntax.having)return result_value<Condition.right_output>(left.row,left.count);
            else return get<Condition.right>(left, right);
        }
        else return literal_rhs<Condition>(params);
    }
    template<detail::bound_condition Condition,class Left,class Right>
    static decltype(auto) lhs(Left const& left,Right const& right,parameters const& params) {
        if constexpr(Condition.syntax.left.expression!=detail::max_scalar_nodes)return scalar_value<Condition.syntax.left.expression>(left,right,params);
        else if constexpr(std::same_as<Left,grouped_values> && Condition.syntax.having)return result_value<Condition.left_output>(left.row,left.count);
        else return get<Condition.left>(left,right);
    }
    template<detail::name Name> static consteval auto result_member() {
        for (auto member : ctdb::detail::members<evaluation_type>())
            if (std::meta::identifier_of(member) == Name.view()) return member;
        throw "ctdb SQL: result member missing";
    }
    template<detail::bound_condition Condition, class Left, class Right>
    static bool compare_condition(Left const& left, Right const& right,ctdb::detail::like_escape escape=Condition.escape) {
        if constexpr(Condition.syntax.op==detail::comparison::regular) {
            if constexpr(Condition.syntax.right.kind==detail::operand_kind::string) {
                static constexpr auto program=ctdb::detail::compile_regular_literal(detail::decode_string(SQL.view(),Condition.syntax.right.begin,Condition.syntax.right.size));
                static constexpr auto view=ctdb::detail::static_similar_view(program);
                return ctdb::detail::match_similar(ctdb::detail::raw_text(left),view);
            } else {
                auto const program=ctdb::detail::compile_regular(std::string_view(right));
                return program && ctdb::detail::match_similar(ctdb::detail::raw_text(left),ctdb::detail::view_similar(*program));
            }
        } else if constexpr(Condition.syntax.op==detail::comparison::similar) {
            if constexpr(Condition.syntax.right.kind==detail::operand_kind::string && !detail::dynamic_escape(Condition.syntax)) {
                static constexpr auto pattern=std::define_static_string(detail::decode_string(SQL.view(),Condition.syntax.right.begin,Condition.syntax.right.size));
                if constexpr(ctdb::detail::similar_like_pattern(pattern,Condition.escape)) {
                    static constexpr auto tokens=std::define_static_array(ctdb::detail::compile_like_pattern<false>(pattern,Condition.escape));
                    return ctdb::detail::match_like<false>(ctdb::detail::raw_text(left),ctdb::detail::compiled_like_pattern{tokens});
                } else {
                    static constexpr auto compiled=ctdb::detail::compile_similar_literal(
                        detail::decode_string(SQL.view(),Condition.syntax.right.begin,Condition.syntax.right.size),Condition.escape);
                    static constexpr auto program=ctdb::detail::static_similar_view(compiled);
                    return ctdb::detail::match_similar(ctdb::detail::raw_text(left),program);
                }
            } else {
                status valid;
                return similar_predicate<false>(left,right,escape,valid)==detail::truth::yes;
            }
        } else if constexpr (detail::pattern_comparison(Condition.syntax.op)) {
            constexpr bool insensitive=Condition.syntax.op==detail::comparison::ilike;
            if constexpr (Condition.syntax.right.kind==detail::operand_kind::string && !detail::dynamic_escape(Condition.syntax)) {
                static constexpr auto tokens=std::define_static_array(ctdb::detail::compile_like_pattern<insensitive>(
                    detail::decode_string(SQL.view(),Condition.syntax.right.begin,Condition.syntax.right.size),Condition.escape));
                return ctdb::detail::match_like<insensitive>(ctdb::detail::raw_text(left),ctdb::detail::compiled_like_pattern{tokens});
            } else return ctdb::detail::like_match<insensitive>(ctdb::detail::raw_text(left),std::string_view(right),escape);
        } else return detail::compare<Condition.syntax.op>(left, right);
    }
    template<detail::bound_condition Condition, class Left, class Right>
    static detail::truth predicate_value(Left const& left, Right const& right,ctdb::detail::like_escape escape=Condition.escape) {
        constexpr auto op=Condition.syntax.op;
        if constexpr (op==detail::comparison::is_null || op==detail::comparison::is_unknown)
            return detail::as_truth(!detail::present(left));
        else if constexpr (op==detail::comparison::is_true || op==detail::comparison::is_false)
            return detail::as_truth(detail::present(left) && detail::unbox(left)==(op==detail::comparison::is_true));
        else if constexpr (op==detail::comparison::is_distinct) {
            if (!detail::present(left) || !detail::present(right))
                return detail::as_truth(detail::present(left)!=detail::present(right));
            return detail::as_truth(detail::compare<detail::comparison::not_equal>(detail::unbox(left),detail::unbox(right)));
        } else {
            if (!detail::present(left) || !detail::present(right)) return detail::truth::unknown;
            return detail::as_truth(compare_condition<Condition>(detail::unbox(left),detail::unbox(right),escape));
        }
    }
    static status validate_patterns(parameters const& params) {
        template for (constexpr auto condition : std::define_static_array(std::span(plan.conditions.data(), plan.syntax.condition_count))) {
            if constexpr(condition.syntax.right.kind==detail::operand_kind::string && detail::condition_type<Catalog>(plan,condition)==^^ctdb::name_view) {
                static constexpr auto text=std::define_static_string(detail::decode_string(SQL.view(),condition.syntax.right.begin,condition.syntax.right.size));
                if constexpr(!ctdb::detail::valid_utf8(std::string_view(text)))return std::unexpected(error::invalid_text_encoding);
            } else if constexpr((condition.syntax.right.kind==detail::operand_kind::string || condition.syntax.right.kind==detail::operand_kind::bits) && ctdb::detail::bit_type(detail::condition_type<Catalog>(plan,condition))) {
                static constexpr std::string_view input=std::define_static_string(detail::decode_string(SQL.view(),condition.syntax.right.begin,condition.syntax.right.size));
                using Value=ctdb::bit_string<std::max(ctdb::detail::bit_capacity(detail::condition_type<Catalog>(plan,condition)),ctdb::inspect_bits(input).count)>;
                static constexpr auto parsed=Value::parse(input);
                if constexpr(!parsed)return std::unexpected(ctdb::detail::bit_failure(parsed.error()));
            } else if constexpr(condition.syntax.right.kind==detail::operand_kind::string && ctdb::detail::fixed_scalar_type(detail::condition_type<Catalog>(plan,condition))) {
                using Value=[:detail::condition_type<Catalog>(plan,condition):];
                static constexpr auto parsed=ctdb::detail::text_input<Value>(detail::decode_string(SQL.view(),condition.syntax.right.begin,condition.syntax.right.size));
                if constexpr(!parsed)return std::unexpected(parsed.error());
            } else if constexpr((condition.syntax.right.kind==detail::operand_kind::string || condition.syntax.right.kind==detail::operand_kind::decimal) &&
                                detail::fractional_type(detail::condition_type<Catalog>(plan,condition))) {
                auto const& parsed=fractional_rhs_literal<condition>();
                if(!parsed)return std::unexpected(parsed.error());
            }
            if constexpr(condition.syntax.right.kind==detail::operand_kind::expression) {
                constexpr auto node=plan.syntax.scalars[condition.syntax.right.begin];
                if constexpr(node.kind==detail::scalar_kind::leaf && node.value.kind==detail::operand_kind::decimal) {
                    if constexpr(detail::fractional_type(detail::condition_type<Catalog>(plan,condition))) {
                        using Value=[:detail::condition_type<Catalog>(plan,condition):];
                        auto const& parsed=detail::fractional_literal<Value,SQL,node.value>();
                        if(!parsed)return std::unexpected(parsed.error());
                    }
                }
            }
            if constexpr (detail::pattern_comparison(condition.syntax.op) &&
                          condition.syntax.right.kind == detail::operand_kind::parameter && !condition.syntax.scalar_condition && !detail::dynamic_escape(condition.syntax)) {
                auto const& pattern=literal_rhs<condition>(params);
                if (detail::present(pattern)) {
                    if constexpr(condition.syntax.op==detail::comparison::regular) {
                        auto const program=ctdb::detail::compile_regular(detail::unbox(pattern));
                        if(!program)return std::unexpected(program.error());
                    } else if constexpr(condition.syntax.op==detail::comparison::similar) {
                        auto const valid=ctdb::detail::validate_similar(detail::unbox(pattern),condition.escape);
                        if(!valid)return valid;
                    } else {
                        auto const valid=ctdb::detail::validate_pattern(detail::unbox(pattern),condition.escape);
                        if(!valid)return valid;
                    }
                }
            }
        }
        return {};
    }
    static consteval auto text_relations() {
        std::vector<std::size_t> result;
        for (auto const column:std::span(plan.text_columns.data(),plan.text_column_count))
            if (!std::ranges::contains(result,column.relation)) result.push_back(column.relation);
        return result;
    }
    template<class Database> static status validate_text_inputs(Database const& db, parameters const& params) {
        template for (constexpr auto relation:std::define_static_array(text_relations())) {
            auto const& table=std::get<plan.tables[relation]>(db.tables);
            auto validate=[](auto const& row) {
                template for (constexpr auto column:std::define_static_array(std::span(plan.text_columns.data(),plan.text_column_count))) {
                    if constexpr (column.relation==relation) {
                        auto const& value=row.[:detail::member<Catalog>(plan,column):];
                        if (detail::present(value) && !ctdb::detail::valid_utf8(detail::unbox(value))) return false;
                    }
                }
                return true;
            };
            bool const valid=[&] {
                if constexpr (relation==0) return visit_left(table,params,validate);
                else return table.for_each_while(validate);
            }();
            if (!valid) return std::unexpected(error::invalid_text_encoding);
        }
        return {};
    }
    template<std::size_t Node, class Leaf>
    static detail::truth evaluate_tree(Leaf const& leaf) {
        constexpr auto node = plan.syntax.boolean_nodes[Node];
        using enum detail::truth;
        if constexpr (node.kind == detail::boolean_kind::constant) return static_cast<detail::truth>(node.left);
        else if constexpr (node.kind == detail::boolean_kind::negation)
            return detail::negate(evaluate_tree<node.left>(leaf));
        else if constexpr (node.kind == detail::boolean_kind::conjunction) {
            auto const left = evaluate_tree<node.left>(leaf);
            if (left == no) return no;
            auto const right = evaluate_tree<node.right>(leaf);
            return left == yes || right == no ? right : unknown;
        } else if constexpr (node.kind == detail::boolean_kind::disjunction) {
            auto const left = evaluate_tree<node.left>(leaf);
            if (left == yes) return yes;
            auto const right = evaluate_tree<node.right>(leaf);
            return left == no || right == yes ? right : unknown;
        } else return leaf.template operator()<node.left>();
    }
    template<std::size_t Node, class Left, class Right>
    static detail::truth evaluate_truth(Left const& left, Right const& right, parameters const& params) {
        return evaluate_tree<Node>([&]<std::size_t Index> {
            constexpr auto condition = plan.conditions[Index];
            status valid;
            return evaluated_predicate<condition,false>(lhs<condition>(left,right,params),rhs<condition>(left,right,params),left,right,params,valid);
        });
    }
    template<std::size_t Node,class Left,class Right>
    static bool evaluate(Left const& left,Right const& right,parameters const& params) {
        return evaluate_truth<Node>(left,right,params)==detail::truth::yes;
    }
    template<class Left, class Right>
    static bool matches(Left const& left, Right const& right, parameters const& params) {
        if constexpr (plan.syntax.where_root == detail::max_boolean_nodes) return true;
        else return evaluate<plan.syntax.where_root>(left, right, params);
    }
    template<std::size_t Index>
    static decltype(auto) result_value(evaluation_type const& row, std::int64_t count) {
        if constexpr (Index == detail::max_columns) return count;
        else return (row.[:result_member<plan.outputs[Index].identifier>():]);
    }
    template<detail::scalar_kind Kind,class T> static bool arithmetic_value(T const& a,T const& b,T& result) {
        if constexpr(Kind==detail::scalar_kind::add && !std::same_as<T,ctdb::money_value>)return ctdb::detail::add_numeric(a,b,result);
        else if constexpr(std::same_as<T,ctdb::floating_value> || std::same_as<T,ctdb::real_value>) {
            using Float=decltype(a.value);
            Float value{};
            if constexpr(Kind==detail::scalar_kind::subtract)value=a.value-b.value;
            else if constexpr(Kind==detail::scalar_kind::multiply)value=a.value*b.value;
            else if constexpr(Kind==detail::scalar_kind::divide)value=a.value/b.value;
            else static_assert(false,"ctdb SQL: unsupported FLOAT8 arithmetic");
            if(std::isfinite(a.value) && std::isfinite(b.value) && !std::isfinite(value))return false;
            if constexpr(Kind==detail::scalar_kind::multiply || Kind==detail::scalar_kind::divide)
                if(value==0 && a.value!=0 && b.value!=0 && std::isfinite(a.value) && std::isfinite(b.value))return false;
            result=T(value);return true;
        } else if constexpr(std::same_as<T,ctdb::decimal_value>) {
            if constexpr(Kind==detail::scalar_kind::subtract)return T::subtract(a,b,result);
            else if constexpr(Kind==detail::scalar_kind::multiply)return T::multiply(a,b,result);
            else if constexpr(Kind==detail::scalar_kind::divide || Kind==detail::scalar_kind::integral_quotient) {
                auto quotient=[&] {
                    if constexpr(Kind==detail::scalar_kind::divide)return T::divide(a,b);
                    else return T::integral_quotient(a,b);
                }();
                if(!quotient)return false;
                result=*quotient;return true;
            }
            else if constexpr(Kind==detail::scalar_kind::remainder)return T::modulo(a,b,result);
            else static_assert(false,"ctdb SQL: unsupported NUMERIC arithmetic");
        } else if constexpr(std::same_as<T,ctdb::numeric_integer> && Kind==detail::scalar_kind::remainder) {
            return T::remainder(a,b,result);
        } else if constexpr(detail::division(Kind)) {
            static_assert(std::integral<T>);
            if(b==0)return false;
            // Both expressions would otherwise invoke signed-overflow UB.
            if constexpr(std::signed_integral<T>)
                if(a==std::numeric_limits<T>::min() && b==T{-1}) {
                    if constexpr(Kind==detail::scalar_kind::divide)return false;
                    else {result=0;return true;}
                }
            if constexpr(Kind==detail::scalar_kind::divide)result=a/b;
            else result=a%b;
            return true;
        } else if constexpr(std::same_as<T,ctdb::numeric_integer>) {
            if constexpr(Kind==detail::scalar_kind::subtract)return T::subtract(a,b,result);
            else return T::multiply(a,b,result);
        } else
        if constexpr(std::same_as<T,ctdb::money_value>) {
            std::int64_t cents{};auto const overflow=ckd_sub(&cents,a.cents,b.cents);result={cents};return !overflow;
        } else if constexpr(Kind==detail::scalar_kind::add)return !ckd_add(&result,a,b);
        else if constexpr(Kind==detail::scalar_kind::subtract)return !ckd_sub(&result,a,b);
        else return !ckd_mul(&result,a,b);
    }
    template<class Target,class Value> static constexpr Target scalar_cast(Value const& value) {
        if constexpr(ctdb::detail::nullable_type(^^Target)) {
            if(!detail::present(value))return std::nullopt;
            return static_cast<ctdb::detail::scalar_t<Target>>(detail::unbox(value));
        } else return static_cast<Target>(detail::unbox(value));
    }
    template<class Target,class Value>static constexpr std::expected<Target,error> checked_scalar_cast(Value const& value) {
        using Scalar=ctdb::detail::scalar_t<Target>;
        if(!detail::present(value)) {
            if constexpr(ctdb::detail::nullable_type(^^Target))return Target{};
            else return std::unexpected(error::not_null_violation);
        }
        if constexpr(detail::fractional_type(^^Scalar)) {
            return ctdb::detail::fractional_cast<Scalar>(detail::unbox(value))
                .transform([](auto const& converted){return Target(converted);})
                .transform_error([](auto){return error::numeric_overflow;});
        } else return scalar_cast<Target>(value);
    }
    template<std::size_t Index>static consteval std::size_t grouped_scalar() {
        for(std::size_t field=0;field<plan.output_count;++field) {
            auto const& output=plan.outputs[field];
            if(output_grouping_key(output)!=detail::max_columns && output.expression!=detail::max_scalar_nodes &&
                detail::same_scalar<Catalog>(plan,Index,output.expression,SQL.view()))return field;
        }
        return detail::max_columns;
    }
    template<std::size_t Index> using scalar_result=[:physical_text_type(plan.scalars[Index].nullable
        ? std::meta::substitute(^^std::optional,{plan.scalars[Index].type}) : plan.scalars[Index].type,plan.scalars[Index].text_bytes,owns_scalar_text(Index)):];
    template<std::size_t Index,bool Checked,class Result,class Left,class Right,class Input>
    static std::expected<Result,error> evaluate_case_branch(Left const& left,Right const& right,parameters const& params,Input const& input) {
        static constexpr auto node=plan.syntax.scalars[Index];
        if constexpr(node.kind!=detail::scalar_kind::case_branch)
            return evaluate_scalar<Index,Checked>(left,right,params).and_then([](auto const& value){return checked_scalar_cast<Result>(value);});
        else return evaluate_scalar<node.third,Checked>(left,right,params).and_then([&](auto const& match) -> std::expected<Result,error> {
            if(detail::present(input) && detail::present(match) && detail::unbox(input)==detail::unbox(match))
                return evaluate_scalar<node.first,Checked>(left,right,params).and_then([](auto const& value){return checked_scalar_cast<Result>(value);});
            return evaluate_case_branch<node.second,Checked,Result>(left,right,params,input);
        });
    }
    template<std::size_t Index,bool Checked,class Left,class Right>
    static auto evaluate_integer_function(Left const& left,Right const& right,parameters const& params)
        -> std::expected<scalar_result<Index>,error> {
        static constexpr auto node=plan.syntax.scalars[Index];static constexpr auto bound=plan.scalars[Index];
        using Scalar=[:bound.type:];using Result=scalar_result<Index>;
        return evaluate_scalar<node.first,Checked>(left,right,params).and_then([&](auto const& first) -> std::expected<Result,error> {
            auto apply=[&](auto const& second) -> std::expected<Result,error> {
                if constexpr(bound.nullable)if(!detail::present(first) || !detail::present(second))return Result{};
                auto const a=static_cast<Scalar>(detail::unbox(first));
                auto const b=[&] {
                    if constexpr(ctdb::detail::integer_shift(node.operation))return static_cast<std::int32_t>(detail::unbox(second));
                    else return static_cast<Scalar>(detail::unbox(second));
                }();
                if constexpr(ctdb::detail::packed_bits<Scalar>)return ctdb::detail::bit_operator<node.operation>(a,b).transform([](auto value){return Result(value);});
                else if constexpr(ctdb::detail::mac_scalar_type(bound.type)) {
                    if constexpr(node.operation==ctdb::detail::integer_operation::bit_not)return Result(~a);
                    else if constexpr(node.operation==ctdb::detail::integer_operation::bit_and)return Result(a&b);
                    else return Result(a|b);
                } else return ctdb::detail::integer_value<node.operation>(a,b).transform([](auto value){return Result(value);});
            };
            if constexpr(ctdb::detail::integer_unary(node.operation))return apply(Scalar{});
            else return evaluate_scalar<node.second,Checked>(left,right,params).and_then(apply);
        });
    }
    template<std::size_t Index,bool Checked>
    static auto evaluate_pattern_capture(std::string_view value,std::string_view pattern,std::string_view escape_text)
        -> std::expected<std::optional<std::string_view>,error> {
        static constexpr auto node=plan.syntax.scalars[Index];
        using Capture=std::expected<std::optional<std::string_view>,error>;
        if constexpr(Checked)if(!ctdb::detail::valid_utf8(value))return Capture(std::unexpected(error::invalid_text_encoding));
        static constexpr auto literal=detail::literal_capture_pattern(plan.syntax,node,SQL.view());
        if constexpr(literal.has_value()) {
            if constexpr(ctdb::detail::similar_like_pattern(literal->text,literal->escape)) {
                static constexpr auto tokens=std::define_static_array(ctdb::detail::compile_like_pattern<false>(literal->text,literal->escape));
                return Capture(ctdb::detail::match_like<false>(value,ctdb::detail::compiled_like_pattern{tokens})?std::optional(value):std::nullopt);
            } else {
                static constexpr auto compiled=ctdb::detail::compile_similar_literal(literal->text,literal->escape,true);
                static constexpr auto program=ctdb::detail::static_similar_view(compiled);
                return Capture(ctdb::detail::capture_similar(value,program));
            }
        } else {
            auto const escape=ctdb::detail::parse_like_escape(escape_text);
            if(!escape)return Capture(std::unexpected(escape.error()));
            return ctdb::detail::capture_similar_pattern(value,pattern,*escape);
        }
    }
    template<std::size_t Index,bool Checked>
    static auto evaluate_string_result(auto const& first,auto const& second,auto const& third,auto const& fourth)
        -> std::expected<scalar_result<Index>,error> {
        static constexpr auto node=plan.syntax.scalars[Index];static constexpr auto bound=plan.scalars[Index];
        using Result=scalar_result<Index>;
        if constexpr(bound.nullable)if(!detail::present(first) || !detail::present(second) || !detail::present(third) || !detail::present(fourth))return Result{};
        if constexpr(ctdb::detail::bit_type(plan.scalars[node.first].type)) {
            using Scalar=[:bound.type:];
            auto const other=[&] {if constexpr(ctdb::detail::packed_bits<decltype(detail::unbox(second))>)return detail::unbox(second).view();else return ctdb::bit_span{};}();
            ctdb::detail::bit_slice_counts counts;
            std::int32_t replacement{};
            if constexpr(node.function==ctdb::detail::string_function::substring || node.function==ctdb::detail::string_function::get_bit || node.function==ctdb::detail::string_function::set_bit)counts.start=static_cast<std::int32_t>(detail::unbox(second));
            if constexpr(node.function==ctdb::detail::string_function::substring && node.third!=detail::max_scalar_nodes)counts.extent=static_cast<std::int32_t>(detail::unbox(third));
            if constexpr(node.function==ctdb::detail::string_function::set_bit)replacement=static_cast<std::int32_t>(detail::unbox(third));
            if constexpr(node.function==ctdb::detail::string_function::overlay) {
                counts.start=static_cast<std::int32_t>(detail::unbox(third));
                if constexpr(node.fourth!=detail::max_scalar_nodes)counts.extent=static_cast<std::int32_t>(detail::unbox(fourth));
            }
            return ctdb::detail::bit_string_value<node.function,Scalar>(detail::unbox(first).view(),other,counts,replacement).transform([](auto const& value){return Result(value);});
        } else {
        auto const value=[&] {
            if constexpr(node.function==ctdb::detail::string_function::octet_length)return ctdb::detail::raw_text(detail::unbox(first));
            else return std::string_view(detail::unbox(first));
        }();
        auto const result=[&] {
            if constexpr(node.function==ctdb::detail::string_function::pattern_substring) {
                return evaluate_pattern_capture<Index,Checked>(value,std::string_view(detail::unbox(second)),std::string_view(detail::unbox(third)));
            } else if constexpr(ctdb::detail::string_owns(node.function)) {
                ctdb::detail::string_edit_arguments args{.value=value};
                if constexpr(node.function==ctdb::detail::string_function::overlay) {
                    args.other=std::string_view(detail::unbox(second));args.count=static_cast<std::int32_t>(detail::unbox(third));
                    if constexpr(node.fourth!=detail::max_scalar_nodes)args.extent=static_cast<std::int32_t>(detail::unbox(fourth));
                } else if constexpr(node.function==ctdb::detail::string_function::repeat || ctdb::detail::string_padding(node.function)) {
                    args.count=static_cast<std::int32_t>(detail::unbox(second));
                    if constexpr(ctdb::detail::string_padding(node.function)) {
                        if constexpr(node.third==detail::max_scalar_nodes)args.other=" ";
                        else args.other=std::string_view(detail::unbox(third));
                    }
                } else if constexpr(node.function==ctdb::detail::string_function::replace || node.function==ctdb::detail::string_function::translate) {
                    args.other=std::string_view(detail::unbox(second));args.replacement=std::string_view(detail::unbox(third));
                }
                return ctdb::detail::edit_string<node.function,bound.text_bytes,Checked>(args);
            } else if constexpr(ctdb::detail::string_slice(node.function)) {
                std::optional<std::int32_t> extent;
                if constexpr(node.third!=detail::max_scalar_nodes)extent=static_cast<std::int32_t>(detail::unbox(third));
                return ctdb::detail::string_value<node.function,Checked>(value,{},static_cast<std::int32_t>(detail::unbox(second)),extent);
            } else return ctdb::detail::string_value<node.function,Checked>(value,std::string_view(detail::unbox(second)),static_cast<std::int32_t>(detail::unbox(third)));
        }();
        return result.transform([](auto const& output){return Result(output);});
        }
    }
    template<std::size_t Index,bool Checked,class Left,class Right>
    static auto evaluate_string_function(Left const& left,Right const& right,parameters const& params)
        -> std::expected<scalar_result<Index>,error> {
        static constexpr auto node=plan.syntax.scalars[Index];using Result=scalar_result<Index>;
        return evaluate_scalar<node.first,Checked>(left,right,params).and_then([&](auto const& first) -> std::expected<Result,error> {
            auto next=[&](auto const& second) -> std::expected<Result,error> {
                auto final=[&](auto const& third) -> std::expected<Result,error> {
                    if constexpr(node.fourth==detail::max_scalar_nodes)return evaluate_string_result<Index,Checked>(first,second,third,std::int32_t{0});
                    else return evaluate_scalar<node.fourth,Checked>(left,right,params).and_then([&](auto const& fourth){return evaluate_string_result<Index,Checked>(first,second,third,fourth);});
                };
                if constexpr(node.third==detail::max_scalar_nodes)return final(std::int32_t{0});
                else return evaluate_scalar<node.third,Checked>(left,right,params).and_then(final);
            };
            if constexpr(node.second==detail::max_scalar_nodes)return next(std::string_view(" "));
            else return evaluate_scalar<node.second,Checked>(left,right,params).and_then(next);
        });
    }
    template<std::size_t Index,bool Checked,class Left,class Right>
    static auto evaluate_conversion(Left const& left,Right const& right,parameters const& params)
        -> std::expected<scalar_result<Index>,error> {
        static constexpr auto node=plan.syntax.scalars[Index];static constexpr auto bound=plan.scalars[Index];
        using Scalar=[:bound.type:];using Result=scalar_result<Index>;
        return evaluate_scalar<node.first,Checked>(left,right,params).and_then([](auto const& child) -> std::expected<Result,error> {
            if constexpr(bound.nullable)if(!detail::present(child))return Result{};
            if constexpr(ctdb::detail::packed_bits<Scalar>) {
                if constexpr(ctdb::detail::bit_type(plan.scalars[node.first].type))return ctdb::detail::bit_cast_value<Scalar>(detail::unbox(child).view(),node.kind==detail::scalar_kind::cast).transform([](auto value){return Result(value);});
                else return ctdb::detail::bit_input_value<Scalar>(std::string_view(detail::unbox(child)),node.kind==detail::scalar_kind::cast && (node.cast_width || !Scalar::varying)).transform([](auto value){return Result(value);});
            } else if constexpr(std::signed_integral<Scalar> && ctdb::detail::bit_type(plan.scalars[node.first].type)) {
                auto const bits=detail::unbox(child).view();
                if(bits.size>sizeof(Scalar)*8)return std::unexpected(error::numeric_overflow);
                std::make_unsigned_t<Scalar> value{};
                for(std::size_t i=0;i<bits.size;++i)value=(value<<1)|bits[i];
                return Result(std::bit_cast<Scalar>(value));
            } else if constexpr(!detail::text_type(bound.type) && (ctdb::detail::fixed_scalar<Scalar> || ctdb::detail::fixed_scalar_type(plan.scalars[node.first].type))) {
                return ctdb::detail::fixed_scalar_cast<Scalar>(detail::unbox(child))
                    .transform([](auto value){return Result(value);});
            } else if constexpr(std::same_as<Scalar,ctdb::date_value>) {
                if constexpr(plan.scalars[node.first].type==^^ctdb::date_value)return Result(detail::unbox(child));
                else return ctdb::detail::date_input(static_cast<std::string_view>(detail::unbox(child)),Catalog::input_date_order)
                    .transform([](ctdb::date_value value){return Result(value);});
            } else if constexpr(std::same_as<Scalar,ctdb::timestamp_value>) {
                if constexpr(plan.scalars[node.first].type==^^ctdb::timestamp_value) {
                    auto const value=detail::unbox(child);
                    if(!ctdb::valid_timestamp(value))return std::unexpected(error::datetime_overflow);
                    auto const rounded=ctdb::round_timestamp(value,node.cast_width?node.cast_width-1:6);
                    if(!ctdb::valid_timestamp(rounded))return std::unexpected(error::datetime_overflow);
                    return Result(rounded);
                }
                else return ctdb::detail::timestamp_input(static_cast<std::string_view>(detail::unbox(child)),node.cast_width?node.cast_width-1:6)
                    .transform([](ctdb::timestamp_value value){return Result(value);});
            } else if constexpr(std::same_as<Scalar,ctdb::time_value>) {
                if constexpr(plan.scalars[node.first].type==^^ctdb::time_value)
                    return Result(ctdb::round_time(detail::unbox(child),node.cast_width?node.cast_width-1:6));
                else return ctdb::detail::time_input(static_cast<std::string_view>(detail::unbox(child)),node.cast_width?node.cast_width-1:6)
                    .transform([](ctdb::time_value value){return Result(value);});
            } else if constexpr(!detail::text_type(bound.type) && (detail::fractional_type(bound.type) || detail::fractional_type(plan.scalars[node.first].type))) {
                if constexpr(bound.type==plan.scalars[node.first].type)return scalar_cast<Result>(child);
                else {
                auto const converted=[&] {
                    auto const& value=detail::unbox(child);
                    if constexpr(detail::text_type(plan.scalars[node.first].type))return ctdb::detail::fractional_cast<Scalar>(ctdb::detail::trim_input(static_cast<std::string_view>(value)));
                    else return ctdb::detail::fractional_cast<Scalar>(value);
                }();
                return converted.transform_error([](std::errc failure){return failure==std::errc::result_out_of_range?error::numeric_overflow:error::invalid_text_representation;})
                    .transform([](Scalar const& value){return Result(value);});
                }
            } else
            if constexpr(std::same_as<Scalar,ctdb::internal_char>) {
                if constexpr(plan.scalars[node.first].type==^^ctdb::internal_char)return Result(detail::unbox(child));
                else return Result(ctdb::detail::internal_char_input(static_cast<std::string_view>(detail::unbox(child))));
            } else if constexpr(detail::text_type(bound.type)) {
                auto const encoded=[&] {
                    if constexpr(detail::text_type(plan.scalars[node.first].type))return std::expected<std::string_view,error>(std::string_view{});
                    else return ctdb::detail::scalar_text_value(detail::unbox(child));
                }();
                if(!encoded)return std::unexpected(encoded.error());
                auto const text=[&] {
                    if constexpr(node.kind==detail::scalar_kind::coercion && node.cast_type==detail::data_type::character && detail::text_type(plan.scalars[node.first].type))
                        return ctdb::detail::raw_text(detail::unbox(child));
                    else if constexpr(detail::text_type(plan.scalars[node.first].type))return static_cast<std::string_view>(detail::unbox(child));
                    else return std::string_view(*encoded);
                }();
                if constexpr(Checked && (node.cast_type==detail::data_type::name_type || node.cast_type==detail::data_type::varchar || node.cast_type==detail::data_type::character))
                    if(!ctdb::detail::valid_utf8(text))return std::unexpected(error::invalid_text_encoding);
                if constexpr(node.cast_type==detail::data_type::character) {
                    auto const prefix=node.cast_width?text.substr(0,ctdb::detail::utf8_offset(text,node.cast_width)):text;
                    auto const normalized=ctdb::detail::normalize_character(prefix,node.cast_width,bound.text_bytes);
                    if(!normalized)return std::unexpected(normalized.error());
                    ctdb::text_value<bound.text_bytes,ctdb::character_view> result;
                    auto const end=std::ranges::copy(normalized->prefix,result.bytes.begin()).out;
                    std::ranges::fill(std::span(end,normalized->padding),' ');
                    result.length=normalized->prefix.size()+normalized->padding;
                    return Result(result);
                } else if constexpr(node.cast_width) {
                    return Result(Scalar(text.substr(0,ctdb::detail::utf8_offset(text,node.cast_width))));
                } else return Result(Scalar(text));
            }
            else if constexpr(detail::text_type(plan.scalars[node.first].type)) {
                constexpr auto source=plan.syntax.scalars[node.first];
                auto const parsed=[&] {
                    if constexpr(source.kind==detail::scalar_kind::leaf && source.value.kind==detail::operand_kind::string) {
                        static constexpr auto literal=ctdb::detail::text_input<Scalar>(detail::decode_string(SQL.view(),source.value.begin,source.value.size));
                        return literal;
                    } else return ctdb::detail::text_input<Scalar>(static_cast<std::string_view>(detail::unbox(child)));
                }();
                return parsed.transform([](auto value){return Result(value);});
            }
            else {
            auto const value=detail::unbox(child);
            if constexpr(!std::same_as<Scalar,bool> && !std::same_as<std::remove_cvref_t<decltype(value)>,bool>)
                if constexpr(Checked)if(!std::in_range<Scalar>(value))return std::unexpected(error::numeric_overflow);
            return Result(static_cast<Scalar>(value));
            }
        });
    }
    // Conversion buffers live through the consumer; borrowed text stays borrowed.
    static status with_output_text(auto const& value,auto&& consume) {
        if(!detail::present(value))return consume(std::optional<std::string_view>{});
        auto const text=ctdb::detail::scalar_text_value<ctdb::detail::scalar_text_style::output>(detail::unbox(value));
        if(!text)return std::unexpected(text.error());
        return consume(std::optional<std::string_view>(std::string_view(*text)));
    }
    static auto format_width(auto const& value)->std::expected<std::int32_t,error> {
        using Value=std::remove_cvref_t<decltype(detail::unbox(value))>;
        if constexpr(std::signed_integral<Value>) {
            if(!detail::present(value))return 0;
            auto const width=detail::unbox(value);
            if(!std::in_range<std::int32_t>(width))return std::unexpected(error::numeric_overflow);
            return static_cast<std::int32_t>(width);
        }
        std::int32_t width{};
        auto const result=with_output_text(value,[&](std::optional<std::string_view> text)->status {
            if(!text)return {};
            auto const parsed=ctdb::detail::integer_input<std::int32_t>(*text);
            if(!parsed)return std::unexpected(parsed.error());
            width=*parsed;return {};
        });
        if(!result)return std::unexpected(result.error());
        return width;
    }
    template<std::size_t Index,bool Checked,class Left,class Right>
    static auto evaluate_array_literal(Left const& left,Right const& right,parameters const& params)
        ->std::expected<scalar_result<Index>,error> {
        static constexpr auto node=plan.syntax.scalars[Index];
        using Result=scalar_result<Index>;using Array=[:plan.scalars[Index].type:];using Element=Array::element_type;
        if constexpr(node.array_null)return Result{};
        else {
            Array result;status valid;
            template for(constexpr auto child:std::define_static_array([] consteval {
                std::vector<std::size_t> children;
                for(auto arg=node.first;arg!=detail::max_scalar_nodes;arg=plan.syntax.scalars[arg].second)children.push_back(plan.syntax.scalars[arg].first);
                return children;
            }())) {
                auto const value=evaluate_scalar<child,Checked>(left,right,params);
                if(!value)return std::unexpected(value.error());
                if(!detail::present(*value))valid=result.template append<Checked>(std::nullopt);
                else if constexpr(detail::fractional_type(^^Element)) {
                    auto const converted=ctdb::detail::fractional_cast<Element>(detail::unbox(*value));
                    if(!converted)return std::unexpected(error::numeric_overflow);
                    valid=result.template append<Checked>(*converted);
                } else valid=result.template append<Checked>(static_cast<Element>(detail::unbox(*value)));
                if(!valid)return std::unexpected(valid.error());
            }
            return Result(std::move(result));
        }
    }
    template<std::size_t Index,bool Checked,class Left,class Right>
    static auto evaluate_sql_format(Left const& left,Right const& right,parameters const& params)
        ->std::expected<scalar_result<Index>,error> {
        static constexpr auto node=plan.syntax.scalars[Index];static constexpr auto bound=plan.scalars[Index];
        using Result=scalar_result<Index>;
        if constexpr(node.kind==detail::scalar_kind::quote_text) {
            return evaluate_scalar<node.first,Checked>(left,right,params).and_then([&](auto const& value)->std::expected<Result,error> {
                if constexpr(bound.nullable)if(!detail::present(value))return Result{};
                ctdb::detail::text_builder<bound.text_bytes> output;
                auto const result=with_output_text(value,[&](auto text){return ctdb::detail::append_quoted<bound.text_bytes,Checked>(output,text,node.quoting==detail::quote_style::identifier?'I':'L');});
                if(!result)return std::unexpected(result.error());
                return Result(std::move(output.value));
            });
        } else {
            static constexpr auto arguments=std::define_static_array([] consteval {
                std::vector<std::size_t> result;
                for(auto arg=node.second;arg!=detail::max_scalar_nodes;arg=plan.syntax.scalars[arg].second)result.push_back(plan.syntax.scalars[arg].first);
                return result;
            }());
            return [&]<std::size_t... Positions>(std::index_sequence<Positions...>)->std::expected<Result,error> {
                auto const pattern=evaluate_scalar<node.first,Checked>(left,right,params);
                if(!pattern)return std::unexpected(pattern.error());
                // Each SQL argument executes once, including unused arguments.
                auto const values=std::tuple{evaluate_scalar<arguments[Positions],Checked>(left,right,params)...};
                std::optional<error> failed;
                ((!std::get<Positions>(values) && !failed?void(failed=std::get<Positions>(values).error()):void()),...);
                if(failed)return std::unexpected(*failed);
                if constexpr(bound.nullable)if(!detail::present(*pattern))return Result{};
                auto const text=std::string_view(detail::unbox(*pattern));
                if constexpr(Checked)if(!ctdb::detail::valid_utf8(text))return std::unexpected(error::invalid_text_encoding);
                ctdb::detail::text_builder<bound.text_bytes> output;
                auto literal=[&](ctdb::detail::format_piece piece)->status {
                    if(!output.append(text.substr(piece.begin,piece.size)))return std::unexpected(error::text_too_long);
                    return {};
                };
                auto argument=[&](std::size_t index,auto&& consume)->status {
                    status result=std::unexpected(error::invalid_parameter);
                    if constexpr(detail::variadic_arguments(plan.syntax,node.second)) {
                        auto const& array=*std::get<0>(values);
                        if(detail::present(array) && index<detail::unbox(array).size())result=consume(detail::unbox(array)[index]);
                    } else ((index==Positions?void(result=consume(*std::get<Positions>(values))):void()),...);
                    return result;
                };
                auto render=[&](ctdb::detail::format_piece piece)->status {
                    if(!piece.conversion)return literal(piece);
                    if(piece.width_argument) {
                        auto const width_result=argument(*piece.width_argument,[&](auto const& value)->status {
                            auto const width=format_width(value);if(!width)return std::unexpected(width.error());
                            piece.width=*width;return {};
                        });
                        if(!width_result)return width_result;
                    }
                    return argument(piece.argument,[&](auto const& value){return with_output_text(value,[&](auto text){return ctdb::detail::append_format_value<bound.text_bytes,Checked>(output,text,piece);});});
                };
                status result;
                static constexpr auto source=plan.syntax.scalars[node.first];
                if constexpr(source.kind==detail::scalar_kind::leaf && source.value.kind==detail::operand_kind::string) {
                    static constexpr auto model=[] consteval {
                        auto const pattern=detail::decode_string(SQL.view(),source.value.begin,source.value.size);
                        return ctdb::detail::parse_sql_format<source.value.size+1>(pattern);
                    }();

                    // Static formats bind argument access directly to tuple fields.
                    template for(constexpr auto position:std::define_static_array(std::views::iota(std::size_t{},model.size))) {
                        constexpr auto initial=model.pieces[position];
                        if(!result)break;
                        if constexpr(!initial.conversion)result=literal(initial);
                        else if constexpr(!detail::variadic_arguments(plan.syntax,node.second) && (initial.argument>=arguments.size() || (initial.width_argument && *initial.width_argument>=arguments.size())))result=std::unexpected(error::invalid_parameter);
                        else {
                            auto piece=initial;
                            if constexpr(detail::variadic_arguments(plan.syntax,node.second)) {
                                result=render(piece);
                            } else {
                            if constexpr(initial.width_argument) {
                                auto const width=format_width(*std::get<*initial.width_argument>(values));
                                if(!width){result=std::unexpected(width.error());break;}
                                piece.width=*width;
                            }
                            result=with_output_text(*std::get<initial.argument>(values),[&](auto value){return ctdb::detail::append_format_value<bound.text_bytes,Checked>(output,value,piece);});
                            }
                        }
                    }
                    if constexpr(model.failure)if(result)result=std::unexpected(*model.failure);
                } else result=ctdb::detail::visit_format(text,render);
                if(!result)return std::unexpected(result.error());
                return Result(std::move(output.value));
            }(std::make_index_sequence<arguments.size()>{});
        }
    }
    template<std::size_t Argument,bool Checked,class Left,class Right,class State>
    static status evaluate_concat_arguments(Left const& left,Right const& right,parameters const& params,State& state) {
        if constexpr(Argument==detail::max_scalar_nodes)return {};
        else {
            static constexpr auto node=plan.syntax.scalars[Argument];
            return evaluate_scalar<node.first,Checked>(left,right,params).and_then([&](auto const& value)->status {
                if constexpr(node.variadic) {
                    if(!detail::present(value)) {
                        state.discard=true;
                    } else for(auto const& element:detail::unbox(value).values())if(element && !state.discard) {
                        auto const result=with_output_text(element,[&](auto text){return state.append(*text);});
                        if(!result)return result;
                    }
                } else if(detail::present(value) && !state.discard) {
                    auto const formatted=ctdb::detail::scalar_text_value<ctdb::detail::scalar_text_style::output>(detail::unbox(value));
                    if(!formatted)return std::unexpected(formatted.error());
                    if(auto result=state.append(std::string_view(*formatted));!result)return result;
                }
                return evaluate_concat_arguments<node.second,Checked>(left,right,params,state);
            });
        }
    }
    template<std::size_t Index,bool Checked,class Left,class Right>
    static auto evaluate_concat_function(Left const& left,Right const& right,parameters const& params)
        ->std::expected<scalar_result<Index>,error> {
        static constexpr auto node=plan.syntax.scalars[Index];static constexpr auto bound=plan.scalars[Index];
        using Result=scalar_result<Index>;
        ctdb::detail::concatenation_state<bound.text_bytes,Checked> state;
        auto finish=[&]()->std::expected<Result,error> {
            return evaluate_concat_arguments<node.first,Checked>(left,right,params,state).transform([&]()->Result {
                if constexpr(bound.nullable)if(state.discard)return {};
                return Result(std::move(state.output.value));
            });
        };
        if constexpr(node.second==detail::max_scalar_nodes)return finish();
        else return evaluate_scalar<node.second,Checked>(left,right,params).and_then([&](auto const& separator)->std::expected<Result,error> {
            state.discard=!detail::present(separator);
            if(!state.discard) {
                state.separator=std::string_view(detail::unbox(separator));
                if constexpr(Checked)if(!ctdb::detail::valid_utf8(state.separator))return std::unexpected(error::invalid_text_encoding);
            }
            return finish();
        });
    }
    template<std::size_t Index,bool Checked,class Left,class Right>
    static auto evaluate_binary_scalar(Left const& left,Right const& right,parameters const& params)
        -> std::expected<scalar_result<Index>,error> {
        static constexpr auto node=plan.syntax.scalars[Index];static constexpr auto bound=plan.scalars[Index];
        using Scalar=[:bound.type:];using Result=scalar_result<Index>;
        return evaluate_scalar<node.first,Checked>(left,right,params).and_then([&](auto const& first) -> std::expected<Result,error> {
            if constexpr(node.kind==detail::scalar_kind::coalesce)
                if(detail::present(first))return checked_scalar_cast<Result>(first);
            return evaluate_scalar<node.second,Checked>(left,right,params).and_then([&](auto const& second) -> std::expected<Result,error> {
                if constexpr(node.kind==detail::scalar_kind::concatenate) {
                    if constexpr(bound.nullable)if(!detail::present(first) || !detail::present(second))return Result{};
                    if constexpr(ctdb::detail::packed_bits<Scalar>)return ctdb::detail::concat_bits<Scalar>(detail::unbox(first).view(),detail::unbox(second).view()).transform([](auto value){return Result(value);});
                    else {
                    auto const a=ctdb::detail::scalar_text_value(detail::unbox(first));
                    if(!a)return std::unexpected(a.error());
                    auto const b=ctdb::detail::scalar_text_value(detail::unbox(second));
                    if(!b)return std::unexpected(b.error());
                    if constexpr(Checked)if(!ctdb::detail::valid_utf8(std::string_view(*a)) || !ctdb::detail::valid_utf8(std::string_view(*b)))
                        return std::unexpected(error::invalid_text_encoding);
                    ctdb::detail::text_builder<bound.text_bytes> output;
                    if(!output.append(std::string_view(*a)) || !output.append(std::string_view(*b)))
                        return std::unexpected(error::text_too_long);
                    return Result(std::move(output.value));
                    }
                } else if constexpr(detail::arithmetic(node.kind)) {
                    if constexpr(bound.nullable)if(!detail::present(first) || !detail::present(second))return Result{};
                    using First=std::remove_cvref_t<decltype(detail::unbox(first))>;
                    using Second=std::remove_cvref_t<decltype(detail::unbox(second))>;
                    if constexpr((node.kind==detail::scalar_kind::add || node.kind==detail::scalar_kind::subtract) &&
                        (std::same_as<First,ctdb::date_value> || std::same_as<Second,ctdb::date_value>)) {
                        if constexpr(std::same_as<First,ctdb::date_value> && std::same_as<Second,ctdb::date_value>) {
                            if(!detail::unbox(first).finite() || !detail::unbox(second).finite())return std::unexpected(error::datetime_overflow);
                            std::int32_t days{};
                            if(ckd_sub(&days,detail::unbox(first).days,detail::unbox(second).days))
                                return std::unexpected(error::numeric_overflow);
                            return Result(days);
                        } else {
                            std::int32_t days{};
                            bool overflow{};
                            if constexpr(std::same_as<First,ctdb::date_value>) {
                                if(!detail::unbox(first).finite())return Result(detail::unbox(first));
                                if constexpr(node.kind==detail::scalar_kind::add)
                                    overflow=ckd_add(&days,detail::unbox(first).days,detail::unbox(second));
                                else overflow=ckd_sub(&days,detail::unbox(first).days,detail::unbox(second));
                            } else {
                                if(!detail::unbox(second).finite())return Result(detail::unbox(second));
                                overflow=ckd_add(&days,detail::unbox(first),detail::unbox(second).days);
                            }
                            auto const value=ctdb::date_value{days};
                            if(overflow || !ctdb::valid_date(value))return std::unexpected(error::datetime_overflow);
                            return Result(value);
                        }
                    } else if constexpr(std::same_as<First,ctdb::pg_lsn_value> || std::same_as<Second,ctdb::pg_lsn_value>) {
                        constexpr auto operation=node.kind==detail::scalar_kind::add?ctdb::detail::lsn_operation::add:ctdb::detail::lsn_operation::subtract;
                        return ctdb::detail::lsn_arithmetic<operation>(detail::unbox(first),detail::unbox(second)).transform([](auto value){return Result(value);});
                    } else if constexpr(std::same_as<First,ctdb::money_value> || std::same_as<Second,ctdb::money_value>) {
                        constexpr auto operation=node.kind==detail::scalar_kind::add?ctdb::detail::money_operation::add:node.kind==detail::scalar_kind::subtract?ctdb::detail::money_operation::subtract:node.kind==detail::scalar_kind::multiply?ctdb::detail::money_operation::multiply:ctdb::detail::money_operation::divide;
                        return ctdb::detail::money_arithmetic<operation>(detail::unbox(first),detail::unbox(second)).transform([](auto value){return Result(value);});
                    } else {
                    auto const a=checked_scalar_cast<Scalar>(first),b=checked_scalar_cast<Scalar>(second);
                    if(!a)return std::unexpected(a.error());
                    if(!b)return std::unexpected(b.error());
                    if constexpr(Checked && detail::division(node.kind))
                        if(*b==0) {
                            if constexpr(std::same_as<Scalar,ctdb::floating_value> || std::same_as<Scalar,ctdb::real_value>) {
                                if(!std::isnan(a->value))return std::unexpected(error::division_by_zero);
                            } else if constexpr(std::same_as<Scalar,ctdb::decimal_value>) {
                                if(!a->is_nan())return std::unexpected(error::division_by_zero);
                            } else return std::unexpected(error::division_by_zero);
                        }
                    Scalar value{};
                    auto const valid=arithmetic_value<node.kind>(*a,*b,value);
                    if constexpr(Checked)if(!valid)return std::unexpected(error::numeric_overflow);
                    return Result(value);
                    }
                } else if constexpr(detail::extremum(node.kind)) {
                    if(!detail::present(first))return checked_scalar_cast<Result>(second);
                    if(!detail::present(second))return checked_scalar_cast<Result>(first);
                    auto const a=checked_scalar_cast<Scalar>(first),b=checked_scalar_cast<Scalar>(second);
                    if(!a)return std::unexpected(a.error());
                    if(!b)return std::unexpected(b.error());
                    if constexpr(node.kind==detail::scalar_kind::greatest)return Result(std::max(*a,*b));
                    else return Result(std::min(*a,*b));
                } else if constexpr(node.kind==detail::scalar_kind::coalesce)return checked_scalar_cast<Result>(second);
                else {
                    static_assert(node.kind==detail::scalar_kind::nullif,"ctdb SQL: unhandled binary evaluator");
                    if(detail::present(first) && detail::present(second) && detail::unbox(first)==detail::unbox(second))return Result{};
                    return checked_scalar_cast<Result>(first);
                }
            });
        });
    }
    // One typed evaluator owns scalar semantics. Each child yields its checked
    // value once; the preflight/publication boundary remains a separate concern.
    template<std::size_t Index,bool Checked,class Left,class Right>
    static auto evaluate_scalar(Left const& left,Right const& right,parameters const& params)
        -> std::expected<scalar_result<Index>,error> {
        static constexpr auto node=plan.syntax.scalars[Index];static constexpr auto bound=plan.scalars[Index];
        using Scalar=[:bound.type:];using Result=scalar_result<Index>;
        if constexpr(std::same_as<Left,grouped_values> && grouped_scalar<Index>()!=detail::max_columns)
            return scalar_cast<Result>(left.row.[:result_member<plan.outputs[grouped_scalar<Index>()].identifier>():]);
        else if constexpr(node.kind==detail::scalar_kind::repeat || node.kind==detail::scalar_kind::md5 || node.kind==detail::scalar_kind::digest || node.kind==detail::scalar_kind::hmac || node.kind==detail::scalar_kind::bytea_literal) {
            if constexpr(bound.nullable)return Result{};
            else {
                static constexpr auto value=[] consteval {
                    if constexpr(node.kind==detail::scalar_kind::repeat)return *detail::repeated_literal(plan.syntax,node,SQL.view());
                    else return *detail::constant_digest_input(plan.syntax,Index,SQL.view());
                };
                // Use a counted span: binary output can start with or contain zeroes.
                static constexpr auto bytes=std::define_static_array(value());
                return Result(Scalar(std::string_view(bytes.data(),bytes.size())));
            }
        }
        else if constexpr(node.kind==detail::scalar_kind::current_date) {
            ctdb::date_value date;
            if(ckd_add(&date.days,params.ctdb_statement_date->days,node.value.integer) || !ctdb::valid_date(date))
                return std::unexpected(error::datetime_overflow);
            return Result(date);
        }
        else if constexpr(detail::component_scalar(node.kind)) {
            auto const child=[&]<std::size_t Child>{return evaluate_scalar<Child,Checked>(left,right,params);};
            static constexpr auto signature=detail::describe_component<Catalog>(plan,Index);
            using Operation=[:signature.evaluation_type==std::meta::info{}?bound.type:signature.evaluation_type:];
            return detail::scalar_component<node.kind>::template evaluate<Result,Scalar,Operation,node>(child);
        }
        else if constexpr(node.kind==detail::scalar_kind::array_literal)return evaluate_array_literal<Index,Checked>(left,right,params);
        else if constexpr(node.kind==detail::scalar_kind::sql_format || node.kind==detail::scalar_kind::quote_text)return evaluate_sql_format<Index,Checked>(left,right,params);
        else if constexpr(detail::concat_function(node.kind))return evaluate_concat_function<Index,Checked>(left,right,params);
        else if constexpr(node.kind==detail::scalar_kind::to_date) {
            static constexpr auto source=plan.syntax.scalars[node.second];
            static constexpr auto pattern=std::define_static_string(source.value.kind==detail::operand_kind::null_value?std::string("YYYYMMDD"):detail::decode_string(SQL.view(),source.value.begin,source.value.size));
            static constexpr auto model=*ctdb::detail::numeric_date_template(pattern);
            return evaluate_scalar<node.first,Checked>(left,right,params).and_then([](auto const& input)->std::expected<Result,error> {
                if constexpr(source.value.kind==detail::operand_kind::null_value)return Result{};
                if constexpr(bound.nullable)if(!detail::present(input))return Result{};
                if constexpr(Checked)if(!ctdb::detail::valid_utf8(std::string_view(detail::unbox(input))))return std::unexpected(error::invalid_text_encoding);
                return ctdb::detail::parse_numeric_date(std::string_view(detail::unbox(input)),model).transform([](auto date){return Result(date);});
            });
        }
        else if constexpr(node.kind==detail::scalar_kind::float_math || node.kind==detail::scalar_kind::float_send || node.kind==detail::scalar_kind::float_from_bits) {
            return evaluate_scalar<node.first,Checked>(left,right,params).and_then([&](auto const& first)->std::expected<Result,error> {
                if constexpr(bound.nullable)if(!detail::present(first))return Result{};
                if constexpr(node.kind==detail::scalar_kind::float_from_bits) {
                    using Float=decltype(Scalar{}.value);
                    return Result(Scalar(std::bit_cast<Float>(detail::unbox(first))));
                } else if constexpr(node.kind==detail::scalar_kind::float_send) {
                    using Value=std::conditional_t<node.cast_type==detail::data_type::real,ctdb::real_value,ctdb::floating_value>;
                    auto const converted=ctdb::detail::fractional_cast<Value>(detail::unbox(first));
                    if(!converted)return std::unexpected(error::numeric_overflow);
                    auto const bytes=ctdb::detail::float_send(converted->value);
                    return Result(ctdb::bytea_view(std::string_view(bytes.data(),bytes.size())));
                } else if constexpr(std::same_as<Scalar,ctdb::decimal_value>) {
                    return evaluate_scalar<node.second,Checked>(left,right,params).and_then([&](auto const& second)->std::expected<Result,error> {
                        if constexpr(bound.nullable)if(!detail::present(second))return Result{};
                        auto const exponent=ctdb::detail::fractional_cast<ctdb::decimal_value>(detail::unbox(second));
                        if(!exponent)return std::unexpected(error::numeric_overflow);
                        if(exponent->is_nan())return Result(ctdb::decimal_value::nan());
                        if(*exponent<ctdb::decimal_value{})return std::unexpected(error::invalid_power_argument);
                        auto const coefficient=*exponent==ctdb::decimal_value{}?std::int64_t{10'000'000'000'000'000}:std::int64_t{};
                        return Result(ctdb::decimal_value::from_scaled(coefficient,16));
                    });
                } else {
                    auto const x=ctdb::detail::fractional_cast<ctdb::floating_value>(detail::unbox(first));
                    if(!x)return std::unexpected(error::numeric_overflow);
                    auto apply=[&](double y)->std::expected<Result,error> {
                        return ctdb::detail::float_math<node.float_op>(x->value,y).transform([](double value){return Result(ctdb::floating_value(value));});
                    };
                    if constexpr(node.second==detail::max_scalar_nodes)return apply(0);
                    else return evaluate_scalar<node.second,Checked>(left,right,params).and_then([&](auto const& second)->std::expected<Result,error> {
                        if constexpr(bound.nullable)if(!detail::present(second))return Result{};
                        auto const y=ctdb::detail::fractional_cast<ctdb::floating_value>(detail::unbox(second));
                        if(!y)return std::unexpected(error::numeric_overflow);
                        return apply(y->value);
                    });
                }
            });
        }
        else if constexpr(node.kind==detail::scalar_kind::mac_set7bit ||
            (node.kind==detail::scalar_kind::numeric_trunc && ctdb::detail::mac_scalar_type(bound.type))) {
            return evaluate_scalar<node.first,Checked>(left,right,params).transform([](auto const& child)->Result {
                if constexpr(bound.nullable)if(!detail::present(child))return Result{};
                if constexpr(node.kind==detail::scalar_kind::mac_set7bit)return Result(detail::unbox(child).set7bit());
                else return Result(detail::unbox(child).truncated());
            });
        }
        else if constexpr(detail::numeric_function(node.kind)) {
            return evaluate_scalar<node.first,Checked>(left,right,params).and_then([&](auto const& child)->std::expected<Result,error> {
                if constexpr(bound.nullable)if(!detail::present(child))return Result{};
                auto apply=[&](std::int32_t places)->std::expected<Result,error> {
                    auto const value=ctdb::detail::numeric_function_value<detail::numeric_function_operation(node.kind),Scalar>(detail::unbox(child),places);
                    if(!value)return std::unexpected(value.error()==std::errc::invalid_argument?error::invalid_power_argument:error::numeric_overflow);
                    return Result(*value);
                };
                if constexpr(node.second!=detail::max_scalar_nodes) {
                    return evaluate_scalar<node.second,Checked>(left,right,params).and_then([&](auto const& places)->std::expected<Result,error> {
                        if constexpr(bound.nullable)if(!detail::present(places))return Result{};
                        return apply(detail::unbox(places));
                    });
                } else return apply(0);
            });
        }
        else if constexpr(node.kind==detail::scalar_kind::temporal_part) {
            return evaluate_scalar<node.first,Checked>(left,right,params).transform([](auto const& child)->Result {
                if constexpr(bound.nullable)if(!detail::present(child))return Result{};
                return detail::extract_temporal<node.extraction,node.cast_type==detail::data_type::floating,Result>(detail::unbox(child));
            });
        }
        else if constexpr(node.kind==detail::scalar_kind::input_valid || node.kind==detail::scalar_kind::boolean_argument) {
            return evaluate_scalar<node.first,Checked>(left,right,params).and_then([](auto const& child)->std::expected<Result,error> {
                if constexpr(bound.nullable)if(!detail::present(child))return Result{};
                if constexpr(node.kind==detail::scalar_kind::input_valid)
                    return Result(bool(detail::validate_input(std::string_view(detail::unbox(child)),node.cast_type,node.cast_width,Catalog::input_date_order)));
                else if constexpr(detail::text_type(plan.scalars[node.first].type))
                    return ctdb::detail::text_input<bool>(std::string_view(detail::unbox(child))).transform([](bool value){return Result(value);});
                else return scalar_cast<Result>(child);
            });
        }
        else if constexpr(node.kind==detail::scalar_kind::values_column) {
            constexpr auto cell=plan.syntax.values_cells[Left::ordinal*plan.syntax.values_columns+node.value.integer];
            return evaluate_scalar<cell,Checked>(left,right,params).and_then([](auto const& value) -> std::expected<Result,error> {
                if constexpr(bound.nullable)if(!detail::present(value))return Result{};
                if constexpr(!detail::text_type(bound.type) && detail::text_type(plan.scalars[cell].type))
                    return ctdb::detail::text_input<Scalar>(std::string_view(detail::unbox(value))).transform([](auto parsed){return Result(parsed);});
                else return checked_scalar_cast<Result>(value);
            });
        }
        else if constexpr(node.kind==detail::scalar_kind::grouping) {
            static_assert(std::same_as<Left,grouped_values>,"ctdb SQL: GROUPING evaluated outside grouped phase");
            static constexpr auto keys=std::define_static_array([] consteval {
                std::vector<std::size_t> result;
                for(auto arg=node.first;arg!=detail::max_scalar_nodes;arg=plan.syntax.scalars[arg].second)
                    result.push_back(plan.scalars[arg].source.member);
                return result;
            }());
            std::uint32_t bits{};
            template for(constexpr auto key:keys)bits=(bits<<1)|((left.grouping_mask&(std::uint64_t{1}<<key))?0u:1u);
            return Result(static_cast<std::int32_t>(bits));
        }
        else if constexpr(node.kind==detail::scalar_kind::reduction) {
            static_assert(std::same_as<Left,grouped_values>,"ctdb SQL: aggregate evaluated outside grouped phase");
            if constexpr(bound.selected_reduction)return scalar_cast<Result>(left.row.[:result_member<plan.outputs[bound.reduction].identifier>():]);
            else return scalar_cast<Result>(left.reductions.[:reduction_member<bound.reduction>():]);
        } else if constexpr(node.kind==detail::scalar_kind::simple_case) {
            return evaluate_scalar<node.first,Checked>(left,right,params).and_then([&](auto const& input) {
                return evaluate_case_branch<node.second,Checked,Result>(left,right,params,input);
            });
        } else if constexpr(node.kind==detail::scalar_kind::boolean_value || node.kind==detail::scalar_kind::conditional) {
            status valid;
            auto const truth=[&] {
                if constexpr(Checked)return checked_truth<node.condition>(left,right,params,valid);
                else return evaluate_truth<node.condition>(left,right,params);
            }();
            if constexpr(Checked)if(!valid)return std::unexpected(valid.error());
            if constexpr(node.kind==detail::scalar_kind::boolean_value) {
                if(truth==detail::truth::unknown)return Result{};
                return Result(truth==detail::truth::yes);
            } else {
                auto branch=[&]<std::size_t Child>() -> std::expected<Result,error> {
                    return evaluate_scalar<Child,Checked>(left,right,params).and_then(
                        [](auto const& value) {return checked_scalar_cast<Result>(value);});
                };
                if(truth==detail::truth::yes)return branch.template operator()<node.first>();
                return branch.template operator()<node.second>();
            }
        } else if constexpr(detail::null_count(node.kind)) {
            auto const count=[&]() -> std::expected<Result,error> {
                if constexpr(node.second==detail::max_scalar_nodes)return Result{0};
                else return evaluate_scalar<node.second,Checked>(left,right,params);
            }();
            return count.and_then([&](Result previous) {
                return evaluate_scalar<node.first,Checked>(left,right,params).transform([&](auto const& value) {
                    bool const present=detail::present(value);
                    return previous+Result(node.kind==detail::scalar_kind::num_nulls?!present:present);
                });
            });
        } else if constexpr(node.kind==detail::scalar_kind::number_format) {
            static constexpr auto literal=plan.syntax.scalars[node.second].value;
            static constexpr std::string_view pattern=std::define_static_string(literal.kind==detail::operand_kind::string?detail::decode_string(SQL.view(),literal.begin,literal.size):std::string{});
            static constexpr auto model=ctdb::detail::parse_number_format<pattern.size()+1>(pattern);
            return evaluate_scalar<node.first,Checked>(left,right,params).and_then([](auto const& child)->std::expected<Result,error> {
                if constexpr(bound.nullable)if(!detail::present(child) || literal.kind==detail::operand_kind::null_value)return Result{};
                return Result(ctdb::detail::format_integer<bound.text_bytes>(detail::unbox(child),model));
            });
        } else if constexpr(node.kind==detail::scalar_kind::integer_function) {
            return evaluate_integer_function<Index,Checked>(left,right,params);
        } else if constexpr(node.kind==detail::scalar_kind::string_function) {
            return evaluate_string_function<Index,Checked>(left,right,params);
        } else if constexpr(detail::scalar_conversion(node.kind)) {
            return evaluate_conversion<Index,Checked>(left,right,params);
        } else if constexpr(detail::unary_arithmetic(node.kind)) {
            return evaluate_scalar<node.first,Checked>(left,right,params).and_then([&](auto const& child) -> std::expected<Result,error> {
                if constexpr(bound.nullable)if(!detail::present(child))return Result{};
                auto const value=static_cast<Scalar>(detail::unbox(child));
                if constexpr(node.kind==detail::scalar_kind::positive)return Result(value);
                if constexpr(node.kind==detail::scalar_kind::absolute)if(value>=Scalar{0})return Result(value);
                if constexpr(detail::fractional_type(bound.type))return Result(value.negated());
                else {
                Scalar result{};
                auto const valid=arithmetic_value<detail::scalar_kind::subtract>(Scalar{0},value,result);
                if constexpr(Checked)if(!valid)return std::unexpected(error::numeric_overflow);
                return Result(result);
                }
            });
        } else if constexpr(detail::arithmetic(node.kind) || node.kind==detail::scalar_kind::concatenate || detail::extremum(node.kind) || node.kind==detail::scalar_kind::coalesce || node.kind==detail::scalar_kind::nullif) {
            return evaluate_binary_scalar<Index,Checked>(left,right,params);
        } else {
        static_assert(node.kind==detail::scalar_kind::leaf,"ctdb SQL: unhandled scalar evaluation");
        if constexpr(node.value.kind==detail::operand_kind::column)return scalar_cast<Result>(get<bound.source>(left,right));
        else if constexpr(node.value.kind==detail::operand_kind::parameter) {
            auto const& value=params.[:param_member<node.value.parameter>():];
            if constexpr(Checked && plan.expression_parameter_bytes[node.value.parameter]!=0) {
                constexpr auto budget=plan.expression_parameter_bytes[node.value.parameter];
                if(detail::present(value) && detail::unbox(value).size()>budget)return std::unexpected(error::text_too_long);
            }
            return scalar_cast<Result>(value);
        } else if constexpr(node.value.kind==detail::operand_kind::null_value)return Result{};
        else if constexpr(node.value.kind==detail::operand_kind::string || node.value.kind==detail::operand_kind::bits) {
            static constexpr auto bytes=std::define_static_string(detail::decode_string(SQL.view(),node.value.begin,node.value.size));
            if constexpr(ctdb::detail::packed_bits<Scalar>) {
                static constexpr auto parsed=Scalar::parse(std::string_view(bytes));
                return parsed.transform_error(ctdb::detail::bit_failure).transform([](auto value){return Result(value);});
            } else if constexpr(ctdb::detail::fixed_scalar<Scalar>) {
                static constexpr auto parsed=ctdb::detail::text_input<Scalar>(std::string_view(bytes));
                return parsed.transform([](auto value){return Result(value);});
            } else if constexpr(std::signed_integral<Scalar>) {
                static constexpr auto parsed=ctdb::detail::integer_input<Scalar>(std::string_view(bytes));
                return parsed.transform([](Scalar value){return Result(value);});
            } else if constexpr(detail::fractional_type(bound.type))
                return detail::fractional_literal<Scalar,SQL,node.value>()
                    .transform([](Scalar value){return Result(value);});
            else if constexpr(std::same_as<Scalar,ctdb::name_view>) {
                if constexpr(!ctdb::detail::valid_utf8(std::string_view(bytes)))return std::unexpected(error::invalid_text_encoding);
                return Result(Scalar(std::string_view(bytes)));
            }
            else return Result(std::string_view(bytes));
        } else if constexpr(node.value.kind==detail::operand_kind::decimal) {
            return detail::fractional_literal<Scalar,SQL,node.value>()
                .transform([](Scalar value){return Result(value);});
        } else if constexpr(std::same_as<Scalar,ctdb::oid_value>)return Result(ctdb::oid_value{static_cast<std::uint32_t>(node.value.integer)});
        else {
            static_assert(node.value.kind==detail::operand_kind::integer || node.value.kind==detail::operand_kind::boolean,
                "ctdb SQL: unhandled scalar operand evaluation");
            return Result(static_cast<Scalar>(node.value.integer));
        }
        }
    }
    template<std::size_t Index,class Left,class Right>
    static scalar_result<Index> scalar_value(Left const& left,Right const& right,parameters const& params) {
        return *evaluate_scalar<Index,false>(left,right,params);
    }
    // Borrow direct operands; computed values live through their consumer call.
    template<bool IsLeft,detail::bound_condition Condition,class Left,class Right,class Action>
    static detail::truth with_checked_operand(Left const& left,Right const& right,parameters const& params,status& valid,Action const& action) {
        constexpr auto expression=IsLeft ? Condition.syntax.left.expression
            : Condition.syntax.right.kind==detail::operand_kind::expression ? Condition.syntax.right.begin : detail::max_scalar_nodes;
        if constexpr(expression!=detail::max_scalar_nodes) {
            auto const value=evaluate_scalar<expression,true>(left,right,params);
            if(!value) {valid=std::unexpected(value.error());return detail::truth::unknown;}
            return std::invoke(action,*value);
        } else if constexpr(!IsLeft && Condition.syntax.right.kind==detail::operand_kind::string && ctdb::detail::fixed_scalar_type(detail::condition_type<Catalog>(plan,Condition))) {
            using Value=[:detail::condition_type<Catalog>(plan,Condition):];
            static constexpr auto value=ctdb::detail::text_input<Value>(detail::decode_string(SQL.view(),Condition.syntax.right.begin,Condition.syntax.right.size));
            if constexpr(!value){valid=std::unexpected(value.error());return detail::truth::unknown;}
            else return std::invoke(action,*value);
        } else if constexpr(!IsLeft && (Condition.syntax.right.kind==detail::operand_kind::string || Condition.syntax.right.kind==detail::operand_kind::decimal) &&
                            detail::fractional_type(detail::condition_type<Catalog>(plan,Condition))) {
            auto const& value=fractional_rhs_literal<Condition>();
            if(!value) {valid=std::unexpected(value.error());return detail::truth::unknown;}
            return std::invoke(action,*value);
        } else if constexpr(IsLeft)return std::invoke(action,lhs<Condition>(left,right,params));
        else return std::invoke(action,rhs<Condition>(left,right,params));
    }
    template<bool Checked,class A,class B>
    static detail::truth similar_predicate(A const& a,B const& b,ctdb::detail::like_escape escape,status& valid) {
        if(!detail::present(a) || !detail::present(b))return detail::truth::unknown;
        auto const subject=ctdb::detail::raw_text(detail::unbox(a));
        auto const pattern=std::string_view(detail::unbox(b));
        if constexpr(Checked)if(!ctdb::detail::valid_utf8(subject)) {
            valid=std::unexpected(error::invalid_text_encoding);return detail::truth::unknown;
        }
        if(ctdb::detail::similar_like_pattern(pattern,escape))
            return detail::as_truth(ctdb::detail::like_match<false>(subject,pattern,escape));
        auto const compiled=ctdb::detail::compile_similar(pattern,escape);
        if(!compiled) {valid=std::unexpected(compiled.error());return detail::truth::unknown;}
        return detail::as_truth(ctdb::detail::match_similar(subject,ctdb::detail::view_similar(*compiled)));
    }
    // A dynamic ESCAPE is another scalar child, evaluated in the same row/group
    // context. Literal patterns retain their compile-time token specialization.
    template<detail::bound_condition Condition,bool Checked,class A,class B,class Left,class Right>
    static detail::truth evaluated_predicate(A const& a,B const& b,Left const& left,Right const& right,parameters const& params,status& valid) {
        auto apply=[&](ctdb::detail::like_escape escape) {
            if constexpr(Condition.syntax.op==detail::comparison::regular && Condition.syntax.right.kind!=detail::operand_kind::string) {
                if(!detail::present(a) || !detail::present(b))return detail::truth::unknown;
                auto const program=ctdb::detail::compile_regular(std::string_view(detail::unbox(b)));
                if(!program){valid=std::unexpected(program.error());return detail::truth::unknown;}
                if constexpr(Checked)if(!ctdb::detail::valid_utf8(ctdb::detail::raw_text(detail::unbox(a)))){valid=std::unexpected(error::invalid_text_encoding);return detail::truth::unknown;}
                return detail::as_truth(ctdb::detail::match_similar(ctdb::detail::raw_text(detail::unbox(a)),ctdb::detail::view_similar(*program)));
            } else if constexpr(Condition.syntax.op==detail::comparison::similar &&
                (Condition.syntax.right.kind!=detail::operand_kind::string || detail::dynamic_escape(Condition.syntax))) {
                return similar_predicate<Checked>(a,b,escape,valid);
            } else {
                if constexpr(Checked && detail::pattern_comparison(Condition.syntax.op)) {
                    if(detail::present(a) && detail::present(b)) {
                        if constexpr(Condition.syntax.op!=detail::comparison::regular && Condition.syntax.op!=detail::comparison::similar)
                            valid=ctdb::detail::validate_pattern(std::string_view(detail::unbox(b)),escape);
                        if(valid && !ctdb::detail::valid_utf8(ctdb::detail::raw_text(detail::unbox(a))))valid=std::unexpected(error::invalid_text_encoding);
                        if(!valid)return detail::truth::unknown;
                    }
                }
                return predicate_value<Condition>(a,b,escape);
            }
        };
        if constexpr(detail::dynamic_escape(Condition.syntax)) {
            auto const value=evaluate_scalar<Condition.syntax.escape.begin,Checked>(left,right,params);
            if(!value) {valid=std::unexpected(value.error());return detail::truth::unknown;}
            if(!detail::present(*value) || !detail::present(b))return detail::truth::unknown;
            auto const escape=ctdb::detail::parse_like_escape(std::string_view(detail::unbox(*value)));
            if(!escape) {valid=std::unexpected(escape.error());return detail::truth::unknown;}
            return apply(*escape);
        } else return apply(Condition.escape);
    }
    template<std::size_t Node,class Left,class Right>
    static detail::truth checked_truth(Left const& left,Right const& right,parameters const& params,status& valid) {
        return evaluate_tree<Node>([&]<std::size_t I> {
            if(!valid)return detail::truth::unknown;
            constexpr auto condition=plan.conditions[I];
            return with_checked_operand<true,condition>(left,right,params,valid,[&](auto const& a) {
                return with_checked_operand<false,condition>(left,right,params,valid,[&](auto const& b) {
                    return evaluated_predicate<condition,true>(a,b,left,right,params,valid);
                });
            });
        });
    }
    template<std::size_t Index,class Left,class Right>
    static status validate_scalar(Left const& left,Right const& right,parameters const& params) {
        auto const value=evaluate_scalar<Index,true>(left,right,params);
        if(!value)return std::unexpected(value.error());
        return {};
    }
    template<class Database> static status validate_expressions(Database const& db,parameters const& params) {
        status result;
        if constexpr(plan.checked_expressions)visit_rows(db,params,[&](auto const& left,auto const& right) {
            if constexpr(plan.syntax.where_root!=detail::max_boolean_nodes) {
                auto const accepted=checked_truth<plan.syntax.where_root>(left,right,params,result);
                if(!result)return false;
                if(accepted!=detail::truth::yes)return true;
            }
            template for(constexpr auto output:std::define_static_array(std::span(plan.outputs.data(),plan.output_count))) {
                if constexpr(output.expression!=detail::max_scalar_nodes && !plan.scalars[output.expression].aggregate_value &&
                    ((!plan.aggregates && !plan.grouping_count) || output_grouping_key(output)!=detail::max_columns)) {
                    result=validate_scalar<output.expression>(left,right,params);if(!result)return false;
                }
            }
            template for(constexpr auto output:std::define_static_array(std::span(plan.outputs.data(),plan.output_count))) {
                if constexpr(output.function!=detail::aggregate::none) {
                    result=validate_reduction<output>(left,right,params);if(!result)return false;
                }
            }
            template for(constexpr auto output:std::define_static_array(std::span(plan.reductions.data(),plan.reduction_count))) {
                result=validate_reduction<output>(left,right,params);if(!result)return false;
            }
            return true;
        },&result);
        return result;
    }
    template<detail::output_field Output,class Left,class Right>
    static status validate_reduction(Left const& left,Right const& right,parameters const& params) {
        status result;
        if constexpr(Output.filter_root!=detail::max_boolean_nodes) {
            auto const accepted=checked_truth<Output.filter_root>(left,right,params,result);
            if(!result || accepted!=detail::truth::yes)return result;
        }
        if constexpr(Output.function==detail::aggregate::string_agg) {
            constexpr auto pair=plan.syntax.scalars[Output.argument];
            auto const first=validate_scalar<pair.first>(left,right,params);if(!first)return first;
            return validate_scalar<pair.second>(left,right,params);
        } else if constexpr(Output.argument!=detail::max_scalar_nodes)return validate_scalar<Output.argument>(left,right,params);
        return {};
    }
    template<detail::output_field Output,class Left,class Right>
    static decltype(auto) output_value(Left const& left,Right const& right,parameters const& params) {
        if constexpr(Output.expression!=detail::max_scalar_nodes)return scalar_value<Output.expression>(left,right,params);
        else if constexpr(Output.argument!=detail::max_scalar_nodes)return scalar_value<Output.argument>(left,right,params);
        else return get<Output.source>(left,right);
    }
    template<class Left, class Right> static evaluation_type project(Left const& left, Right const& right,parameters const& params) {
        evaluation_type result{};
        template for (constexpr auto output : std::define_static_array(std::span(plan.outputs.data(), plan.output_count)))
            result.[:result_member<output.identifier>():] = output_value<output>(left,right,params);
        return result;
    }
    template<detail::aggregate Function, class Accumulator, class Value>
    static bool fold(Accumulator& accumulator, Value const& value) {
        using enum detail::aggregate;
        if constexpr (Function == count) {
            if (value > std::numeric_limits<std::int64_t>::max() - accumulator) return false;
            accumulator += value;
        } else if constexpr (Function == sum) {
            return detail::checked_sum(accumulator, value);
        } else if constexpr (Function == any_value) {
            if (!accumulator) accumulator = value;
        } else if constexpr (Function == minimum) {
            if (!accumulator || value < *accumulator) accumulator = value;
        } else if constexpr (Function == maximum) {
            if (!accumulator || value > *accumulator) accumulator = value;
        } else {
            if (!accumulator) accumulator = value;
            else if constexpr (Function == boolean_and) *accumulator = *accumulator && value;
            else if constexpr (Function == boolean_or) *accumulator = *accumulator || value;
            else if constexpr (Function == bitwise_and) *accumulator &= value;
            else if constexpr (Function == bitwise_or) *accumulator |= value;
            else if constexpr (Function == bitwise_xor) *accumulator ^= value;
        }
        return true;
    }
    template<class Left, class Right>
    static status accumulate(workspace_type& row, Left const& left, Right const& right, parameters const& params) {
        auto& result=row_result(row);
        template for(constexpr auto i:std::views::iota(std::size_t{},plan.output_count)) {
            constexpr auto output=plan.outputs[i];
            auto& value=result.[:result_member<output.identifier>():];
            if constexpr(output.function==detail::aggregate::none) {
                if constexpr(output.expression==detail::max_scalar_nodes ||
                    (!plan.scalars[output.expression].aggregate_value && output_grouping_key(output)!=detail::max_columns))
                    value=scalar_cast<std::remove_cvref_t<decltype(value)>>(output_value<output>(left,right,params));
            } else if constexpr(detail::moment_aggregate(output.function)) {
                if constexpr(owns_moment(i))if(auto result=accumulate_reduction<output>(row.moments.[:moment_member<moment_slot(i)>():],left,right,params);!result)return result;
            } else if(auto result=accumulate_reduction<output>(value,left,right,params);!result)return result;
        }
        return {};
    }
    static status merge(workspace_type& into_row, workspace_type const& from_row) {
        auto& into=row_result(into_row);auto const& from=row_result(from_row);
        template for (constexpr auto output : std::define_static_array(std::span(plan.outputs.data(), plan.output_count))) {
            if constexpr (output.function != detail::aggregate::none && !detail::moment_aggregate(output.function)) {
                constexpr auto member = result_member<output.identifier>();
                if constexpr (output.function == detail::aggregate::count) {
                    if (!fold<output.function>(into.[:member:], from.[:member:])) return std::unexpected(error::numeric_overflow);
                } else if (from.[:member:] && !fold<output.function>(into.[:member:], *from.[:member:])) return std::unexpected(error::numeric_overflow);
            }
        }
        return {};
    }
    template<detail::output_field Output,class Acc,class Left,class Right>
    static status accumulate_reduction(Acc& acc,Left const& left,Right const& right,parameters const& params) {
        if constexpr(Output.filter_root!=detail::max_boolean_nodes)if(!evaluate<Output.filter_root>(left,right,params))return {};
        if constexpr(Output.function==detail::aggregate::count) {
            if constexpr(!Output.aggregate_star)if(!detail::present(output_value<Output>(left,right,params)))return {};
            return fold<Output.function>(acc,std::int64_t{1})?status{}:status(std::unexpected(error::numeric_overflow));
        } else if constexpr(Output.function==detail::aggregate::string_agg) {
            constexpr auto pair=plan.syntax.scalars[Output.argument];
            auto const value=scalar_value<pair.first>(left,right,params);
            auto const separator=scalar_value<pair.second>(left,right,params);
            std::optional<std::string_view> text;
            if(detail::present(value))text=std::string_view(detail::unbox(value));
            return acc.append(text,separator);
        } else if constexpr(Output.function==detail::aggregate::array_agg)return acc.append(output_value<Output>(left,right,params));
        else {
            auto const value=output_value<Output>(left,right,params);
            if constexpr(detail::moment_aggregate(Output.function))
                return (!detail::present(value) || acc.append(detail::unbox(value)))?status{}:status(std::unexpected(error::numeric_overflow));
            else return (!detail::present(value) || fold<Output.function>(acc,detail::unbox(value)))?status{}:status(std::unexpected(error::numeric_overflow));
        }
    }
    template<class Left,class Right>static status accumulate_row(workspace_type& row,Left const& left,Right const& right,parameters const& params) {
        if(auto result=accumulate(row,left,right,params);!result)return result;
        template for(constexpr auto i:std::views::iota(std::size_t{},plan.reduction_count)) {
            if constexpr(detail::moment_aggregate(plan.reductions[i].function)) {
                if constexpr(owns_moment(plan.output_count+i))if(auto result=accumulate_reduction<plan.reductions[i]>(row.moments.[:moment_member<moment_slot(plan.output_count+i)>():],left,right,params);!result)return result;
            } else if(auto result=accumulate_reduction<plan.reductions[i]>(row.reductions.[:reduction_member<i>():],left,right,params);!result)return result;
        }
        template for(constexpr auto i:std::views::iota(std::size_t{},distinct_reductions.size())) {
            if constexpr(distinct_reductions[i].owns_key) {
                constexpr auto output=distinct_reductions[i].output;
                constexpr auto field=ctdb::detail::members<distinct_arguments>()[distinct_reductions[i].key];
                if constexpr(output.filter_root==detail::max_boolean_nodes)row.distinct.[:field:]=output_value<output>(left,right,params);
                else if(evaluate<output.filter_root>(left,right,params))row.distinct.[:field:]=output_value<output>(left,right,params);
            }
        }
        return {};
    }
    static status merge_row(workspace_type& into,workspace_type const& from) {
        if(auto result=merge(into,from);!result)return result;
        template for(constexpr auto i:std::views::iota(std::size_t{},moment_count)) {
            auto const result=into.moments.[:moment_member<i>():].merge(from.moments.[:moment_member<i>():]);
            if constexpr(std::same_as<decltype(result),status const>) {if(!result)return result;}
            else if(!result)return std::unexpected(error::numeric_overflow);
        }
        template for(constexpr auto i:std::views::iota(std::size_t{},plan.reduction_count)) {
            constexpr auto function=plan.reductions[i].function;
            if constexpr(!detail::moment_aggregate(function)) {
                auto& a=into.reductions.[:reduction_member<i>():];auto const& b=from.reductions.[:reduction_member<i>():];
                if constexpr(function==detail::aggregate::count) {if(!fold<function>(a,b))return std::unexpected(error::numeric_overflow);}
                else if(b && !fold<function>(a,*b))return std::unexpected(error::numeric_overflow);
            }
        }
        return {};
    }
    template<detail::aggregate Function,class State,class Assign>
    static bool finish_moment(State const& state,Assign&& assign,status& valid) {
        if(!state.count)return true;
        if constexpr(std::same_as<State,ctdb::detail::numeric_moments>) {
            constexpr bool sample=Function==detail::aggregate::variance_sample || Function==detail::aggregate::stddev_sample;
            constexpr bool root=Function==detail::aggregate::stddev_population || Function==detail::aggregate::stddev_sample;
            auto const value=state.template finish<sample,root>();
            if(!value){valid=std::unexpected(error::numeric_overflow);return false;}
            assign(*value);
        } else if constexpr(detail::statistical_aggregate(Function))assign(state.template finish<Function>());
        else if constexpr(std::same_as<State,integer_average_state> || std::same_as<State,decimal_average_state>) {
            auto value=state.finish();
            if(!value) {valid=std::unexpected(error::numeric_overflow);return false;}
            assign(*value);
        } else assign(state.finish());
        return true;
    }
    static bool finish_row(workspace_type& row,parameters const& params,std::int64_t count,status& valid) {
        template for(constexpr auto i:std::views::iota(std::size_t{},plan.output_count)) {
            if constexpr(detail::moment_aggregate(plan.outputs[i].function)) {
                auto const& state=row.moments.[:moment_member<moment_slot(i)>():];
                auto assign=[&](auto value){row_result(row).[:result_member<plan.outputs[i].identifier>():]=value;};
                if(!finish_moment<plan.outputs[i].function>(state,assign,valid))return false;
            }
        }
        template for(constexpr auto i:std::views::iota(std::size_t{},plan.reduction_count)) {
            if constexpr(detail::moment_aggregate(plan.reductions[i].function)) {
                auto const& state=row.moments.[:moment_member<moment_slot(plan.output_count+i)>():];
                auto assign=[&](auto value){row.reductions.[:reduction_member<i>():]=value;};
                if(!finish_moment<plan.reductions[i].function>(state,assign,valid))return false;
            }
        }
        auto const mask=[&] {
            if constexpr(plan.syntax.expanded_grouping)return grouping_masks[row.grouping.set];
            else return std::numeric_limits<std::uint64_t>::max();
        }();
        grouped_values const context{row_result(row),row_reductions(row),count,mask};
        if constexpr(plan.syntax.having_root!=detail::max_boolean_nodes) {
            auto const accepted=checked_truth<plan.syntax.having_root>(context,context,params,valid);
            if(!valid || accepted!=detail::truth::yes)return false;
        }
        template for(constexpr auto output:std::define_static_array(std::span(plan.outputs.data(),plan.output_count))) {
            if constexpr(output.expression!=detail::max_scalar_nodes && output_grouping_key(output)==detail::max_columns) {
                auto value=evaluate_scalar<output.expression,true>(context,context,params);
                if(!value) {valid=std::unexpected(value.error());return false;}
                row_result(row).[:result_member<output.identifier>():]=std::move(*value);
            }
        }
        return true;
    }
    static consteval auto comparison_keys(bool distinct) {
        std::vector<detail::bound_ordering> keys;
        if(distinct)for(std::size_t i=0;i<plan.visible_count;++i)keys.push_back({i,false,true});
        else for(auto i:std::span(plan.grouping.data(),plan.grouping_count))keys.push_back({i,false,true});
        return keys;
    }
    enum class key_order { distinct, grouping, ordering, distinct_on, distinct_on_order };
    template<key_order Mode>
    static std::strong_ordering compare_rows(evaluation_type const& left,evaluation_type const& right) {
        static constexpr auto keys=[] consteval {
            if constexpr(Mode==key_order::ordering)return std::define_static_array(std::span(plan.ordering.data(),plan.syntax.ordering_count));
            else if constexpr(Mode==key_order::distinct_on || Mode==key_order::distinct_on_order) {
                std::vector<detail::bound_ordering> keys;
                if constexpr(Mode==key_order::distinct_on_order)
                    for(auto key:std::span(plan.ordering.data(),plan.syntax.ordering_count))keys.push_back(key);
                for(auto key:std::span(plan.distinct_keys.data(),plan.distinct_count))
                    if(!std::ranges::contains(keys,key,&detail::bound_ordering::output))keys.push_back({key,false,false});
                return std::define_static_array(keys);
            } else return std::define_static_array(comparison_keys(Mode==key_order::distinct));
        }();
        template for(constexpr auto key:keys) {
            constexpr auto member=result_member<plan.outputs[key.output].identifier>();
            auto const& a=left.[:member:];auto const& b=right.[:member:];
            if(detail::present(a)!=detail::present(b))
                return detail::present(a)==key.nulls_first ? std::strong_ordering::greater : std::strong_ordering::less;
            if(detail::present(a)) {
                auto const order=detail::unbox(a)<=>detail::unbox(b);
                if(order!=0)return key.descending ? 0<=>order : order;
            }
        }
        return std::strong_ordering::equal;
    }
    static auto select_distinct_on(auto rows) {
        sort_rows(rows,[](auto const& a,auto const& b) {
            return compare_rows<key_order::distinct_on_order>(row_result(a),row_result(b))<0;
        });
        auto const removed=std::ranges::unique(rows,[](auto const& a,auto const& b) {
            return compare_rows<key_order::distinct_on>(row_result(a),row_result(b))==0;
        });
        return rows.first(static_cast<std::size_t>(removed.begin()-rows.begin()));
    }
    static auto distinct_compare(evaluation_type const& left,evaluation_type const& right) {
        return compare_rows<key_order::distinct>(left,right);
    }
    static bool distinct_less(evaluation_type const& left,evaluation_type const& right) {return distinct_compare(left,right)<0;}
    static std::strong_ordering compare_groups(workspace_type const& left,workspace_type const& right) {
        if constexpr(plan.syntax.expanded_grouping)if(auto order=left.grouping.set<=>right.grouping.set;order!=0)return order;
        return compare_rows<key_order::grouping>(row_result(left),row_result(right));
    }
    // Bound adapters may expose only scans. The caller retains the residual
    // predicate, so an unavailable index changes cost, never query semantics.
    template<class Table,class Key,class Action>
    static bool visit_key_or_scan(Table const& table,Key const& key,Action&& action) {
        return (execution::scan(table) | execution::prefer(execution::by_key(key),execution::full_scan))
            .for_each_while(std::forward<Action>(action));
    }
    template<class Table,std::size_t... I>
    static constexpr auto unique_access_strategy(Table const& table,parameters const& params,std::index_sequence<I...>) {
        using Row=[:Catalog::row(plan.tables[0]):];
        if constexpr(!execution::unique_lookup_source<Table,Row,
            detail::member<Catalog>(plan,plan.conditions[unique_lookup.conditions[I]].left)...>)
            return execution::scan(table);
        else {
            Row probe{};
            bool possible=true;
            template for(constexpr auto index:std::views::iota(std::size_t{0},unique_lookup.size)) {
                constexpr auto condition=plan.conditions[unique_lookup.conditions[index]];
                constexpr auto field=detail::member<Catalog>(plan,condition.left);
                using Key=[:ctdb::detail::scalar_type(std::meta::type_of(field)):];
                if constexpr(condition.syntax.op==detail::comparison::is_null) {
                    if constexpr(!ctdb::detail::nullable_type(std::meta::type_of(field)))possible=false;
                } else {
                    auto const& value=literal_rhs<condition>(params);
                    if(!detail::present(value))possible=false;
                    else {
                        auto const& scalar=detail::unbox(value);
                        if constexpr(std::integral<Key> && !std::same_as<Key,bool>) {
                            if(std::in_range<Key>(scalar))probe.[:field:]=static_cast<Key>(scalar);
                            else possible=false;
                        } else if constexpr(ctdb::detail::packed_bits<Key>) {
                            if(scalar.size()<=Key::capacity)probe.[:field:]=Key(scalar);else possible=false;
                        } else probe.[:field:]=Key(scalar);
                    }
                }
            }
            auto access=execution::scan(table) | execution::prefer(
                execution::by_unique<detail::member<Catalog>(plan,plan.conditions[unique_lookup.conditions[I]].left)...>(probe),
                execution::full_scan);
            return std::move(access) | execution::when(possible);
        }
    }
public:
    // Compile-time access generation for the actual bound storage adapter. This
    // produces candidates; WHERE and checked SQL evaluation remain downstream.
    template<class Table> requires(plan.syntax.relation_count!=0)
    static constexpr auto access_strategy(Table const& table,parameters const& params) {
        static_assert(std::meta::dealias(^^typename Table::row_type)==std::meta::dealias(Catalog::row(plan.tables[0])),
            "ctdb SQL: access strategy source type does not match catalog");
        if constexpr (uses_primary_key_lookup) {
            constexpr auto condition = plan.conditions[primary_key_condition];
            using Key = [:detail::column_type<Catalog>(plan, condition.left):];
            Key key{};
            bool possible=true;
            // A wider equality literal cannot match this key. Do not narrow it
            // before probing (e.g. INTEGER id = 4294967297 must not probe 1).
            if constexpr(condition.syntax.right.kind==detail::operand_kind::parameter) {
                auto const& value=params.[:param_member<condition.syntax.right.parameter>():];
                possible=detail::present(value);
                if(possible)key=detail::unbox(value);
            } else if constexpr(std::in_range<Key>(condition.syntax.right.integer))
                key=static_cast<Key>(condition.syntax.right.integer);
            else possible=false;
            return execution::scan(table) | execution::prefer(execution::by_key(key),execution::full_scan)
                | execution::when(possible);
        } else if constexpr(uses_unique_key_lookup)
            return unique_access_strategy(table,params,std::make_index_sequence<unique_lookup.size>{});
        else return execution::scan(table);
    }
    template<class Table> static auto access_strategy(Table const&&,parameters const&)=delete;
private:
    template<class Table,class Action>
    static bool visit_left(Table const& table,parameters const& params,Action&& action) {
        return access_strategy(table,params).for_each_while(std::forward<Action>(action));
    }
    template<std::size_t Target,auto Lookup,class Table,class Driver,class Action,std::size_t... I>
    static bool visit_unique_join(Table const& table,Driver const& driver,Action&& action,std::index_sequence<I...>) {
        using Row=[:Catalog::row(plan.tables[Target]):];
        if constexpr(!execution::unique_lookup_source<Table,Row,
            detail::member<Catalog>(plan,Lookup.target[I])...>)
            return execution::scan(table).for_each_while(std::forward<Action>(action));
        else {
            Row probe{};
            bool possible=true;
            template for(constexpr auto i:std::views::iota(std::size_t{},Lookup.size)) {
                constexpr auto field=detail::member<Catalog>(plan,Lookup.target[i]);
                auto const& value=get<Lookup.source[i]>(driver,driver);
                if(!detail::present(value))possible=false;
                else probe.[:field:]=detail::unbox(value);
            }
            auto access=execution::scan(table) | execution::prefer(
                execution::by_unique<detail::member<Catalog>(plan,Lookup.target[I])...>(probe),
                execution::full_scan);
            return (std::move(access) | execution::when(possible)).for_each_while(std::forward<Action>(action));
        }
    }
    template<class Tuple>struct joined_rows {
        Tuple rows;
        template<std::size_t Index,class Row,class Action>
        bool with(Row const& row,Action const& action) {
            auto& slot=std::get<Index>(rows);
            // Tables can publish temporary borrowed row headers. Clear their
            // pointers before the callback returns, including on exceptions.
            struct reset {Row const*& slot;~reset(){slot=nullptr;}} lifetime{slot};
            slot=&row;
            return action();
        }
    };
    static auto empty_join_rows() {
        return []<std::size_t... I>(std::index_sequence<I...>) {
            return joined_rows{std::tuple{static_cast<[:Catalog::row(plan.tables[I]):] const*>(nullptr)...}};
        }(std::make_index_sequence<plan.syntax.relation_count>{});
    }
    template<std::size_t Node,class Rows>static void clear_join_rows(Rows& rows) {
        constexpr auto node=plan.syntax.joins[Node];
        template for(constexpr auto i:std::views::iota(node.first,node.last))std::get<i>(rows.rows)=nullptr;
    }
    // A compile-time join tree streams borrowed row pointers. RIGHT/FULL find
    // unmatched right rows by rescanning the left subtree, without a bitmap or
    // materialized Cartesian product. Early-stop and checked errors propagate.
    template<std::size_t Target,auto Roots,auto Bound,class Table,class Rows,class Action>
    static bool visit_tree_source(Table const& table,Rows const& rows,Action const& action,parameters const& params) {
        using Row=typename Table::row_type;
        constexpr auto primary=detail::tree_join_source<Roots,Bound,Catalog>(plan,Target,ctdb::detail::key_member<Row>());
        if constexpr(primary.has_value()) {
            auto const& value=get<*primary>(rows,rows);
            if(!detail::present(value))return true;
            return visit_key_or_scan(table,detail::unbox(value),action);
        } else {
            constexpr auto lookup=detail::tree_unique_join<Catalog,plan,Target,Roots,Bound>();
            if constexpr(lookup.size!=0)
                return visit_unique_join<Target,lookup>(table,rows,action,std::make_index_sequence<lookup.size>{});
            else if constexpr(Target==0)return visit_left(table,params,action);
            else return execution::scan(table).for_each_while(action);
        }
    }
    template<std::size_t Node,auto Roots=std::array<std::size_t,0>{},auto Bound=std::array<bool,plan.syntax.relation_count>{},class Database,class Rows,class Action>
    static bool visit_join_tree(Database const& db,parameters const& params,Rows& rows,Action const& action,[[maybe_unused]] status* checked) {
        constexpr auto node=plan.syntax.joins[Node];
        if constexpr(node.leaf()) {
            auto const& table=std::get<plan.tables[node.first]>(db.tables);
            auto visit=[&](auto const& row) {return rows.template with<node.first>(row,action);};
            return visit_tree_source<node.first,Roots,Bound>(table,rows,visit,params);
        } else {
            auto drive=[&]<std::size_t Driving,std::size_t Other,bool Unmatched,bool Extend>() {
                auto driver=[&] {
                    bool matched=false;
                    auto probe=[&] {
                        bool const match=(checked?checked_truth<node.predicate>(rows,rows,params,*checked)
                            :evaluate_truth<node.predicate>(rows,rows,params))==detail::truth::yes;
                        if(checked && !*checked)return false;
                        if(!match)return true;
                        matched=true;
                        if constexpr(Unmatched)return false;
                        else return action();
                    };
                    bool const proceed=visit_join_tree<Other,detail::join_predicates<Roots,node.predicate>(),
                        detail::joined_relations<Bound,plan.syntax.joins[Driving]>()>(db,params,rows,probe,checked);
                    if(checked && !*checked)return false;
                    if constexpr(Unmatched) {if(matched)return true;}
                    if(!proceed)return false;
                    if constexpr(Extend)if(!matched){clear_join_rows<Other>(rows);return action();}
                    return true;
                };
                return visit_join_tree<Driving,Roots,Bound>(db,params,rows,driver,checked);
            };
            if constexpr(node.kind==detail::join_kind::right)
                return drive.template operator()<node.right,node.left,false,true>();
            else {
                if(!drive.template operator()<node.left,node.right,false,
                    node.kind==detail::join_kind::left || node.kind==detail::join_kind::full>())return false;
                if constexpr(node.kind==detail::join_kind::full)
                    return drive.template operator()<node.right,node.left,true,true>();
                else return true;
            }
        }
    }

    template<std::size_t Index> struct values_row {static constexpr std::size_t ordinal=Index;};
    template<class Database, class Action>
    static bool visit_rows(Database const& db, parameters const& params, Action&& action,status* checked=nullptr) {
        if constexpr(plan.syntax.values_rows!=0) {
            template for(constexpr auto row:std::views::iota(std::size_t{},plan.syntax.values_rows)) {
                values_row<row> value;
                if(!action(value,value))return false;
            }
            return true;
        } else if constexpr(plan.syntax.relation_count==0) {
            struct unit_row {};
            return action(unit_row{},unit_row{});
        } else if constexpr(plan.syntax.relation_count==1)
            return visit_left(std::get<plan.tables[0]>(db.tables),params,[&](auto const& row){return action(row,row);});
        else if constexpr(plan.syntax.relation_count>=2) {
            auto rows=empty_join_rows();
            constexpr auto roots=detail::join_where_roots(plan.syntax);
            return visit_join_tree<plan.syntax.join_tree,roots>(db,params,rows,[&]{return action(rows,rows);},checked);
        }    }

    template<detail::row_count Count,bool Limit=false>
    static std::expected<std::int64_t,error> count_value(parameters const& params) {
        constexpr auto null_value=Limit?std::numeric_limits<std::int64_t>::max():0;
        if constexpr(Count.parameter)return params.[:param_member<Count.parameter_index>():].value_or(null_value);
        else if constexpr(Count.expression!=detail::max_scalar_nodes) {
            struct unit_row {};
            return evaluate_scalar<Count.expression,true>(unit_row{},unit_row{},params).transform([](auto const& value) {
                return detail::present(value)?static_cast<std::int64_t>(detail::unbox(value)):null_value;
            });
        } else return Count.value;
    }
    static bool less(evaluation_type const& left,evaluation_type const& right) {
        return compare_rows<key_order::ordering>(left,right)<0;
    }
    static void sort_rows(auto rows, auto const& compare) {
        detail::sort_workspace(rows,compare);
    }
    static void deduplicate_reductions(auto rows) {
        template for(constexpr auto reduction:distinct_reductions) {
            if constexpr(reduction.owns_key) {
                constexpr auto field=ctdb::detail::members<distinct_arguments>()[reduction.key];
                auto compare=[](auto const& a,auto const& b) {
                    auto const group=compare_groups(a,b);
                    if(group!=0)return group;
                    return a.distinct.[:field:]<=>b.distinct.[:field:];
                };
                sort_rows(rows,[&](auto const& a,auto const& b){return compare(a,b)<0;});
                for(std::size_t j=1;j<rows.size();++j)if(compare(rows[j-1],rows[j])==0) {
                    template for(constexpr auto entry:distinct_reductions) {
                        if constexpr(entry.key==reduction.key) {
                            if constexpr(detail::moment_aggregate(entry.output.function)) {
                                if constexpr(owns_moment(entry.hidden?plan.output_count+entry.index:entry.index))rows[j].moments.[:moment_member<moment_slot(entry.hidden?plan.output_count+entry.index:entry.index)>():]={};
                            } else if constexpr(entry.hidden)rows[j].reductions.[:reduction_member<entry.index>():]={};
                            else row_result(rows[j]).[:result_member<entry.output.identifier>():]={};
                        }
                    }
                }
            }
        }
    }
    template<class Visitor>static bool publish(evaluation_type const& row,Visitor& visitor) {
        if constexpr(std::same_as<evaluation_type,result_type>)return detail::emit(visitor,row);
        else {
            result_type output;
            template for(constexpr auto m:std::define_static_array(ctdb::detail::members<result_type>())) {
                constexpr auto name=detail::make_name(std::meta::identifier_of(m));
                output.[:m:]=row.[:result_member<name>():];
            }
            return detail::emit(visitor,std::as_const(output));
        }
    }
    static consteval std::size_t output_grouping_key(detail::output_field const& output) {
        for(std::size_t i=0;i<plan.output_count;++i)if(plan.outputs[i].identifier==output.identifier)
            return detail::output_grouping_key<Catalog>(plan,i,SQL.view());
        return detail::max_columns;
    }
    static void mask_group(workspace_type& row,std::size_t set) requires(plan.syntax.expanded_grouping) {
        row.grouping.set=static_cast<std::uint16_t>(set);
        auto const mask=grouping_masks[set];
        template for(constexpr auto output:std::define_static_array(std::span(plan.outputs).first(plan.output_count))) {
            constexpr auto key=output_grouping_key(output);
            if constexpr(key!=detail::max_columns && output.grouping_nullable)
                if(!(mask&(std::uint64_t{1}<<key)))row_result(row).[:result_member<output.identifier>():]={};
        }
    }
    template<class Database>static std::expected<std::size_t,error> collect_groups(Database const& db,parameters const& params,[[maybe_unused]] auto workspace) {
        std::size_t size{};status valid;
        if constexpr(reads_input_rows)visit_rows(db,params,[&](auto const& left,auto const& right) {
            if(!matches(left,right,params))return true;
            if constexpr(plan.syntax.expanded_grouping) {
                // Evaluate singleton transitions once, then fan their typed states
                // out to each set. Aggregate arguments and FILTER never see a
                // subtotal's synthetic NULLs.
                if(workspace.size()-size<plan.groups.size) {valid=std::unexpected(error::workspace_exhausted);return false;}
                workspace_type singleton{};
                if(auto result=accumulate_row(singleton,left,right,params);!result) {valid=result;return false;}
                for(std::size_t set=0;set<plan.groups.size;++set) {
                    auto& row=workspace[size++];row=singleton;mask_group(row,set);
                    if constexpr(has_collection_states)row.collection.input=size-1;
                }
            } else {
                if(size==workspace.size()) {valid=std::unexpected(error::workspace_exhausted);return false;}
                auto& row=workspace[size++];row={};
                if constexpr(has_collection_states)row.collection.input=size-1;
                if(auto result=accumulate_row(row,left,right,params);!result) {valid=result;return false;}
            }
            return true;
        });
        if(!valid)return std::unexpected(valid.error());
        return size;
    }
    template<class Deliver>static status finish_groups(parameters const& params,Deliver& deliver,auto workspace,std::size_t size) {
        bool const empty_input=size==0;
        if constexpr(plan.syntax.expanded_grouping)if(empty_input) {
            for(std::size_t set=0;set<plan.groups.size;++set)if(grouping_masks[set]==0) {
                if(size==workspace.size())return std::unexpected(error::workspace_exhausted);
                auto& row=workspace[size++];row={};mask_group(row,set);
            }
        }
        auto rows=workspace.first(size);
        if constexpr(has_distinct_reductions) {
            if constexpr(!plan.syntax.expanded_grouping && !plan.grouping_count)if(rows.empty()) {
                workspace_type empty{};status valid;
                if(finish_row(empty,params,0,valid))deliver(row_result(empty));
                return valid;
            }
            deduplicate_reductions(rows);
        }
        if constexpr(!has_distinct_reductions || has_collection_states)sort_rows(rows,[](auto const& a,auto const& b){
            auto const order=compare_groups(a,b);
            if constexpr(has_collection_states)if(order==0)return a.collection.input<b.collection.input;
            return order<0;
        });
        std::size_t groups{};
        std::int64_t group_count{};
        status valid;
        auto finish_group = [&] {
            if(groups && !finish_row(rows[groups-1],params,group_count,valid))--groups;
        };
        for (std::size_t i = 0; i < rows.size(); ++i) {
            if (groups && compare_groups(rows[groups-1],rows[i])==0) {
                if(auto result=merge_row(rows[groups-1],rows[i]);!result)return result;
                if constexpr (plan.hidden_count)
                    if (!fold<detail::aggregate::count>(group_count, std::int64_t{1}))
                        return std::unexpected(error::numeric_overflow);
            } else {
                finish_group();
                if(!valid)return valid;
                if (groups != i) rows[groups] = rows[i];
                ++groups;
                group_count = empty_input?0:1;
            }
        }
        finish_group();
        if(!valid)return valid;
        rows = rows.first(groups);
        if constexpr(plan.syntax.distinct && !plan.distinct_count && (plan.syntax.expanded_grouping || [] consteval {
            for(auto key:std::span(plan.grouping.data(),plan.grouping_count))if(key>=plan.visible_count)return true;
            return false;
        }())) {
            sort_rows(rows,[](auto const& a,auto const& b){return distinct_less(row_result(a),row_result(b));});
            auto const removed=std::ranges::unique(rows,[](auto const& a,auto const& b){return distinct_compare(row_result(a),row_result(b))==0;});
            rows=rows.first(static_cast<std::size_t>(removed.begin()-rows.begin()));
        }
        if constexpr(plan.distinct_count)rows=select_distinct_on(rows);
        else if constexpr (plan.syntax.ordering_count != 0) sort_rows(rows,[](auto const& a,auto const& b){return less(row_result(a),row_result(b));});
        for (auto const& row : rows) if (!deliver(row_result(row))) break;
        return {};
    }
    template<class Database,class Deliver>static status execute_grouped(Database const& db,parameters const& params,Deliver& deliver,auto workspace) {
        auto const size=collect_groups(db,params,workspace);
        if(!size)return std::unexpected(size.error());
        return finish_groups(params,deliver,workspace,*size);
    }
    template<class Database,class Deliver>static status execute_reduction(Database const& db,parameters const& params,Deliver& deliver) {
        workspace_type aggregate{};
        std::int64_t group_count{};
        status valid;
        if constexpr(reads_input_rows)visit_rows(db, params, [&](auto const& left, auto const& right) {
            if (!matches(left, right, params)) return true;
            valid = accumulate_row(aggregate, left, right, params);
            if constexpr (plan.hidden_count)
                if(valid && !fold<detail::aggregate::count>(group_count,std::int64_t{1}))valid=std::unexpected(error::numeric_overflow);
            return bool(valid);
        });
        if(!valid)return valid;
        status final;
        if(finish_row(aggregate,params,group_count,final))deliver(row_result(aggregate));
        if(!final)return final;
        return {};
    }
    template<class Database,class Deliver>static status execute_ordered(Database const& db,parameters const& params,Deliver& deliver,auto workspace,std::uint64_t offset,std::uint64_t remaining) {
        std::size_t size=0;
        bool enough=true;
        // Both counts were validated as nonnegative int64 values, so their
        // sum fits uint64. Only select a heap when all K slots are available;
        // otherwise retain full-sort behavior (small actual inputs can fit).
        const std::uint64_t prefix=offset+remaining;
        const bool bounded=!plan.syntax.with_ties && !plan.distinct_count && !plan.syntax.limit.all && prefix<=workspace.size();
        const auto capacity=bounded ? static_cast<std::size_t>(prefix) : workspace.size();
        visit_rows(db, params, [&](auto const& left, auto const& right) {
            if (!matches(left,right,params)) return true;
            if (size<capacity) {
                workspace[size++]=project(left,right,params);
                if (bounded) std::ranges::push_heap(workspace.first(size),less);
            } else if (bounded) {
                auto candidate=project(left,right,params);
                if (less(candidate,workspace.front())) {
                    auto rows=workspace.first(size);
                    std::ranges::pop_heap(rows,less);
                    rows.back()=candidate;
                    std::ranges::push_heap(rows,less);
                }
            } else { enough=false; return false; }
            return true;
        });
        if (!enough) return std::unexpected(error::workspace_exhausted);
        auto rows=workspace.first(size);
        if constexpr(plan.distinct_count)rows=select_distinct_on(rows);
        else if (bounded) std::ranges::sort_heap(rows,less);
        else sort_rows(rows,less);
        for (auto const& row : rows) if (!deliver(row)) break;
        return {};
    }
    template<class Database,class Deliver>static status execute_streaming(Database const& db,parameters const& params,Deliver& deliver,std::uint64_t& offset) {
        if constexpr(plan.syntax.relation_count==1) {
            auto rows=access_strategy(std::get<plan.tables[0]>(db.tables),params)
                | execution::filter([&](auto const& row){return matches(row,row,params);})
                | execution::drop(std::exchange(offset,0))
                | execution::transform([&](auto const& row){return project(row,row,params);});
            rows.for_each_while(deliver);
        } else visit_rows(db,params,[&](auto const& left,auto const& right) {
                if(!matches(left,right,params))return true;
                if(offset){--offset;return true;}
                auto const row=project(left,right,params);
                return deliver(row);
            });
        return {};
    }
    template<class Database, class Visitor>
    static status execute_locked(Database const& db, parameters const& params, Visitor& visitor,
                                 auto workspace, std::uint64_t offset, std::uint64_t remaining) {
        // Ordered workspace rows remain stable through publication. Borrow only
        // the boundary row; no row copy or separately owned tie-key buffer.
        evaluation_type const* boundary=nullptr;
        auto deliver = [&](evaluation_type const& result) {
            if (offset) { --offset; return true; }
            if constexpr(plan.syntax.with_ties) {
                if(!remaining) {
                    if(compare_rows<key_order::ordering>(*boundary,result)!=0)return false;
                } else if(!--remaining)boundary=&result;
                if(!publish(result,visitor))return false;
                return true;
            } else {
                if(!publish(result,visitor))return false;
                if constexpr (!plan.syntax.limit.all) return --remaining != 0;
                return true;
            }
        };
        if constexpr(plan.syntax.expanded_grouping || plan.grouping_count!=0 || has_distinct_reductions)
            return execute_grouped(db,params,deliver,workspace);
        else if constexpr(plan.aggregates)return execute_reduction(db,params,deliver);
        else if constexpr(needs_workspace)return execute_ordered(db,params,deliver,workspace,offset,remaining);
        else return execute_streaming(db,params,deliver,offset);
    }

public:
    static std::expected<std::pair<std::int64_t,std::int64_t>,error> execution_counts(parameters const& params) {
        auto const offset=count_value<plan.syntax.offset>(params);
        if(!offset)return std::unexpected(offset.error());
        auto const limit=count_value<plan.syntax.limit,true>(params);
        if(!limit)return std::unexpected(limit.error());
        if(*offset<0 || *limit<0)return std::unexpected(error::invalid_pagination);
        return std::pair{*offset,*limit};
    }
    static std::expected<bool,error> execution_needs_input(parameters const& params) {
        auto const counts=execution_counts(params);
        if(!counts)return std::unexpected(counts.error());
        if constexpr(!reads_input_rows)return false;
        else if constexpr(plan.syntax.limit.all)return true;
        else return counts->second!=0;
    }
    // Sorting, grouping and DISTINCT use caller-provided, constructed result objects. No fallback allocator.
    template<class... Tables, class Visitor>
    [[nodiscard]] status execute_workspace(database_view<Catalog, Tables...> const& db, parameters const params,
                                 Visitor&& visitor, auto workspace) const {
        return execute_stage<detail::execution_phase::checked>(db,params,std::forward<Visitor>(visitor),workspace);
    }
private:
    friend struct detail::query_execution_access;
    template<detail::execution_phase Phase,class... Tables,class Visitor>
    [[nodiscard]] status execute_stage(database_view<Catalog, Tables...> const& db, parameters params,
                                 Visitor&& visitor, auto workspace) const {
        if(auto clock=detail::initialize_statement_date(params);!clock)return clock;
        if constexpr(detail::is_access_request<std::remove_cvref_t<Visitor>>) {
            constexpr auto slot=plan.tables[0];
            auto candidates=visitor.operation.template candidates<basic_query>(std::get<slot>(db.tables));
            return execute_stage<Phase>(detail::replace_view<slot,Catalog>(db,candidates),params,visitor.visitor,workspace);
        } else {
        auto const counts=execution_counts(params);
        if(!counts)return std::unexpected(counts.error());
        auto const [offset,limit]=*counts;
        if constexpr (!plan.syntax.limit.all) if (limit == 0) return {};
        if constexpr(!reads_input_rows)
            return execute_locked(db,params,visitor,workspace,static_cast<std::uint64_t>(offset),static_cast<std::uint64_t>(limit));
        status result;
        if constexpr(Phase==detail::execution_phase::checked) {
            result=validate_patterns(params);
            if(!result)return result;
        }
        auto work = [&] {
            if constexpr(Phase==detail::execution_phase::checked) {
                result=validate_text_inputs(db,params);
                if(result)result=validate_expressions(db,params);
            }
            if (result) result = execute_locked(db, params, visitor, workspace,
                static_cast<std::uint64_t>(offset), static_cast<std::uint64_t>(limit));
        };
        detail::pin_sources<read_tables>(db,work);
        return result;
        }
    }
public:
    // Existing streaming APIs stay available where execution cannot fail.
    template<class... Tables, class Visitor> requires (!requires_checked_execution)
    void for_each(database_view<Catalog, Tables...> const& db, parameters const params, Visitor&& visitor) const {
        (void)this->execute(db, params, std::forward<Visitor>(visitor));
    }
    template<class... Tables, class Visitor> requires (parameter_count == 0 && !requires_checked_execution)
    void for_each(database_view<Catalog, Tables...> const& db, Visitor&& visitor) const {
        for_each(db, parameters{}, std::forward<Visitor>(visitor));
    }
};
} // namespace ctdb::sql
#include <ctdb/detail/sql_sources.hpp>
#include <ctdb/detail/sql_derived.hpp>
namespace ctdb::sql {
// A settings layer changes compile-time binding only; the view retains the same
// borrowed tables. Derived sources, CTEs and set operands inherit the catalog policy.
template<fixed_string SQL,class Catalog,date_order Order>struct configured_query:query<SQL,configured_catalog<Catalog,Order>> {
    using base=query<SQL,configured_catalog<Catalog,Order>>;
    template<class Database,class... Args>[[nodiscard]] status execute(Database const& db,Args&&... args) const {
        auto const view=std::apply([](auto&... tables){return bind<configured_catalog<Catalog,Order>>(tables...);},db.tables);
        return base{}.execute(view,std::forward<Args>(args)...);
    }
};
namespace detail {
template<class Definition,std::size_t Index> struct check_expression {
    static constexpr auto descriptor=Definition::definition.checks[Index];
    static constexpr auto sql=[] consteval {
        text result;result.add("SELECT (");
        result.add(Definition::sql_text.substr(descriptor.begin,descriptor.size));
        result.add(") IS NOT FALSE AS valid FROM ");result.quoted(Definition::definition.identifier);
        return result;
    }();
    static constexpr auto table_name=make_text(Definition::table_name());
    using row_type=typename Definition::row_type;
    using catalog_type=catalog<relation<fixed<table_name>(),row_type>>;
    using query_type=query<fixed<sql>(),catalog_type>;
    static_assert(query_type::parameter_count==0,"ctdb SQL: CHECK cannot contain parameters");
    static_assert(!query_type::plan.aggregates,"ctdb SQL: CHECK cannot contain aggregates");
    static_assert(scalar_type(^^decltype(query_type::result_type::valid))==^^bool,"ctdb SQL: CHECK requires a boolean expression");
    static status validate(row_type const& row) {
        single_row<row_type> source{row};
        bool accepted=true;
        auto const result=query_type{}.execute(bind<catalog_type>(source),[&](auto const& output) {
            accepted=!present(output.valid) || unbox(output.valid);
        });
        if(!result)return result;
        return accepted?status{}:std::unexpected(error::check_violation);
    }
};
template<class Definition> consteval void validate_check_definition() {
    template for(constexpr auto index:std::views::iota(std::size_t{},Definition::definition.check_count))
        (void)sizeof(check_expression<Definition,index>);
}
template<class Definition> status validate_checks(typename Definition::row_type const& row) {
    template for(constexpr auto index:std::views::iota(std::size_t{},Definition::definition.check_count)) {
        if constexpr(Definition::definition.checks[index].enforced)
            if(auto result=check_expression<Definition,index>::validate(row);!result)return result;
    }
    return {};
}
}
} // namespace ctdb::sql
