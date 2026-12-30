#pragma once
#include <ctdb/detail/bit_ops.hpp>
#include <ctdb/detail/numeric_moments.hpp>
#include <ctdb/array_value.hpp>
#include <ctdb/detail/to_date.hpp>
#include <limits>
#include <ctdb/ctdb.hpp>
#include <ctdb/exact_integer.hpp>
#include <ctdb/decimal.hpp>
#include <ctdb/detail/sql_parser.hpp>
#include <ctdb/detail/input_validation.hpp>
#include <ctdb/detail/text_ops.hpp>
#include <ctdb/detail/similar.hpp>
#include <ctdb/detail/regular_expression.hpp>
#include <ctdb/detail/scalar_text.hpp>
#include <ctdb/detail/sql_format.hpp>
#include <ctdb/detail/md5.hpp>
#include <ctdb/detail/sha.hpp>
#include <ctdb/detail/hmac.hpp>
#include <algorithm>
#include <charconv>
#include <optional>

namespace ctdb::sql::detail {
using ctdb::detail::nullable_type;
using ctdb::detail::binary_type;
using ctdb::detail::borrowed_payload_type;
// SQL text and target type select one cached literal. Decimal parsing remains
// constant-evaluated; floating parsing retains the platform runtime rounding.
template<class Value,fixed_string SQL,operand Literal>
auto const& fractional_literal() {
    static_assert(Literal.kind==operand_kind::string || Literal.kind==operand_kind::decimal);
    constexpr std::string_view text=std::define_static_string([] consteval {
        if constexpr(Literal.kind==operand_kind::string)return decode_string(SQL.view(),Literal.begin,Literal.size);
        else return literal_number_text(SQL.view().substr(Literal.begin,Literal.size));
    }());
    if constexpr(std::same_as<Value,ctdb::decimal_value>) {
        static constexpr auto parsed=ctdb::detail::text_input<Value>(ctdb::detail::trim_input(text));
        return parsed;
    } else {
        static const auto parsed=ctdb::detail::text_input<Value>(ctdb::detail::trim_input(text));
        return parsed;
    }
}
struct column_handle { std::size_t relation{}, member{}; constexpr auto operator<=>(column_handle const&) const = default; };
struct output_field {
    column_handle source; name identifier; aggregate function{};
    bool aggregate_star{};
    std::size_t filter_root = max_boolean_nodes;
    std::size_t expression=max_scalar_nodes;
    std::size_t argument=max_scalar_nodes;
    bool aggregate_distinct{};
    name sql_identifier{};
    bool grouping_nullable{},is_grouping_key{},grouping_input_nullable{};
};
struct bound_ordering { std::size_t output{}; bool descending{}, nulls_first{}; };
struct bound_condition { column_handle left{}, right{}; predicate syntax; std::size_t left_output{}, right_output{}; ctdb::detail::like_escape escape{}; };
struct bound_scalar {
    std::meta::info type{};
    column_handle source{};
    bool nullable{};
    std::size_t text_bytes{};
    std::size_t reduction=max_scalar_nodes;
    bool aggregate_value{},reduction_bound{},selected_reduction{};
};
struct plan {
    std::array<output_field,max_scalar_nodes> reductions{};
    std::size_t reduction_count{};
    std::array<bound_scalar,max_scalar_nodes> scalars{};
    std::array<std::meta::info,max_parameters> expression_parameters{};
    std::array<std::size_t,max_parameters> expression_parameter_bytes{};
    bool checked_expressions{};
    select_statement syntax;
    std::array<std::size_t, max_relations> tables{};
    std::array<output_field, max_columns> outputs{};
    std::size_t output_count{},visible_count{};
    std::array<bound_condition, max_predicates> conditions{};
    std::array<column_handle, max_parameters> parameter_sources{};
    std::array<bool, max_parameters> parameter_used{}, count_parameters{}, result_parameters{};
    std::array<std::size_t, max_parameters> parameter_outputs{};
    std::size_t parameter_count{};
    bool aggregates{}, hidden_count{};
    std::array<bound_ordering, max_ordering> ordering{};
    std::array<std::size_t,max_ordering> distinct_keys{};
    std::array<bool,max_ordering> distinct_collations{};
    std::size_t distinct_count{};
    std::array<std::size_t, max_columns> grouping{};
    std::size_t grouping_count{};
    grouping_sets groups{};
    std::array<column_handle, max_predicates> text_columns{};
    std::size_t text_column_count{};
};

template<class Catalog> consteval auto reflected_members(plan const& p, std::size_t relation) {
    return std::meta::nonstatic_data_members_of(Catalog::row(p.tables[relation]), std::meta::access_context::current());
}
template<class Catalog> consteval auto member(plan const& p, column_handle c) {
    return reflected_members<Catalog>(p, c.relation)[c.member];
}
template<class Catalog> consteval auto column_type(plan const& p, column_handle c) {
    auto const type=std::meta::dealias(std::meta::type_of(member<Catalog>(p,c)));
    if(null_extended(p.syntax,c.relation) && !ctdb::detail::nullable_type(type))
        return std::meta::substitute(^^std::optional,{type});
    return type;
}
// Only an equality required by the whole WHERE expression can narrow a scan.
// Descend through AND, never through OR or NOT: residual predicates still run.
template<class Catalog> consteval std::size_t lookup_condition(plan const& p, std::size_t node_index) {
    const auto node = p.syntax.boolean_nodes[node_index];
    if (node.kind == boolean_kind::conjunction) {
        const auto left = lookup_condition<Catalog>(p, node.left);
        return left != max_predicates ? left : lookup_condition<Catalog>(p, node.right);
    }
    if (node.kind == boolean_kind::comparison) {
        const auto condition = p.conditions[node.left];
        const auto operand = condition.syntax.right.kind;
        if (condition.syntax.left.expression==max_scalar_nodes && condition.left.relation == 0 && condition.syntax.op == comparison::equal &&
            (operand == operand_kind::parameter || operand == operand_kind::integer) &&
            !std::meta::annotations_of_with_type(member<Catalog>(p, condition.left), ^^ctdb::primary_key).empty())
            return node.left;
    }
    return max_predicates;
}

struct unique_lookup {
    std::size_t size{};
    std::array<std::size_t,max_columns> conditions{};
};
template<class Catalog> consteval std::size_t unique_lookup_condition(plan const& p,std::size_t node_index,
                                                                      std::meta::info field,bool nulls_not_distinct) {
    auto const node=p.syntax.boolean_nodes[node_index];
    if(node.kind==boolean_kind::conjunction) {
        auto const left=unique_lookup_condition<Catalog>(p,node.left,field,nulls_not_distinct);
        return left!=max_predicates?left:unique_lookup_condition<Catalog>(p,node.right,field,nulls_not_distinct);
    }
    if(node.kind==boolean_kind::comparison) {
        auto const condition=p.conditions[node.left];
        auto const operand=condition.syntax.right.kind;
        if(condition.syntax.left.expression==max_scalar_nodes && condition.left.relation==0 && member<Catalog>(p,condition.left)==field) {
            if(condition.syntax.op==comparison::equal &&
               (operand==operand_kind::parameter || operand==operand_kind::integer || operand==operand_kind::string || operand==operand_kind::bits || operand==operand_kind::boolean))return node.left;
            if(nulls_not_distinct && condition.syntax.op==comparison::is_null)return node.left;
        }
    }
    return max_predicates;
}
template<class Catalog,auto const& P> consteval unique_lookup unique_lookup_for() {
    constexpr auto const& p=P;
    if constexpr(p.syntax.relation_count==0 || null_extended(p.syntax,0) || p.syntax.where_root==max_boolean_nodes)return {};
    else {
        using Row=[:Catalog::row(p.tables[0]):];
        for(auto const& key:ctdb::detail::unique_definitions<Row>()) {
            unique_lookup result;
            for(auto field:key.fields) {
                auto const condition=unique_lookup_condition<Catalog>(p,p.syntax.where_root,field,key.nulls_not_distinct);
                if(condition==max_predicates) {result.size=0;break;}
                result.conditions[result.size++]=condition;
            }
            if(result.size)return result;
        }
        return {};
    }
}

struct unique_join {
    std::size_t size{};
    std::array<column_handle,max_columns> source{},target{};
};
template<class Catalog> consteval std::optional<column_handle> unique_join_source(
    plan const& p,std::size_t node_index,std::size_t target,std::meta::info field,std::span<bool const> bound={}) {
    if(node_index==max_boolean_nodes)return {};
    auto const node=p.syntax.boolean_nodes[node_index];
    if(node.kind==boolean_kind::conjunction) {
        if(auto found=unique_join_source<Catalog>(p,node.left,target,field,bound))return found;
        return unique_join_source<Catalog>(p,node.right,target,field,bound);
    }
    if(node.kind!=boolean_kind::comparison)return {};
    auto const& condition=p.conditions[node.left];
    if(condition.syntax.op!=comparison::equal || condition.syntax.left.expression!=max_scalar_nodes ||
       condition.syntax.right.kind!=operand_kind::column)return {};
    auto a=condition.left,b=condition.right;
    if(a.relation!=target)std::swap(a,b);
    if(!bound.empty() && !bound[b.relation])return {};
    // Exact scalar types preserve the index's equality and hashing semantics,
    // particularly for CHAR versus VARCHAR and mixed-width integers.
    if(a.relation==target && b.relation!=target && member<Catalog>(p,a)==field &&
       scalar_type(column_type<Catalog>(p,a))==scalar_type(column_type<Catalog>(p,b)))return b;
    return {};
}

consteval bool numeric_type(std::meta::info type) {return type==std::meta::dealias(^^ctdb::numeric_integer);}
consteval auto sum_type(std::meta::info type) {
    return type==std::meta::dealias(^^typename std::int64_t) || numeric_type(type)
        ? std::meta::dealias(^^ctdb::numeric_integer) : std::meta::dealias(^^typename std::int64_t);
}
template<class Catalog>consteval std::size_t computed_text_budget();
template<class Catalog>consteval std::size_t computed_array_capacity() {
    if constexpr(requires {Catalog::computed_array_elements;}) {
        constexpr auto count=Catalog::computed_array_elements;
        static_assert(std::integral<std::remove_cv_t<decltype(count)>> && count>0 && count<=65536,"ctdb SQL: computed array capacity must be 1..65536");
        return static_cast<std::size_t>(count);
    } else return 256;
}
template<class Catalog>consteval auto array_value_type(std::meta::info element,std::size_t capacity) {
    return std::meta::substitute(^^ctdb::array_value,{element,std::meta::reflect_constant(capacity),std::meta::reflect_constant(computed_text_budget<Catalog>())});
}
template<class Catalog>consteval auto aggregate_result_type(aggregate function,std::meta::info type) {
    if(function==aggregate::array_agg)return array_value_type<Catalog>(type,computed_array_capacity<Catalog>());
    if(function==aggregate::string_agg)return std::meta::dealias(^^std::string_view);
    if(function==aggregate::sum)return type==^^ctdb::floating_value || type==^^ctdb::real_value || type==^^ctdb::decimal_value?type:sum_type(type);
    if(function==aggregate::average)return type==^^ctdb::floating_value || type==^^ctdb::real_value?^^ctdb::floating_value:std::meta::dealias(^^ctdb::decimal_value);
    if(statistical_aggregate(function))return type==^^ctdb::floating_value || type==^^ctdb::real_value?^^ctdb::floating_value:^^ctdb::decimal_value;
    if((function==aggregate::minimum || function==aggregate::maximum) && (type==^^ctdb::varchar_view))
        return std::meta::dealias(^^std::string_view);
    return type;
}
template<class Catalog> consteval auto output_scalar_type(plan const& p, output_field output) {
    if (output.expression!=max_scalar_nodes) return p.scalars[output.expression].type;
    if (output.function == aggregate::count)
        return std::meta::dealias(^^typename std::int64_t);
    auto type=output.argument!=max_scalar_nodes ? p.scalars[output.argument].type : scalar_type(column_type<Catalog>(p, output.source));
    return aggregate_result_type<Catalog>(output.function,type);
}
// Result annotations follow the actual expression/aggregate input, not an
// unrelated source-column placeholder. CTE staging relies on this byte bound.
template<class Catalog> consteval std::size_t output_text_bytes(plan const& p,output_field const& output) {
    if(!borrowed_payload_type(output_scalar_type<Catalog>(p,output)))return 0;
    if(output.function==aggregate::string_agg)return computed_text_budget<Catalog>();
    if(output.expression!=max_scalar_nodes)return p.scalars[output.expression].text_bytes;
    if(output.argument!=max_scalar_nodes)return p.scalars[output.argument].text_bytes;
    return ctdb::detail::text_capacity(member<Catalog>(p,output.source));
}
template<class Catalog> consteval auto result_reference_type(plan const& p, std::size_t index) {
    if (index == max_columns) return std::meta::dealias(^^typename std::int64_t);
    return output_scalar_type<Catalog>(p, p.outputs[index]);
}
consteval auto optional_scalar(std::meta::info type) {return std::meta::substitute(^^std::optional,{scalar_type(type)});}
template<class Catalog> consteval auto parameter_type(plan const& p,std::size_t index) {
    if(p.expression_parameters[index]!=std::meta::info{})return optional_scalar(p.expression_parameters[index]);
    if(p.count_parameters[index])return optional_scalar(^^typename std::int64_t);
    if(p.result_parameters[index])return optional_scalar(result_reference_type<Catalog>(p,p.parameter_outputs[index]));
    return optional_scalar(column_type<Catalog>(p,p.parameter_sources[index]));
}
template<class Catalog> consteval auto output_type(plan const& p, output_field output) {
    if (output.expression!=max_scalar_nodes) {
        auto const& scalar=p.scalars[output.expression];
        bool const nullable=(output.is_grouping_key?output.grouping_input_nullable:scalar.nullable) || output.grouping_nullable;
        return nullable ? std::meta::substitute(^^std::optional,{scalar.type}) : scalar.type;
    }
    if (output.function == aggregate::none) {
        auto const type=column_type<Catalog>(p,output.source);
        return output.grouping_nullable && !nullable_type(type)?std::meta::substitute(^^std::optional,{type}):type;
    }
    auto const type = output_scalar_type<Catalog>(p, output);
    if (output.function != aggregate::none && output.function != aggregate::count)
        return std::meta::substitute(^^std::optional, {type});
    return type;
}
template<class Catalog> consteval auto condition_type(plan const& p, bound_condition const& condition) {
    if(condition.syntax.left.expression!=max_scalar_nodes)return p.scalars[condition.syntax.left.expression].type;
    return condition.syntax.having ? result_reference_type<Catalog>(p, condition.left_output) :
        scalar_type(column_type<Catalog>(p, condition.left));
}
template<class Catalog> consteval std::optional<column_handle> try_resolve(plan const& p, column_ref const& ref) {
    if(ref.ambiguous)throw "ctdb SQL: ambiguous column; qualify it with a table alias";
    if(ref.unavailable)return std::nullopt;
    column_handle result;
    std::size_t matches = 0;
    for (std::size_t r = ref.scope_begin; r < std::min(ref.scope_end,p.syntax.relation_count); ++r) {
        if (ref.qualifier.size && p.syntax.relations[r].alias != ref.qualifier) continue;
        auto fields = reflected_members<Catalog>(p, r);
        if(ref.member_ordinal<fields.size())return column_handle{r,ref.member_ordinal};
        for (std::size_t m = 0; m < fields.size(); ++m) {
            if (column_name_of(fields[m]) == ref.identifier.view()) { result = {r, m}; ++matches; }
        }
    }
    if (!matches) return std::nullopt;
    if (matches > 1) throw "ctdb SQL: ambiguous column; qualify it with a table alias";
    return result;
}
template<class Catalog> consteval column_handle resolve(plan const& p, column_ref const& ref) {
    if (auto column = try_resolve<Catalog>(p, ref)) return *column;
    throw "ctdb SQL: unknown column or relation qualifier";
}
consteval void add_output(plan& p, column_handle column, name identifier, aggregate function = aggregate::none,
                          bool star = false, std::size_t filter = max_boolean_nodes) {
    if (p.output_count == max_columns) throw "ctdb SQL: expanded projection exceeds 64 columns";
    p.outputs[p.output_count++] = {.source=column,.identifier=identifier,.function=function,.aggregate_star=star,.filter_root=filter,.sql_identifier=identifier};
}
consteval bool text_type(std::meta::info type) { return ctdb::detail::borrowed_text_type(type); }
consteval bool bool_type(std::meta::info type) { return type == ^^bool; }
consteval std::size_t scalar_text_bytes(std::meta::info type) {
    return std::meta::extract<std::size_t>(std::meta::substitute(^^ctdb::detail::scalar_text_capacity,{type}));
}
consteval bool fractional_type(std::meta::info type) {
    type=std::meta::dealias(type);
    return type==^^ctdb::decimal_value || type==^^ctdb::floating_value || type==^^ctdb::real_value;
}
consteval bool orderable_scalar_type(std::meta::info type) {
    return ctdb::detail::bit_type(type) || ctdb::detail::fixed_scalar_type(type) || fractional_type(type) || text_type(type) || std::meta::is_integral_type(type) || numeric_type(type) || binary_type(type) || type==^^ctdb::internal_char || type==^^ctdb::time_value || type==^^ctdb::date_value || type==^^ctdb::timestamp_value || type==^^ctdb::zoned_timestamp_value;
}
constexpr bool unary_comparison(comparison op) {
    return op==comparison::is_null || op==comparison::is_unknown || op==comparison::is_true || op==comparison::is_false;
}
constexpr bool pattern_comparison(comparison op) { return op == comparison::regular || op == comparison::like || op == comparison::ilike || op == comparison::similar; }
consteval void supported_comparison(std::meta::info type, comparison op, [[maybe_unused]] bool c_collation = false) {
    if (pattern_comparison(op) && !text_type(type)) throw op==comparison::similar?
        "ctdb SQL: SIMILAR TO requires text columns":"ctdb SQL: LIKE/ILIKE require text columns";
    if (!orderable_scalar_type(type))
        throw "ctdb SQL: comparisons support integral, boolean and text columns only";
}
consteval auto integer_literal_type(std::int64_t value) {
    return std::meta::dealias(std::in_range<std::int32_t>(value) ? ^^typename std::int32_t : ^^typename std::int64_t);
}
consteval void validate_integer(std::meta::info type, std::int64_t value) {
    if(numeric_type(type))return;
    if(type==^^ctdb::oid_value) {
        if(value<0 || static_cast<std::uint64_t>(value)>std::numeric_limits<std::uint32_t>::max())throw "ctdb SQL: integer literal does not fit OID";
        return;
    }
    // Expand supported scalar types to perform range checks without narrowing.
    template for (constexpr auto candidate : std::array{
        ^^signed char, ^^unsigned char, ^^short, ^^unsigned short, ^^int, ^^unsigned int,
        ^^long, ^^unsigned long, ^^long long, ^^unsigned long long}) {
        if (type == candidate) {
            using value_type = [:candidate:];
            if (!std::in_range<value_type>(value)) throw "ctdb SQL: integer literal does not fit column type";
            return;
        }
    }
    throw "ctdb SQL: integer literal requires an integer column";
}
consteval auto common_scalar_type(std::meta::info a,std::meta::info b) {
    if(a==std::meta::info{})return b;
    if(ctdb::detail::array_type(a) && ctdb::detail::array_type(b) && ctdb::detail::array_element(a)==ctdb::detail::array_element(b))
        return std::meta::substitute(^^ctdb::array_value,{ctdb::detail::array_element(a),std::meta::reflect_constant(std::max(ctdb::detail::array_capacity(a),ctdb::detail::array_capacity(b))),std::meta::reflect_constant(std::max(ctdb::detail::array_text_bytes(a),ctdb::detail::array_text_bytes(b)))});
    if(ctdb::detail::bit_type(a) && ctdb::detail::bit_type(b))return ctdb::detail::bit_type_for(std::max(ctdb::detail::bit_capacity(a),ctdb::detail::bit_capacity(b)),ctdb::detail::bit_varying(a) || ctdb::detail::bit_varying(b));
    // NAME can implicitly consume CHAR/VARCHAR; its reverse casts are
    // assignment-only. TEXT and NAME have implicit casts in both directions.
    if((a==^^ctdb::name_view) && (b==^^ctdb::varchar_view || b==^^ctdb::character_view))return a;
    if((b==^^ctdb::name_view) && (a==^^ctdb::varchar_view || a==^^ctdb::character_view))return b;
    // PostgreSQL has implicit casts in both directions for bpchar/text;
    // conditional common-type resolution retains the first known input type.
    if(text_type(a) && text_type(b) && a!=b)return a;
    if(b==std::meta::info{} || a==b)return a;
    // These physical representations share SQL NUMERIC's type identity. Mixing
    // an exact SUM(BIGINT) with a fractional value must preserve its fraction,
    // independently of operand order.
    if(((a==^^ctdb::decimal_value) && numeric_type(b)) || ((b==^^ctdb::decimal_value) && numeric_type(a)))return ^^ctdb::decimal_value;
    if((a==^^ctdb::floating_value) && (b==^^ctdb::decimal_value))return a;
    if((b==^^ctdb::floating_value) && (a==^^ctdb::decimal_value))return b;
    if((a==^^ctdb::real_value) && (b==^^ctdb::floating_value))return b;
    if((b==^^ctdb::real_value) && (a==^^ctdb::floating_value))return a;
    if((a==^^ctdb::real_value) && (b==^^ctdb::decimal_value))return a;
    if((b==^^ctdb::real_value) && (a==^^ctdb::decimal_value))return b;
    auto rank=[](std::meta::info type) {
        if(type==^^ctdb::floating_value)return 6;
        if(type==^^ctdb::real_value)return 5;
        if(type==^^ctdb::decimal_value)return 4;
        if(numeric_type(type))return 4;
        if(type==std::meta::dealias(^^typename std::int16_t))return 1;
        if(type==std::meta::dealias(^^typename std::int32_t))return 2;
        if(type==std::meta::dealias(^^typename std::int64_t))return 3;
        return 0;
    };
    if(rank(a) && rank(b))return rank(a)>rank(b)?a:b;
    throw "ctdb SQL: conditional expression types are incompatible";
}
template<class Catalog> consteval bool same_scalar(plan const&,std::size_t,std::size_t,std::string_view);
template<class Catalog> consteval bool same_filter(plan const&,std::size_t,std::size_t,std::string_view);
template<class Catalog> consteval bool same_reduction_input(plan const& p,output_field const& a,output_field const& b,std::string_view sql) {
    if(a.aggregate_star!=b.aggregate_star || !same_filter<Catalog>(p,a.filter_root,b.filter_root,sql))return false;
    if(a.aggregate_star)return true;
    if(a.argument!=max_scalar_nodes || b.argument!=max_scalar_nodes)return same_scalar<Catalog>(p,a.argument,b.argument,sql);
    return a.source==b.source;
}
template<class Catalog> consteval bool same_reduction(plan const& p,output_field const& a,output_field const& b,std::string_view sql) {
    return a.function==b.function && a.aggregate_distinct==b.aggregate_distinct && same_reduction_input<Catalog>(p,a,b,sql);
}
consteval std::optional<std::string> repeated_literal(select_statement const& syntax,scalar_node const& node,std::string_view sql) {
    auto const text=syntax.scalars[node.first];auto count=syntax.scalars[node.second];
    bool negative=false;
    if(count.kind==scalar_kind::negate || count.kind==scalar_kind::positive) {
        negative=count.kind==scalar_kind::negate;count=syntax.scalars[count.first];
    }
    if(text.kind!=scalar_kind::leaf || (text.value.kind!=operand_kind::string && text.value.kind!=operand_kind::null_value) ||
       count.kind!=scalar_kind::leaf || (count.value.kind!=operand_kind::integer && count.value.kind!=operand_kind::null_value))
        throw "ctdb SQL: REPEAT currently requires text and integer literals";
    auto repetitions=count.value.integer;
    if(negative) {
        if(repetitions==std::numeric_limits<std::int64_t>::min())throw "ctdb SQL: REPEAT count must fit INTEGER";
        repetitions=-repetitions;
    }
    if(count.value.kind==operand_kind::integer && (repetitions>std::numeric_limits<std::int32_t>::max() || repetitions<std::numeric_limits<std::int32_t>::min()))
        throw "ctdb SQL: REPEAT count must fit INTEGER";
    if(text.value.kind==operand_kind::null_value || count.value.kind==operand_kind::null_value)return {};
    auto const value=decode_string(sql,text.value.begin,text.value.size);
    auto const n=repetitions<=0?std::size_t{}:static_cast<std::size_t>(repetitions);
    if(!value.empty() && n>1048576/value.size())throw "ctdb SQL: constant REPEAT exceeds 1 MiB compilation budget";
    std::string result;
    if(!value.empty()) {result.resize(value.size()*n);ctdb::detail::repeat_bytes(value,std::span(result.data(),result.size()));}
    return result;
}
consteval std::string decode_bytea(std::string_view value) {
    std::string bytes;
    if(value.starts_with("\\x")) {
        auto digit=[](char c) {return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:-1;};
        for(std::size_t i=2;i<value.size();) {
            auto const c=value[i++];
            if(c==' ' || c=='\t' || c=='\n' || c=='\r')continue;
            auto const high=digit(c);
            if(high<0 || i==value.size())throw "ctdb SQL: invalid BYTEA hexadecimal input";
            auto const low=digit(value[i++]);
            if(low<0)throw "ctdb SQL: invalid BYTEA hexadecimal input";
            bytes+=static_cast<char>(high*16+low);
        }
    } else {
        for(std::size_t i=0;i<value.size();++i) {
            auto const c=value[i];
            if(c!='\\') {bytes+=c;continue;}
            if(++i==value.size())throw "ctdb SQL: invalid BYTEA escape input";
            if(value[i]=='\\') {bytes+='\\';continue;}
            if(value.size()-i<3 || value[i]<'0' || value[i]>'3' ||
               value[i+1]<'0' || value[i+1]>'7' || value[i+2]<'0' || value[i+2]>'7')
                throw "ctdb SQL: invalid BYTEA escape input";
            bytes+=static_cast<char>((value[i]-'0')*64+(value[i+1]-'0')*8+value[i+2]-'0');i+=2;
        }
    }
    return bytes;
}
constexpr bool binary_constant(scalar_kind kind) {
    return kind==scalar_kind::bytea_literal || kind==scalar_kind::digest || kind==scalar_kind::hmac;
}
// Constant producers own their temporary bytes during planning. Only their final
// TEXT or BYTEA output is promoted into static storage, so borrowed result lifetimes are safe.
consteval std::optional<std::string> constant_digest_input(select_statement const& syntax,std::size_t index,std::string_view sql) {
    auto const node=syntax.scalars[index];
    if(node.kind==scalar_kind::leaf) {
        if(node.value.kind==operand_kind::null_value)return {};
        if(node.value.kind==operand_kind::string)return decode_string(sql,node.value.begin,node.value.size);
    }
    if(node.kind==scalar_kind::repeat)return repeated_literal(syntax,node,sql);
    if(node.kind==scalar_kind::cast && node.cast_type==data_type::text) {
        if(binary_constant(syntax.scalars[node.first].kind))
            throw "ctdb SQL: BYTEA to TEXT casts are unsupported";
        return constant_digest_input(syntax,node.first,sql);
    }
    if(node.kind==scalar_kind::md5) {
        auto const value=constant_digest_input(syntax,node.first,sql);
        if(!value)return {};
        auto const hex=ctdb::detail::md5_hex(*value);
        return std::string(hex.begin(),hex.end());
    }
    if(node.kind==scalar_kind::digest || node.kind==scalar_kind::hmac) {
        bool const keyed=node.kind==scalar_kind::hmac;
        auto const algorithm_index=keyed?node.third:node.second;
        auto const algorithm=syntax.scalars[algorithm_index];
        if(algorithm.kind!=scalar_kind::leaf || (algorithm.value.kind!=operand_kind::string && algorithm.value.kind!=operand_kind::null_value))
            throw "ctdb SQL: DIGEST/HMAC requires a literal algorithm name";
        auto const name=constant_digest_input(syntax,algorithm_index,sql);
        auto input=constant_digest_input(syntax,node.first,sql);
        auto key=keyed?constant_digest_input(syntax,node.second,sql):std::optional(std::string{});
        if(keyed) {
            auto const data_node=syntax.scalars[node.first],key_node=syntax.scalars[node.second];
            auto unknown=[](scalar_node const& n) {return n.kind==scalar_kind::leaf && (n.value.kind==operand_kind::string || n.value.kind==operand_kind::null_value);};
            bool const binary=binary_constant(data_node.kind) || binary_constant(key_node.kind);
            if(binary) {
                if((!binary_constant(data_node.kind) && !unknown(data_node)) || (!binary_constant(key_node.kind) && !unknown(key_node)))
                    throw "ctdb SQL: HMAC data and key must have matching TEXT or BYTEA types";
                if(input && unknown(data_node))input=decode_bytea(*input);
                if(key && unknown(key_node))key=decode_bytea(*key);
            }
        }
        if(!name || !input || !key)return {};
        std::string folded=*name;std::ranges::transform(folded,folded.begin(),lower);
        auto calculate=[&]<std::size_t BlockBytes>(auto hash) {
            auto const bytes=keyed?ctdb::detail::hmac_bytes<BlockBytes>(*input,*key,hash):hash(*input);
            return std::string(bytes.begin(),bytes.end());
        };
        if(folded=="md5")return calculate.template operator()<64>([](auto const& bytes){return ctdb::detail::md5_range(bytes);});
        if(folded=="sha1")return calculate.template operator()<64>([](auto const& bytes){return ctdb::detail::sha1_range(bytes);});
        if(folded=="sha224")return calculate.template operator()<64>([](auto const& bytes){return ctdb::detail::sha2_range<224>(bytes);});
        if(folded=="sha256")return calculate.template operator()<64>([](auto const& bytes){return ctdb::detail::sha2_range<256>(bytes);});
        if(folded=="sha384")return calculate.template operator()<128>([](auto const& bytes){return ctdb::detail::sha2_range<384>(bytes);});
        if(folded=="sha512")return calculate.template operator()<128>([](auto const& bytes){return ctdb::detail::sha2_range<512>(bytes);});
        throw "ctdb SQL: unsupported DIGEST/HMAC algorithm";
    }
    if(node.kind==scalar_kind::bytea_literal) {
        auto const source=syntax.scalars[node.first];
        if(binary_constant(source.kind))
            return constant_digest_input(syntax,node.first,sql);
        if(source.kind!=scalar_kind::md5 && source.kind!=scalar_kind::repeat &&
           !(source.kind==scalar_kind::cast && source.cast_type==data_type::text) &&
           (source.kind!=scalar_kind::leaf || (source.value.kind!=operand_kind::string && source.value.kind!=operand_kind::null_value)))
            throw "ctdb SQL: BYTEA casts currently require constant text or binary input";
        auto const value=constant_digest_input(syntax,node.first,sql);
        if(!value)return {};
        return decode_bytea(*value);
    }
    throw "ctdb SQL: digest functions currently require constant text or BYTEA input";
}
template<class Catalog> consteval std::meta::info infer_scalar_type(plan const&,std::size_t);
template<class Catalog> consteval std::meta::info contextual_scalar_type(plan const&,std::size_t);
struct integer_operand_types {std::meta::info first,second,result;};
// Unknown string inputs have no SQL typmod. Reserve their possible bit width
// without changing the common SQL type; column widths must not truncate them.
consteval auto extend_bit_context(std::meta::info type,scalar_node const& input) {
    if(ctdb::detail::bit_type(type) && input.kind==scalar_kind::leaf && input.value.kind==operand_kind::string)
        return ctdb::detail::bit_type_for(std::max(ctdb::detail::bit_capacity(type),input.value.size*4),ctdb::detail::bit_varying(type));
    return type;
}
constexpr bool arithmetic(scalar_kind kind) {return kind==scalar_kind::add || kind==scalar_kind::subtract || kind==scalar_kind::multiply || division(kind) || unary_arithmetic(kind);}
template<class Catalog>consteval auto specialized_arithmetic_operands(plan const& p,scalar_node const& node) {
    auto a=contextual_scalar_type<Catalog>(p,node.first),b=node.second==max_scalar_nodes?std::meta::info{}:contextual_scalar_type<Catalog>(p,node.second);
    if((a==^^ctdb::pg_lsn_value) || b==^^ctdb::pg_lsn_value) {
        auto const lsn=^^ctdb::pg_lsn_value,numeric=^^ctdb::decimal_value;
        if(a==std::meta::info{})a=node.kind==scalar_kind::add?numeric:lsn;
        if(b==std::meta::info{})b=node.kind==scalar_kind::add?numeric:lsn;
        if(node.kind==scalar_kind::subtract && a==lsn && b==lsn)return integer_operand_types{a,b,numeric};
        if(((node.kind==scalar_kind::add || node.kind==scalar_kind::subtract) && a==lsn && b==numeric) ||
            (node.kind==scalar_kind::add && a==numeric && b==lsn))return integer_operand_types{a,b,lsn};
        throw "ctdb SQL: unsupported PG_LSN operator operands";
    }
    if((a!=^^ctdb::money_value) && b!=^^ctdb::money_value)return integer_operand_types{};
    auto numeric=[](auto t){return t==^^ctdb::floating_value || t==^^ctdb::real_value || (std::meta::is_integral_type(t) && t!=^^bool);};
    if(a==std::meta::info{})a=^^ctdb::money_value;
    if(b==std::meta::info{})b=^^ctdb::money_value;
    bool const both=(a==^^ctdb::money_value) && b==^^ctdb::money_value;
    if(unary_arithmetic(node.kind) || ((node.kind==scalar_kind::add || node.kind==scalar_kind::subtract) && both) ||
       (node.kind==scalar_kind::divide && (a==^^ctdb::money_value) && (both || numeric(b))) ||
       (node.kind==scalar_kind::multiply && !both && (numeric(a) || numeric(b))))
        return integer_operand_types{a,b,both && node.kind==scalar_kind::divide?^^ctdb::floating_value:^^ctdb::money_value};
    throw "ctdb SQL: unsupported MONEY operator operands";
}
template<class Catalog>consteval auto common_expression_type(plan const& p,scalar_node const& node,std::meta::info type) {
    if(node.kind==scalar_kind::conditional || node.kind==scalar_kind::case_branch) {
        auto const first=contextual_scalar_type<Catalog>(p,node.first),second=contextual_scalar_type<Catalog>(p,node.second);
        if(first==^^ctdb::name_view || second==^^ctdb::name_view)type=common_scalar_type(second,first);
    }
    for(auto child:{node.first,node.second})if(child!=max_scalar_nodes)type=extend_bit_context(type,p.syntax.scalars[child]);
    // Mixed REAL arithmetic selects PostgreSQL's DOUBLE PRECISION operators.
    // Conditional common-type resolution still retains REAL where appropriate.
    if(arithmetic(node.kind) && type==^^ctdb::real_value)
        for(auto child:{node.first,node.second}) {
            auto const source=contextual_scalar_type<Catalog>(p,child);
            if(source!=std::meta::info{} && source!=^^ctdb::real_value)
                return ^^ctdb::floating_value;
        }
    return type;
}
template<class Catalog> consteval auto bit_concatenation_operands(plan const& p,scalar_node const& node) {
    auto first=contextual_scalar_type<Catalog>(p,node.first),second=contextual_scalar_type<Catalog>(p,node.second);
    if(ctdb::detail::bit_type(first) && second==std::meta::info{})second=extend_bit_context(first,p.syntax.scalars[node.second]);
    if(ctdb::detail::bit_type(second) && first==std::meta::info{})first=extend_bit_context(second,p.syntax.scalars[node.first]);
    return std::pair(first,second);
}
template<class Catalog> consteval integer_operand_types integer_operands(plan const& p,scalar_node const& node) {
    auto first=contextual_scalar_type<Catalog>(p,node.first);
    auto second=ctdb::detail::integer_unary(node.operation)?std::meta::info{}:contextual_scalar_type<Catalog>(p,node.second);
    auto const integer=std::meta::dealias(^^typename std::int32_t);
    if(ctdb::detail::integer_shift(node.operation)) {
        if(first==std::meta::info{}) {
            if(second!=integer)throw "ctdb SQL: integer operators require an explicitly typed operand";
            first=integer;
        }
        if(second==std::meta::info{})second=integer;
        return {first,second,ctdb::detail::bit_type(first)?ctdb::detail::bit_type_for(ctdb::detail::bit_capacity(first)):first};
    }
    auto common=common_scalar_type(first,second);
    if(ctdb::detail::integer_math(node.operation) && common==std::meta::dealias(^^typename std::int16_t))
        throw "ctdb SQL: GCD/LCM on SMALLINT requires an explicit INTEGER or BIGINT cast";
    if(common==std::meta::info{})throw "ctdb SQL: integer operators require an explicitly typed operand";
    return {common,common,ctdb::detail::bit_type(common)?ctdb::detail::bit_type_for(ctdb::detail::bit_capacity(common)):common};
}
template<class Catalog> consteval std::meta::info contextual_scalar_type(plan const& p,std::size_t index) {
    auto const child=p.syntax.scalars[index];
    if(child.kind==scalar_kind::leaf && child.value.kind==operand_kind::string)return {};
    return infer_scalar_type<Catalog>(p,index);
}

template<class Catalog> consteval void bind_scalar(plan&,std::size_t,std::meta::info,std::string_view);
template<class Catalog>consteval auto reduction_argument_type(plan const& p,column_ref const& ref) {
    bool const typed=ref.function==aggregate::any_value || ref.function==aggregate::array_agg;
    auto const type=ref.expression!=max_scalar_nodes ? (typed?contextual_scalar_type<Catalog>(p,ref.expression):infer_scalar_type<Catalog>(p,ref.expression)) : scalar_type(column_type<Catalog>(p,resolve<Catalog>(p,ref)));
    if(type==std::meta::info{} && ref.function==aggregate::any_value)throw "ctdb SQL: ANY_VALUE requires a typed argument";
    if(type==std::meta::info{} && ref.function==aggregate::array_agg)throw "ctdb SQL: ARRAY_AGG requires a typed argument";
    return type;
}
template<class Catalog> consteval auto reduction_type(plan const& p,column_ref const& ref) {
    if(ref.function==aggregate::count)return std::meta::dealias(^^typename std::int64_t);
    auto type=reduction_argument_type<Catalog>(p,ref);
    if(type==std::meta::info{} && (ref.function==aggregate::minimum || ref.function==aggregate::maximum))
        type=std::meta::dealias(^^std::string_view);
    return aggregate_result_type<Catalog>(ref.function,type);
}
template<class Catalog> consteval output_field bind_reduction(plan& p,column_ref const& ref,std::string_view sql) {
    output_field output{.source={},.identifier={},.function=ref.function,.aggregate_star=ref.aggregate_star,.filter_root=ref.filter_root,.argument=ref.expression,.aggregate_distinct=ref.aggregate_distinct};
    if(!ref.aggregate_star) {
        auto type=reduction_argument_type<Catalog>(p,ref);
        if(type==std::meta::info{})type=std::meta::dealias(^^std::string_view);
        if(ref.expression!=max_scalar_nodes) {
            bind_scalar<Catalog>(p,ref.expression,type,sql);
            if(p.scalars[ref.expression].aggregate_value)throw "ctdb SQL: aggregate calls cannot be nested";
        } else output.source=resolve<Catalog>(p,ref);
        if(ref.function==aggregate::array_agg && (ctdb::detail::array_type(type) || binary_type(type)))throw "ctdb SQL: ARRAY_AGG requires a supported scalar element";
        if(statistical_aggregate(ref.function) && (bool_type(type) || !(fractional_type(type) || numeric_type(type) || std::meta::is_integral_type(type))))
            throw "ctdb SQL: statistical aggregates require numeric input";
        if(ref.function!=aggregate::count && ref.function!=aggregate::any_value && !collection_aggregate(ref.function) && !statistical_aggregate(ref.function)) {
            if(ref.function==aggregate::boolean_and || ref.function==aggregate::boolean_or) {
                if(!bool_type(type))throw "ctdb SQL: boolean aggregates require BOOLEAN columns";
            } else if(!((ref.function==aggregate::minimum || ref.function==aggregate::maximum) && (text_type(type) || fractional_type(type) || ctdb::detail::fixed_scalar_type(type))) &&
                      !((ref.function==aggregate::sum || ref.function==aggregate::average) && (type==^^ctdb::floating_value || type==^^ctdb::real_value || type==^^ctdb::decimal_value)) &&
                      ((!std::meta::is_integral_type(type) && !numeric_type(type)) || bool_type(type)))
                throw "ctdb SQL: integer aggregates require integer columns";
            if(numeric_type(type) && (ref.function==aggregate::bitwise_and || ref.function==aggregate::bitwise_or || ref.function==aggregate::bitwise_xor))
                throw "ctdb SQL: bitwise aggregates require integer columns";
        }
    }
    p.aggregates=true;return output;
}
consteval std::meta::info reflected_type(data_type type) {
    switch(type) {
    case data_type::bit:return ctdb::detail::bit_type_for(1);
    case data_type::varbit:return ctdb::detail::bit_type_for(4096,true);
    case data_type::smallint:return ^^typename std::int16_t;
    case data_type::integer:return ^^typename std::int32_t;
    case data_type::bigint:return ^^typename std::int64_t;
    case data_type::boolean:return ^^bool;
    case data_type::text:return ^^std::string_view;
    case data_type::character:return ^^ctdb::character_view;
    case data_type::varchar:return ^^ctdb::varchar_view;
    case data_type::bytea:return ^^ctdb::bytea_view;
    case data_type::internal_char:return ^^ctdb::internal_char;
    case data_type::decimal:return ^^ctdb::decimal_value;
    case data_type::floating:return ^^ctdb::floating_value;
    case data_type::real:return ^^ctdb::real_value;
    case data_type::time:return ^^ctdb::time_value;
    case data_type::date:return ^^ctdb::date_value;
    case data_type::timestamp:return ^^ctdb::timestamp_value;
    case data_type::name_type:return ^^ctdb::name_view;
    case data_type::money:return ^^ctdb::money_value;
    case data_type::oid:return ^^ctdb::oid_value;
    case data_type::macaddr:return std::meta::dealias(^^ctdb::macaddr_value);
    case data_type::macaddr8:return std::meta::dealias(^^ctdb::macaddr8_value);
    case data_type::pg_lsn:return ^^ctdb::pg_lsn_value;
    default:throw "ctdb SQL: unsupported data type";
    }
}
template<class Catalog>consteval auto array_literal_element(plan const& p,scalar_node const& node) {
    auto type=node.array_cast?std::meta::dealias(reflected_type(node.cast_type)):std::meta::info{};
    if(!node.array_cast)for(auto arg=node.first;arg!=max_scalar_nodes;arg=p.syntax.scalars[arg].second) {
        auto const next=contextual_scalar_type<Catalog>(p,p.syntax.scalars[arg].first);
        if(ctdb::detail::array_type(next))throw "ctdb SQL: multidimensional arrays are unsupported";
        type=common_scalar_type(type,next);
    }
    if(binary_type(type))throw "ctdb SQL: ARRAY requires supported scalar elements";
    if(type==std::meta::info{}) {
        if(node.first==max_scalar_nodes)throw "ctdb SQL: empty ARRAY requires an explicit element type";
        type=std::meta::dealias(^^std::string_view);
    }
    return type;
}
template<class Catalog> struct component_context {
    plan const& value;
    scalar_node const& node;
    consteval auto intrinsic(std::size_t child) const {return contextual_scalar_type<Catalog>(value,child);}
    consteval auto reflected(data_type type) const {return reflected_type(type);}
    consteval bool numeric(std::meta::info type) const {return numeric_type(type);}
    consteval bool fractional(std::meta::info type) const {return fractional_type(type);}
    consteval bool string_literal(std::size_t child) const {
        auto const& scalar=value.syntax.scalars[child];
        return scalar.kind==scalar_kind::leaf && scalar.value.kind==operand_kind::string;
    }
    consteval auto array(std::meta::info element) const {return array_value_type<Catalog>(element,computed_array_capacity<Catalog>());}
};
template<class Catalog> consteval auto describe_component(plan const& value,std::size_t index) {
    auto const& node=value.syntax.scalars[index];
    return visit_scalar_component(node.kind,[&]<class Component>{return Component::describe(component_context<Catalog>{value,node});});
}
constexpr bool binary_scalar(scalar_kind kind) {
    return arithmetic(kind) || kind==scalar_kind::coalesce || extremum(kind) || kind==scalar_kind::nullif ||
        kind==scalar_kind::conditional || kind==scalar_kind::case_branch;
}
template<class Catalog> consteval std::meta::info infer_scalar_type(plan const& p,std::size_t index) {
    auto const node=p.syntax.scalars[index];
    if(component_scalar(node.kind))return describe_component<Catalog>(p,index).result;
    if(arithmetic(node.kind))if(auto const types=specialized_arithmetic_operands<Catalog>(p,node);types.result!=std::meta::info{})return types.result;
    if(node.kind==scalar_kind::array_literal) {
        std::size_t count{};for(auto arg=node.first;arg!=max_scalar_nodes;arg=p.syntax.scalars[arg].second)++count;
        return array_value_type<Catalog>(array_literal_element<Catalog>(p,node),std::max(count,std::size_t{1}));
    }
    if(node.kind==scalar_kind::string_agg_arguments)return std::meta::dealias(^^std::string_view);
    if(node.kind==scalar_kind::to_date || node.kind==scalar_kind::current_date)return ^^ctdb::date_value;
    if(node.kind==scalar_kind::float_math) {
        if(node.float_op==ctdb::detail::float_operation::power) {
            auto const a=contextual_scalar_type<Catalog>(p,node.first),b=contextual_scalar_type<Catalog>(p,node.second);
            if((a==^^ctdb::decimal_value || b==^^ctdb::decimal_value) && (a!=^^ctdb::floating_value) && (b!=^^ctdb::floating_value) && (a!=^^ctdb::real_value) && (b!=^^ctdb::real_value))return ^^ctdb::decimal_value;
        }
        return ^^ctdb::floating_value;
    }
    if(node.kind==scalar_kind::float_from_bits)return reflected_type(node.cast_type);
    if(node.kind==scalar_kind::float_send)return ^^ctdb::bytea_view;
    if(node.kind==scalar_kind::values_column) {
        auto type=std::meta::info{};
        for(std::size_t row=0;row<p.syntax.values_rows;++row)
            type=common_scalar_type(type,contextual_scalar_type<Catalog>(p,p.syntax.values_cells[row*p.syntax.values_columns+node.value.integer]));
        return type==std::meta::info{}?std::meta::dealias(^^std::string_view):type;
    }
    if(node.kind==scalar_kind::grouping)return std::meta::dealias(^^typename std::int32_t);
    if(null_count(node.kind))return std::meta::dealias(^^typename std::int32_t);
    if(node.kind==scalar_kind::sql_format || node.kind==scalar_kind::quote_text || node.kind==scalar_kind::number_format || node.kind==scalar_kind::repeat || node.kind==scalar_kind::md5)return std::meta::dealias(^^std::string_view);
    if(binary_constant(node.kind))return ^^ctdb::bytea_view;
    if(node.kind==scalar_kind::integer_function)return integer_operands<Catalog>(p,node).result;
    if(node.kind==scalar_kind::mac_set7bit)return std::meta::dealias(^^ctdb::macaddr8_value);
    if(numeric_function(node.kind)) {
        auto const source=contextual_scalar_type<Catalog>(p,node.first);
        if(node.kind==scalar_kind::numeric_trunc && ctdb::detail::mac_scalar_type(source))return source;
        if(source==std::meta::info{})return node.second==max_scalar_nodes?^^ctdb::floating_value:^^ctdb::decimal_value;
        if(node.kind==scalar_kind::numeric_sqrt && numeric_type(source))return ^^ctdb::decimal_value;
        if(node.kind==scalar_kind::numeric_cbrt || node.kind==scalar_kind::numeric_float_sqrt || (node.kind==scalar_kind::numeric_sqrt && std::meta::is_integral_type(source)))return ^^ctdb::floating_value;
        if(source==^^ctdb::floating_value || source==^^ctdb::real_value)return ^^ctdb::floating_value;
        return std::meta::is_integral_type(source) || node.second!=max_scalar_nodes?^^ctdb::decimal_value:source;
    }
    if(node.kind==scalar_kind::concatenate) {
        auto const [a,b]=bit_concatenation_operands<Catalog>(p,node);
        if(ctdb::detail::bit_type(a) && ctdb::detail::bit_type(b))return ctdb::detail::bit_type_for(ctdb::detail::bit_capacity(a)+ctdb::detail::bit_capacity(b),true);
    }
    if(node.kind==scalar_kind::string_function) {
        auto const source=contextual_scalar_type<Catalog>(p,node.first);
        if(ctdb::detail::bit_type(source)) {
            if(node.function==ctdb::detail::string_function::bit_count)return std::meta::dealias(^^typename std::int64_t);
            if(ctdb::detail::string_count(node.function))return std::meta::dealias(^^typename std::int32_t);
            auto capacity=ctdb::detail::bit_capacity(source);
            if(node.function==ctdb::detail::string_function::overlay) {
                // Negative extents may overlap the prefix and suffix. Both
                // slices still borrow the input, but the result owns both.
                if(node.fourth!=max_scalar_nodes) {
                    auto const extent=p.syntax.scalars[node.fourth];
                    if(extent.kind!=scalar_kind::leaf || extent.value.kind!=operand_kind::integer || extent.value.integer<0)capacity*=2;
                }
                auto const other=contextual_scalar_type<Catalog>(p,node.second);
                capacity+=ctdb::detail::bit_type(other)?ctdb::detail::bit_capacity(other):std::max(p.syntax.scalars[node.second].value.size*4,std::size_t{1});
            }
            return ctdb::detail::bit_type_for(capacity);
        }
    }
    if(scalar_conversion(node.kind) && bit_data_type(node.cast_type)) {
        auto const source=contextual_scalar_type<Catalog>(p,node.first);
        auto const input=p.syntax.scalars[node.first];
        auto const capacity=node.cast_width?node.cast_width:ctdb::detail::bit_type(source)?ctdb::detail::bit_capacity(source):input.kind==scalar_kind::leaf && input.value.kind==operand_kind::string?std::max(input.value.size*4,std::size_t{1}):std::size_t{4096};
        return ctdb::detail::bit_type_for(capacity,node.cast_type==data_type::varbit);
    }
    if(node.kind==scalar_kind::concatenate || concat_function(node.kind) || node.kind==scalar_kind::concat_argument)return std::meta::dealias(^^std::string_view);
    if(node.kind==scalar_kind::string_function)return ctdb::detail::string_predicate(node.function) ? ^^bool : ctdb::detail::string_count(node.function)
        ? std::meta::dealias(^^typename std::int32_t) : std::meta::dealias(^^std::string_view);
    if(scalar_conversion(node.kind))return reflected_type(node.cast_type);
    if(node.kind==scalar_kind::temporal_part)return reflected_type(node.cast_type);
    if(node.kind==scalar_kind::simple_case)return infer_scalar_type<Catalog>(p,node.second);
    if(unary_arithmetic(node.kind))return infer_scalar_type<Catalog>(p,node.first);
    if(node.kind==scalar_kind::boolean_value || node.kind==scalar_kind::input_valid || node.kind==scalar_kind::boolean_argument)return ^^bool;
    if(node.kind==scalar_kind::reduction)return reduction_type<Catalog>(p,node.value.column);
    if(node.kind==scalar_kind::add || node.kind==scalar_kind::subtract) {
        auto const first=contextual_scalar_type<Catalog>(p,node.first),second=contextual_scalar_type<Catalog>(p,node.second);
        auto const integer=std::meta::dealias(^^typename std::int32_t);
        if((first==^^ctdb::date_value) && (second==^^ctdb::date_value) && node.kind==scalar_kind::subtract)return integer;
        if((first==^^ctdb::date_value) && (second==integer || second==std::meta::info{}))return ^^ctdb::date_value;
        if(node.kind==scalar_kind::add && (second==^^ctdb::date_value) && (first==integer || first==std::meta::info{}))return ^^ctdb::date_value;
    }
    if(binary_scalar(node.kind)) {
        auto const first=contextual_scalar_type<Catalog>(p,node.first),second=contextual_scalar_type<Catalog>(p,node.second);
        auto common=common_expression_type<Catalog>(p,node,common_scalar_type(first,second));
        if(node.kind==scalar_kind::integral_quotient || (node.kind==scalar_kind::divide && numeric_type(common)))return ^^ctdb::decimal_value;
        if(common==std::meta::info{} && (p.syntax.scalars[node.first].value.kind==operand_kind::string || p.syntax.scalars[node.second].value.kind==operand_kind::string))common=std::meta::dealias(^^std::string_view);
        // Mixed CHAR/TEXT equality resolves to TEXT, so NULLIF returns the
        // converted first operand. Integer equality supports mixed widths
        // directly and preserves its first operand's type.
        // VARCHAR has no equality operator of its own. Against bpchar,
        // PostgreSQL resolves bpchar equality and NULLIF returns bpchar.
        if(node.kind==scalar_kind::nullif &&
           (((first==^^ctdb::character_view) && (second==^^ctdb::varchar_view)) ||
            ((first==^^ctdb::varchar_view) && (second==^^ctdb::character_view))))
            return ^^ctdb::character_view;
        if(node.kind==scalar_kind::nullif && ((first==^^ctdb::varchar_view) || (text_type(first) && text_type(second) && first!=second)))
            return std::meta::dealias(^^std::string_view);
        return node.kind==scalar_kind::nullif && first!=std::meta::info{} ? first : common;
    }
    if(node.kind!=scalar_kind::leaf)throw "ctdb SQL: unhandled scalar type inference";
    switch(node.value.kind) {
    case operand_kind::bits:return ctdb::detail::bit_type_for(std::max((node.value.size-3)*(node.value.integer?4:1),std::size_t{1}));
    case operand_kind::column:return scalar_type(column_type<Catalog>(p,resolve<Catalog>(p,node.value.column)));
    case operand_kind::integer:return integer_literal_type(node.value.integer);
    case operand_kind::decimal:return ^^ctdb::decimal_value;
    case operand_kind::boolean:return ^^bool;
    case operand_kind::string:return std::meta::dealias(^^std::string_view);
    case operand_kind::parameter:
        return p.parameter_used[node.value.parameter] ? scalar_type(parameter_type<Catalog>(p,node.value.parameter)) : std::meta::info{};
    case operand_kind::null_value:return std::meta::info{};
    default:throw "ctdb SQL: unsupported scalar operand";
    }
}
consteval void for_case_operand(select_statement const& syntax,scalar_node const& root,auto&& action) {
    action(root.first);
    for(auto index=root.second;syntax.scalars[index].kind==scalar_kind::case_branch;index=syntax.scalars[index].second)
        action(syntax.scalars[index].third);
}
template<class Catalog> consteval std::meta::info case_comparison_type(plan const& p,scalar_node const& root) {
    auto type=std::meta::info{};
    for_case_operand(p.syntax,root,[&](auto child){type=common_scalar_type(type,contextual_scalar_type<Catalog>(p,child));});
    for_case_operand(p.syntax,root,[&](auto child){type=extend_bit_context(type,p.syntax.scalars[child]);});
    return type;
}
template<class Catalog> consteval void bind_integer_function(plan& p,std::size_t index,std::string_view sql) {
    auto const node=p.syntax.scalars[index];auto& bound=p.scalars[index];
    bool const row_expression=!node.pagination;
    auto const types=integer_operands<Catalog>(p,node);
    auto const integral=[](auto value) {return value==std::meta::dealias(^^typename std::int16_t) || value==std::meta::dealias(^^typename std::int32_t) || value==std::meta::dealias(^^typename std::int64_t);};
    bool const mac=ctdb::detail::mac_scalar_type(types.first) && types.first==types.second &&
        (node.operation==ctdb::detail::integer_operation::bit_and || node.operation==ctdb::detail::integer_operation::bit_or || node.operation==ctdb::detail::integer_operation::bit_not);
    bool const bits=ctdb::detail::bit_type(types.first) && !ctdb::detail::integer_math(node.operation) &&
        (ctdb::detail::integer_unary(node.operation) || ctdb::detail::bit_type(types.second) || (ctdb::detail::integer_shift(node.operation) && integral(types.second)));
    if(!mac && !bits && (!integral(types.first) || (!ctdb::detail::integer_unary(node.operation) && !integral(types.second))))throw "ctdb SQL: integer operators require SMALLINT, INTEGER or BIGINT";
    if(ctdb::detail::integer_shift(node.operation) && types.second!=std::meta::dealias(^^typename std::int16_t) && types.second!=std::meta::dealias(^^typename std::int32_t))
        throw "ctdb SQL: shift count requires SMALLINT or INTEGER";
    bind_scalar<Catalog>(p,node.first,types.first,sql);
    auto const& first=p.scalars[node.first];
    bound.nullable=first.nullable;bound.aggregate_value=first.aggregate_value;
    if(!ctdb::detail::integer_unary(node.operation)) {
        bind_scalar<Catalog>(p,node.second,types.second,sql);
        auto const& second=p.scalars[node.second];
        bound.nullable|=second.nullable;bound.aggregate_value|=second.aggregate_value;
    }
    p.checked_expressions|=row_expression && (bits || ctdb::detail::integer_shift(node.operation) || ctdb::detail::integer_math(node.operation));
    return;
}
template<class Catalog>consteval std::size_t computed_text_budget() {
    if constexpr(requires {Catalog::computed_text_bytes;}) {
        constexpr auto bytes=Catalog::computed_text_bytes;
        static_assert(std::integral<std::remove_cv_t<decltype(bytes)>> && bytes>0 && bytes<=1048576,
            "ctdb SQL: computed text budget must be 1..1048576 bytes");
        return static_cast<std::size_t>(bytes);
    } else return 4096;
}
constexpr std::optional<std::int64_t> literal_string_count(select_statement const& syntax,std::size_t index) {
    auto node=syntax.scalars[index];bool negative=false;
    if(node.kind==scalar_kind::negate || node.kind==scalar_kind::positive) {
        negative=node.kind==scalar_kind::negate;node=syntax.scalars[node.first];
    }
    if(node.kind!=scalar_kind::leaf || node.value.kind!=operand_kind::integer)return {};
    if(negative && node.value.integer==std::numeric_limits<std::int64_t>::min())return {};
    return negative?-node.value.integer:node.value.integer;
}
template<class Catalog>consteval std::size_t editing_text_bound(plan const& p,scalar_node const& node) {
    using enum ctdb::detail::string_function;
    auto const first=p.scalars[node.first].text_bytes;
    constexpr auto budget=computed_text_budget<Catalog>();
    auto product=[](std::size_t a,std::size_t b) {return !b || a<=budget/b?a*b:budget;};
    auto sum=[](std::size_t a,std::size_t b) {return a>=budget || b>=budget-a?budget:a+b;};
    std::size_t bytes=budget;
    if(node.function==reverse)bytes=first;
    else if(node.function==overlay)bytes=sum(product(first,2),p.scalars[node.second].text_bytes);
    else if(node.function==replace)bytes=product(first,std::max(p.scalars[node.third].text_bytes,std::size_t{1}));
    else if(node.function==translate)bytes=product(first,std::max(std::min(p.scalars[node.third].text_bytes,std::size_t{4}),std::size_t{1}));
    else if(auto count=literal_string_count(p.syntax,node.second)) {
        auto const positive=*count<=0?std::size_t{}:static_cast<std::size_t>(*count);
        bytes=product(positive,node.function==repeat?first:4);
    }
    return std::max(std::size_t{1},std::min(bytes,budget));
}
template<class Catalog> consteval auto resolved_string_function(plan const& p,scalar_node const& node) {
    if(node.function!=ctdb::detail::string_function::substring_dispatch)return node.function;
    if(ctdb::detail::bit_type(contextual_scalar_type<Catalog>(p,node.first)))return ctdb::detail::string_function::substring;
    auto const second=contextual_scalar_type<Catalog>(p,node.second),third=contextual_scalar_type<Catalog>(p,node.third);
    auto integer=[](std::meta::info type) {return type!=std::meta::info{} && std::meta::is_integral_type(type) && !bool_type(type);};
    return text_type(second) || text_type(third) || (!integer(second) && !integer(third))
        ?ctdb::detail::string_function::pattern_substring:ctdb::detail::string_function::substring;
}
struct similar_literal_pattern {std::string_view text;ctdb::detail::like_escape escape;};
consteval std::optional<similar_literal_pattern> literal_capture_pattern(select_statement const& syntax,scalar_node const& node,std::string_view sql) {
    auto const pattern=syntax.scalars[node.second],escape=syntax.scalars[node.third];
    if(pattern.kind!=scalar_kind::leaf || pattern.value.kind!=operand_kind::string ||
       escape.kind!=scalar_kind::leaf || escape.value.kind!=operand_kind::string)return {};
    auto const decoded=ctdb::detail::parse_like_escape(decode_string(sql,escape.value.begin,escape.value.size));
    if(!decoded)throw "ctdb SQL: ESCAPE must be empty or one UTF8 character";
    auto const text=std::define_static_string(decode_string(sql,pattern.value.begin,pattern.value.size));
    return similar_literal_pattern{text,*decoded};
}
template<class Catalog> consteval void bind_string_function(plan& p,std::size_t index,std::string_view sql) {
    p.syntax.scalars[index].function=resolved_string_function<Catalog>(p,p.syntax.scalars[index]);
    auto const node=p.syntax.scalars[index];auto& bound=p.scalars[index];
    bool const row_expression=!node.pagination;
    auto const bit_source=contextual_scalar_type<Catalog>(p,node.first);
    bool const bits=ctdb::detail::bit_type(bit_source);
    if(bits && !ctdb::detail::bit_string_function(node.function))throw "ctdb SQL: unsupported BIT string function";
    if(!bits && (node.function==ctdb::detail::string_function::get_bit || node.function==ctdb::detail::string_function::set_bit || node.function==ctdb::detail::string_function::bit_count))throw "ctdb SQL: bit function requires BIT or VARBIT";
    auto argument=[&](std::size_t index,bool integer) {
        auto source=contextual_scalar_type<Catalog>(p,index);
        if(source==std::meta::info{})source=integer?std::meta::dealias(^^typename std::int32_t):bits?extend_bit_context(bit_source,p.syntax.scalars[index]):std::meta::dealias(^^std::string_view);
        if(integer) {
            if(!std::meta::is_integral_type(source) || bool_type(source) || std::meta::size_of(source)>4)
                throw "ctdb SQL: string count argument requires SMALLINT or INTEGER";
        } else if(bits?!ctdb::detail::bit_type(source):!text_type(source))throw "ctdb SQL: string function operand types must match";
        bind_scalar<Catalog>(p,index,source,sql);
    };
    argument(node.first,false);
    auto const& first=p.scalars[node.first];
    bound.nullable=first.nullable;bound.aggregate_value=first.aggregate_value;
    if(!ctdb::detail::string_count(node.function) && !ctdb::detail::string_predicate(node.function))bound.text_bytes=first.text_bytes;
    auto additional=[&](std::size_t index,bool integer) {
        if(index==max_scalar_nodes)return;
        argument(index,integer);
        auto const& child=p.scalars[index];
        bound.nullable=bound.nullable || child.nullable;
        bound.aggregate_value=bound.aggregate_value || child.aggregate_value;
    };
    additional(node.second,ctdb::detail::string_integer_argument(node.function,1));
    additional(node.third,ctdb::detail::string_integer_argument(node.function,2));
    additional(node.fourth,true);
    if(node.function==ctdb::detail::string_function::pattern_substring) {
        bound.nullable=true;
        if(auto const literal=literal_capture_pattern(p.syntax,node,sql))
            if(!ctdb::detail::similar_like_pattern(literal->text,literal->escape))
                (void)ctdb::detail::compile_similar_literal(literal->text,literal->escape,true);
    }
    if(!bits && ctdb::detail::string_edit(node.function))bound.text_bytes=editing_text_bound<Catalog>(p,node);
    p.checked_expressions|=row_expression;
    return;
}
template<class Catalog> consteval void bind_conversion(plan& p,std::size_t index,std::meta::info type,std::string_view sql) {
    auto const node=p.syntax.scalars[index];auto& bound=p.scalars[index];
    bool const row_expression=!node.pagination;
    auto source=infer_scalar_type<Catalog>(p,node.first);
    if(source==std::meta::info{})source=type;
    source=std::meta::dealias(source);type=std::meta::dealias(type);
    // A directly cast decimal literal has the target's input domain. Do not
    // construct a bounded NUMERIC intermediate for FLOAT8's wider exponent range.
    auto const input=p.syntax.scalars[node.first];
    if(input.kind==scalar_kind::leaf && input.value.kind==operand_kind::decimal && (type==^^ctdb::floating_value || type==^^ctdb::real_value))source=type;
    if(text_type(type) && !text_type(source) && (source!=^^ctdb::internal_char) && scalar_text_bytes(source)) {
        bind_scalar<Catalog>(p,node.first,source,sql);
        bound.nullable=p.scalars[node.first].nullable;
        bound.aggregate_value=p.scalars[node.first].aggregate_value;
        auto const bytes=scalar_text_bytes(source);
        bound.text_bytes=type==^^ctdb::character_view?std::max(node.cast_width,bytes):node.cast_width?std::min(bytes,node.cast_width):bytes;
        if(source==^^ctdb::decimal_value || source==^^ctdb::date_value || source==^^ctdb::time_value || source==^^ctdb::timestamp_value)
            p.checked_expressions|=row_expression;
        return;
    }
    if(ctdb::detail::bit_type(source) && std::meta::is_integral_type(type) && !bool_type(type)) {
        if(std::meta::size_of(type)!=4 && std::meta::size_of(type)!=8)throw "ctdb SQL: BIT integer casts require INTEGER or BIGINT";
        bind_scalar<Catalog>(p,node.first,source,sql);bound.nullable=p.scalars[node.first].nullable;bound.aggregate_value=p.scalars[node.first].aggregate_value;
        p.checked_expressions|=row_expression;return;
    }
    if(ctdb::detail::bit_type(type)) {
        if(!ctdb::detail::bit_type(source) && !text_type(source))throw "ctdb SQL: BIT casts require BIT, VARBIT or text";
        bind_scalar<Catalog>(p,node.first,source,sql);
        bound.nullable=p.scalars[node.first].nullable;bound.aggregate_value=p.scalars[node.first].aggregate_value;
        p.checked_expressions|=row_expression;return;
    }
    if(ctdb::detail::fixed_scalar_type(type) || ctdb::detail::fixed_scalar_type(source)) {
        bool const mac_conversion=ctdb::detail::mac_scalar_type(type) && ctdb::detail::mac_scalar_type(source);
        bool const oid_integer=((type==^^ctdb::oid_value) && std::meta::is_integral_type(source) && !bool_type(source)) ||
            ((source==^^ctdb::oid_value) && (type==std::meta::dealias(^^typename std::int32_t) || type==std::meta::dealias(^^typename std::int64_t)));
        bool const money_conversion=((type==^^ctdb::money_value) && ((std::meta::is_integral_type(source) && !bool_type(source)) || source==^^ctdb::decimal_value)) || ((source==^^ctdb::money_value) && type==^^ctdb::decimal_value);
        if(type!=source && !money_conversion && !mac_conversion && !oid_integer && !(ctdb::detail::fixed_scalar_type(type) && text_type(source)))
            throw "ctdb SQL: unsupported fixed scalar conversion";
        bind_scalar<Catalog>(p,node.first,source,sql);
        bound.nullable=p.scalars[node.first].nullable;bound.aggregate_value=p.scalars[node.first].aggregate_value;
        bool const can_fail=money_conversion || (ctdb::detail::fixed_scalar_type(type) && text_type(source)) ||
            (type==std::meta::dealias(^^ctdb::macaddr_value) && source==std::meta::dealias(^^ctdb::macaddr8_value)) ||
            ((type==^^ctdb::oid_value) && std::meta::is_integral_type(source) && std::meta::size_of(source)>4);
        p.checked_expressions|=row_expression && can_fail;return;
    }
    if(type==^^ctdb::internal_char || source==^^ctdb::internal_char) {
        if((source==^^ctdb::internal_char) && type==^^ctdb::character_view)
            throw "ctdb SQL: quoted char to CHAR requires an explicit TEXT conversion";
        if(type!=source && !(((type==^^ctdb::internal_char) && text_type(source)) || ((source==^^ctdb::internal_char) && text_type(type))))
            throw "ctdb SQL: quoted char conversions currently require text";
        bind_scalar<Catalog>(p,node.first,source,sql);
        bound.nullable=p.scalars[node.first].nullable;bound.aggregate_value=p.scalars[node.first].aggregate_value;
        if(text_type(type))bound.text_bytes=type==^^ctdb::character_view?std::max(node.cast_width,std::size_t{4}):4;
        return;
    }
    if(type==^^ctdb::time_value || source==^^ctdb::time_value || type==^^ctdb::date_value || source==^^ctdb::date_value || type==^^ctdb::timestamp_value || source==^^ctdb::timestamp_value) {
        if(type!=source && !(((type==^^ctdb::time_value) || (type==^^ctdb::date_value) || (type==^^ctdb::timestamp_value)) && text_type(source)))
            throw "ctdb SQL: temporal conversion requires text or matching temporal type";
        bind_scalar<Catalog>(p,node.first,source,sql);
        bound.nullable=p.scalars[node.first].nullable;
        bound.aggregate_value=p.scalars[node.first].aggregate_value;
        p.checked_expressions|=row_expression;
        return;
    }
    if(fractional_type(type) || fractional_type(source)) {
        bool const integer=std::meta::is_integral_type(type) && !bool_type(type);
        if(!((fractional_type(source) && (integer || type==source || ((source==^^ctdb::decimal_value) && (type==^^ctdb::floating_value || type==^^ctdb::real_value)) ||
             ((source==^^ctdb::real_value || source==^^ctdb::floating_value) && (type==^^ctdb::real_value || type==^^ctdb::floating_value || type==^^ctdb::decimal_value)))) ||
             (fractional_type(type) && (text_type(source) || (std::meta::is_integral_type(source) && !bool_type(source))))))
            throw "ctdb SQL: unsupported fractional conversion";
        bind_scalar<Catalog>(p,node.first,source,sql);bound.nullable=p.scalars[node.first].nullable;bound.aggregate_value=p.scalars[node.first].aggregate_value;
        p.checked_expressions|=row_expression;return;
    }
    if(text_type(type) && !text_type(source))throw "ctdb SQL: TEXT casts require TEXT or CHAR input";
    if(text_type(source) && text_type(type)) {
        bind_scalar<Catalog>(p,node.first,source,sql);
        bound.nullable=p.scalars[node.first].nullable;
        bound.aggregate_value=p.scalars[node.first].aggregate_value;
        bound.text_bytes=p.scalars[node.first].text_bytes;
        if(node.cast_width)bound.text_bytes=std::min(bound.text_bytes,node.cast_width*4);
        if((type==^^ctdb::character_view) && node.cast_width)bound.text_bytes=node.cast_width+std::min(bound.text_bytes,node.cast_width*3);
        if(type==^^ctdb::name_view)bound.text_bytes=std::min(bound.text_bytes,std::size_t{63});
        if(type==^^ctdb::name_view || type==^^ctdb::varchar_view || type==^^ctdb::character_view)p.checked_expressions|=row_expression;
        return;
    }
    if(text_type(source) && std::meta::is_integral_type(type)) {
        bind_scalar<Catalog>(p,node.first,source,sql);
        bound.nullable=p.scalars[node.first].nullable;
        bound.aggregate_value=p.scalars[node.first].aggregate_value;
        p.checked_expressions|=row_expression;
        return;
    }
    if(!std::meta::is_integral_type(source))throw "ctdb SQL: unsupported cast source type";
    if(bool_type(source)!=bool_type(type) && source!=std::meta::dealias(^^typename std::int32_t) && type!=std::meta::dealias(^^typename std::int32_t))
        throw "ctdb SQL: BOOLEAN casts require INTEGER, not SMALLINT or BIGINT";
    bind_scalar<Catalog>(p,node.first,source,sql);
    auto const& child=p.scalars[node.first];
    bound.nullable=child.nullable;bound.aggregate_value=child.aggregate_value;
    if(!bool_type(source) && !bool_type(type) && std::meta::size_of(type)<std::meta::size_of(source))p.checked_expressions|=row_expression;
    return;
}
template<class Catalog> consteval void bind_scalar_reduction(plan& p,std::size_t index,std::meta::info type,std::string_view sql) {
    auto const node=p.syntax.scalars[index];auto& bound=p.scalars[index];
    if(!bound.reduction_bound) {
        if(p.reduction_count==max_scalar_nodes)throw "ctdb SQL: too many aggregate states";
        auto const output=bind_reduction<Catalog>(p,node.value.column,sql);
        for(std::size_t i=0;i<p.output_count;++i) {
            if(p.outputs[i].function!=aggregate::none && same_reduction<Catalog>(p,output,p.outputs[i],sql)) {
                bound.reduction=i;bound.selected_reduction=true;bound.reduction_bound=true;break;
            }
        }
        if(!bound.reduction_bound)for(std::size_t i=0;i<p.reduction_count;++i) {
            if(same_reduction<Catalog>(p,output,p.reductions[i],sql)) {bound.reduction=i;bound.reduction_bound=true;break;}
        }
        if(!bound.reduction_bound) {bound.reduction=p.reduction_count;p.reductions[p.reduction_count++]=output;bound.reduction_bound=true;}
    }
    if(borrowed_payload_type(type))bound.text_bytes=output_text_bytes<Catalog>(p,bound.selected_reduction ? p.outputs[bound.reduction] : p.reductions[bound.reduction]);
    bound.nullable=node.value.column.function!=aggregate::count;bound.aggregate_value=true;return;
}
template<class Catalog> consteval void bind_values_column(plan& p,std::size_t index,std::meta::info type,std::string_view sql) {
    auto const& node=p.syntax.scalars[index];auto& bound=p.scalars[index];
    bool const row_expression=!node.pagination;
    for(std::size_t row=0;row<p.syntax.values_rows;++row) {
        auto const cell=p.syntax.values_cells[row*p.syntax.values_columns+node.value.integer];
        bool const literal=p.syntax.scalars[cell].kind==scalar_kind::leaf && p.syntax.scalars[cell].value.kind==operand_kind::string;
        bind_scalar<Catalog>(p,cell,literal?std::meta::dealias(^^std::string_view):type,sql);
        auto const& child=p.scalars[cell];
        bound.nullable|=child.nullable;
        bound.text_bytes=std::max(bound.text_bytes,child.text_bytes);
        if(literal && !text_type(type))p.checked_expressions|=row_expression;
    }

}
template<class Catalog> consteval void bind_validation_argument(plan& p,std::size_t index,std::string_view sql) {
    auto const& node=p.syntax.scalars[index];auto& bound=p.scalars[index];
    bool const row_expression=!node.pagination;
    auto const& child=p.syntax.scalars[node.first];
    auto source=contextual_scalar_type<Catalog>(p,node.first);
    if(source==std::meta::info{})source=node.kind==scalar_kind::boolean_argument && child.value.kind!=operand_kind::string?^^bool:std::meta::dealias(^^std::string_view);
    if(node.kind==scalar_kind::input_valid && !text_type(source))throw "ctdb SQL: input validation requires text";
    if(node.kind==scalar_kind::boolean_argument && !bool_type(source) && !(child.kind==scalar_kind::leaf && child.value.kind==operand_kind::string))
        throw "ctdb SQL: boolean function requires BOOLEAN arguments";
    bind_scalar<Catalog>(p,node.first,source,sql);
    bound.nullable=p.scalars[node.first].nullable;bound.aggregate_value=p.scalars[node.first].aggregate_value;
    p.checked_expressions|=row_expression;

}
template<class Catalog> consteval void bind_temporal_part(plan& p,std::size_t index,std::string_view sql) {
    auto const& node=p.syntax.scalars[index];auto& bound=p.scalars[index];
    auto source=contextual_scalar_type<Catalog>(p,node.first);
    if(source==std::meta::info{})source=^^ctdb::time_value;
    if((source!=^^ctdb::time_value) && (source!=^^ctdb::date_value) && (source!=^^ctdb::timestamp_value))throw "ctdb SQL: EXTRACT requires TIME, DATE, or TIMESTAMP";
    if((source==^^ctdb::time_value) && node.extraction>extraction_field::epoch)throw "ctdb SQL: unsupported EXTRACT field for TIME";
    if((source==^^ctdb::date_value) && node.extraction<extraction_field::epoch)throw "ctdb SQL: unsupported EXTRACT field for DATE";
    bind_scalar<Catalog>(p,node.first,source,sql);
    bound.nullable=p.scalars[node.first].nullable || ((source!=^^ctdb::time_value) && !monotonic_extraction(node.extraction));
    bound.aggregate_value=p.scalars[node.first].aggregate_value;

}
template<class Catalog> consteval void bind_numeric_function(plan& p,std::size_t index,std::string_view sql) {
    auto const& node=p.syntax.scalars[index];auto& bound=p.scalars[index];
    bool const row_expression=!node.pagination;
    auto source=contextual_scalar_type<Catalog>(p,node.first);
    if(source==std::meta::info{})source=node.second==max_scalar_nodes?^^ctdb::floating_value:^^ctdb::decimal_value;
    if(ctdb::detail::mac_scalar_type(source) && node.kind==scalar_kind::numeric_trunc) {
        if(node.second!=max_scalar_nodes)throw "ctdb SQL: MAC TRUNC accepts one argument";
        bind_scalar<Catalog>(p,node.first,source,sql);
        bound.nullable=p.scalars[node.first].nullable;bound.aggregate_value=p.scalars[node.first].aggregate_value;return;
    }
    if(bool_type(source) || (!std::meta::is_integral_type(source) && !fractional_type(source) && !numeric_type(source))) {
        if(node.kind==scalar_kind::numeric_round)throw "ctdb SQL: ROUND requires a numeric argument";
        else throw "ctdb SQL: numeric function requires a numeric argument";
    }
    if(node.second!=max_scalar_nodes && (source==^^ctdb::floating_value || source==^^ctdb::real_value)) {
        if(node.kind==scalar_kind::numeric_round)throw "ctdb SQL: two-argument ROUND requires NUMERIC";
        else throw "ctdb SQL: two-argument TRUNC requires NUMERIC";
    }
    bound.type=infer_scalar_type<Catalog>(p,index);
    bind_scalar<Catalog>(p,node.first,source,sql);
    bound.nullable=p.scalars[node.first].nullable;
    bound.aggregate_value=p.scalars[node.first].aggregate_value;
    if(node.second!=max_scalar_nodes) {
        auto const argument=contextual_scalar_type<Catalog>(p,node.second);
        if(argument!=std::meta::info{} && (!std::meta::is_integral_type(argument) || bool_type(argument) || std::meta::size_of(argument)>4))
            throw "ctdb SQL: numeric function scale requires INTEGER";
        auto const scale=std::meta::dealias(^^typename std::int32_t);
        bind_scalar<Catalog>(p,node.second,scale,sql);
        bound.nullable|=p.scalars[node.second].nullable;
        bound.aggregate_value|=p.scalars[node.second].aggregate_value;
    }
    p.checked_expressions|=row_expression;

}
template<class Catalog> consteval void bind_null_count(plan& p,std::size_t index,std::meta::info type,std::string_view sql) {
    auto const& node=p.syntax.scalars[index];auto& bound=p.scalars[index];
    auto argument=contextual_scalar_type<Catalog>(p,node.first);
    if(argument==std::meta::info{})argument=std::meta::dealias(^^std::string_view);
    bind_scalar<Catalog>(p,node.first,argument,sql);
    bound.nullable=false;bound.aggregate_value=p.scalars[node.first].aggregate_value;
    if(node.second!=max_scalar_nodes) {
        bind_scalar<Catalog>(p,node.second,type,sql);
        bound.aggregate_value|=p.scalars[node.second].aggregate_value;
    }
}
template<class Catalog>consteval void bind_text_output_argument(plan& p,std::size_t index,std::string_view sql) {
    auto source=contextual_scalar_type<Catalog>(p,index);
    if(source==std::meta::info{})source=std::meta::dealias(^^std::string_view);
    if(!text_type(source) && !scalar_text_bytes(source))throw "ctdb SQL: text formatting requires supported scalar operands";
    bind_scalar<Catalog>(p,index,source,sql);
}
constexpr bool variadic_arguments(select_statement const& syntax,std::size_t first) {
    return first!=max_scalar_nodes && syntax.scalars[first].variadic;
}
template<class Catalog>consteval void bind_variadic_array(plan& p,std::size_t argument,std::string_view sql) {
    auto const child=p.syntax.scalars[argument].first;auto const type=infer_scalar_type<Catalog>(p,child);
    if(!ctdb::detail::array_type(type))throw "ctdb SQL: VARIADIC requires an ARRAY argument";
    bind_scalar<Catalog>(p,child,type,sql);
    p.scalars[argument]=p.scalars[child];
}
template<class Catalog>consteval void bind_sql_format(plan& p,std::size_t index,std::string_view sql) {
    auto const node=p.syntax.scalars[index];auto& bound=p.scalars[index];
    constexpr auto budget=computed_text_budget<Catalog>();
    if(node.kind==scalar_kind::quote_text) {
        bind_text_output_argument<Catalog>(p,node.first,sql);
        auto const value=p.scalars[node.first];
        if(node.quoting==quote_style::identifier && !text_type(value.type))throw "ctdb SQL: QUOTE_IDENT requires text";
        auto const bytes=text_type(value.type)?value.text_bytes:scalar_text_bytes(value.type);
        bound.text_bytes=std::min(budget,std::max(std::size_t{4},bytes>budget/2?budget:bytes*2+3));
        bound.nullable=node.quoting!=quote_style::nullable && value.nullable;bound.aggregate_value=value.aggregate_value;
    } else {
        auto const source=contextual_scalar_type<Catalog>(p,node.first);
        if(source!=std::meta::info{} && !text_type(source))throw "ctdb SQL: FORMAT pattern requires text";
        bind_scalar<Catalog>(p,node.first,source==std::meta::info{}?std::meta::dealias(^^std::string_view):source,sql);
        bound.nullable=p.scalars[node.first].nullable;bound.aggregate_value=p.scalars[node.first].aggregate_value;
        if(variadic_arguments(p.syntax,node.second)) {
            bind_variadic_array<Catalog>(p,node.second,sql);
            bound.aggregate_value|=p.scalars[node.second].aggregate_value;bound.text_bytes=budget;
            p.checked_expressions|=!node.pagination;return;
        }
        std::array<std::size_t,max_scalar_nodes> arguments{};std::size_t count{};
        for(auto arg=node.second;arg!=max_scalar_nodes;arg=p.syntax.scalars[arg].second) {
            auto const child=p.syntax.scalars[arg].first;arguments[count++]=child;
            bind_text_output_argument<Catalog>(p,child,sql);
            bound.aggregate_value|=p.scalars[child].aggregate_value;
        }
        bound.text_bytes=budget;
        auto const format=p.syntax.scalars[node.first];
        if(format.kind==scalar_kind::leaf && format.value.kind==operand_kind::string) {
            std::size_t bytes{};
            auto const result=ctdb::detail::visit_format(decode_string(sql,format.value.begin,format.value.size),[&](ctdb::detail::format_piece piece)->status {
                std::size_t part=piece.size;
                if(piece.conversion) {
                    if(piece.argument>=count)return std::unexpected(error::invalid_parameter);
                    auto const value=p.scalars[arguments[piece.argument]];
                    part=text_type(value.type)?value.text_bytes:scalar_text_bytes(value.type);
                    if(piece.conversion!='s')part=std::max(std::size_t{4},part>budget/2?budget:part*2+3);
                    std::size_t width=piece.width;
                    if(piece.width_argument) {
                        if(*piece.width_argument>=count)return std::unexpected(error::invalid_parameter);
                        auto const constant=literal_string_count(p.syntax,arguments[*piece.width_argument]);
                        if(!constant)return std::unexpected(error::invalid_parameter);
                        width=(*constant<0?static_cast<std::size_t>(-(*constant+1))+1:static_cast<std::size_t>(*constant));
                    }
                    if(text_type(value.type)) {
                        // Width is in characters; a full UTF-8 value can still
                        // need padding while already exceeding width in bytes.
                        part=std::min(part,budget);
                        auto const minimum_characters=(part+3)/4;
                        if(width>minimum_characters)part+=std::min(width-minimum_characters,budget-part);
                    } else part=std::max(part,width);
                }
                bytes+=std::min(part,budget-bytes);return {};
            });
            if(result)bound.text_bytes=std::max(bytes,std::size_t{1});
        }
    }
    p.checked_expressions|=!node.pagination;
}
template<class Catalog> consteval void bind_concat_function(plan& p,std::size_t index,std::string_view sql) {
    auto const node=p.syntax.scalars[index];auto& bound=p.scalars[index];
    constexpr auto budget=computed_text_budget<Catalog>();
    std::size_t bytes{},count{},separator_bytes{};
    bound.nullable=false;bound.aggregate_value=false;
    if(node.second!=max_scalar_nodes) {
        auto const source=contextual_scalar_type<Catalog>(p,node.second);
        if(source!=std::meta::info{} && !text_type(source))throw "ctdb SQL: CONCAT_WS separator requires text";
        bind_scalar<Catalog>(p,node.second,source==std::meta::info{}?std::meta::dealias(^^std::string_view):source,sql);
        auto const separator=p.scalars[node.second];
        bound.nullable=separator.nullable;bound.aggregate_value=separator.aggregate_value;
        separator_bytes=separator.text_bytes;
    }
    if(variadic_arguments(p.syntax,node.first)) {
        bind_variadic_array<Catalog>(p,node.first,sql);
        auto const value=p.scalars[node.first];bound.aggregate_value|=value.aggregate_value;
        bound.nullable|=value.nullable;
        bound.text_bytes=budget;p.checked_expressions|=!node.pagination;return;
    }
    for(auto arg=node.first;arg!=max_scalar_nodes;arg=p.syntax.scalars[arg].second) {
        auto const child=p.syntax.scalars[arg].first;
        auto source=contextual_scalar_type<Catalog>(p,child);
        if(source==std::meta::info{})source=std::meta::dealias(^^std::string_view);
        if(!text_type(source) && !scalar_text_bytes(source))throw "ctdb SQL: CONCAT requires supported scalar operands";
        bind_scalar<Catalog>(p,child,source,sql);
        auto const value=p.scalars[child];auto& argument=p.scalars[arg];
        argument.type=std::meta::dealias(^^std::string_view);argument.aggregate_value=value.aggregate_value;
        argument.text_bytes=text_type(source)?value.text_bytes:scalar_text_bytes(source);
        bound.aggregate_value|=value.aggregate_value;
        bytes+=std::min(argument.text_bytes,budget-bytes);
        if(count++)bytes+=std::min(separator_bytes,budget-bytes);
    }
    bound.text_bytes=std::max(bytes,std::size_t{1});p.checked_expressions|=!node.pagination;
}
template<class Catalog> consteval void bind_concatenation(plan& p,std::size_t index,std::string_view sql) {
    auto const& node=p.syntax.scalars[index];auto& bound=p.scalars[index];
    bool const row_expression=!node.pagination;
    auto const [first_type,second_type]=bit_concatenation_operands<Catalog>(p,node);
    if(ctdb::detail::bit_type(first_type) && ctdb::detail::bit_type(second_type)) {
        for(auto child:{node.first,node.second}) {
            bind_scalar<Catalog>(p,child,child==node.first?first_type:second_type,sql);
            bound.nullable|=p.scalars[child].nullable;bound.aggregate_value|=p.scalars[child].aggregate_value;
        }
        return;
    }
    if(first_type!=std::meta::info{} && second_type!=std::meta::info{} &&
       !text_type(first_type) && !text_type(second_type))
        throw "ctdb SQL: concatenation requires a text operand";
    for(auto child:{node.first,node.second}) {
        auto source=contextual_scalar_type<Catalog>(p,child);
        if(source==std::meta::info{})source=std::meta::dealias(^^std::string_view);
        if(!text_type(source) && !scalar_text_bytes(source))
            throw "ctdb SQL: concatenation requires supported scalar operands";
        bind_scalar<Catalog>(p,child,source,sql);
        bound.nullable|=p.scalars[child].nullable;
        bound.aggregate_value|=p.scalars[child].aggregate_value;
        auto const bytes=text_type(source)?p.scalars[child].text_bytes:scalar_text_bytes(source);
        if(bytes>std::numeric_limits<std::size_t>::max()-bound.text_bytes)
            throw "ctdb SQL: concatenation text bound overflow";
        bound.text_bytes+=bytes;
    }
    p.checked_expressions|=row_expression;
}
template<class Catalog> consteval void bind_simple_case(plan& p,std::size_t index,std::meta::info type,std::string_view sql) {
    auto const& node=p.syntax.scalars[index];auto& bound=p.scalars[index];
    auto comparison=case_comparison_type<Catalog>(p,node);
    if(comparison==std::meta::info{})comparison=std::meta::dealias(^^std::string_view);
    auto bind_comparison=[&](std::size_t child) {
        auto const intrinsic=contextual_scalar_type<Catalog>(p,child);
        bind_scalar<Catalog>(p,child,intrinsic==std::meta::info{}?comparison:intrinsic,sql);
    };
    for_case_operand(p.syntax,node,bind_comparison);
    bind_scalar<Catalog>(p,node.second,type,sql);
    auto const& result=p.scalars[node.second];
    bound.nullable=result.nullable;bound.text_bytes=result.text_bytes;
    bound.aggregate_value=p.scalars[node.first].aggregate_value || result.aggregate_value;
}
template<class Catalog> consteval bool bind_date_arithmetic(plan& p,std::size_t index,std::string_view sql) {
    auto const& node=p.syntax.scalars[index];auto& bound=p.scalars[index];
    auto const first=contextual_scalar_type<Catalog>(p,node.first),second=contextual_scalar_type<Catalog>(p,node.second);
    if((first!=^^ctdb::date_value) && (second!=^^ctdb::date_value))return false;
    auto const integer=std::meta::dealias(^^typename std::int32_t);
    auto const left=first==std::meta::info{}?integer:first;
    auto const right=second==std::meta::info{}?integer:second;
    bool const date_difference=(left==^^ctdb::date_value) && (right==^^ctdb::date_value) && node.kind==scalar_kind::subtract;
    bool const date_offset=(left==^^ctdb::date_value) && right==integer;
    bool const offset_date=left==integer && (right==^^ctdb::date_value) && node.kind==scalar_kind::add;
    if(!date_difference && !date_offset && !offset_date)
        throw "ctdb SQL: unsupported DATE arithmetic";
    bind_scalar<Catalog>(p,node.first,left,sql);bind_scalar<Catalog>(p,node.second,right,sql);
    bound.nullable=p.scalars[node.first].nullable || p.scalars[node.second].nullable;
    bound.aggregate_value=p.scalars[node.first].aggregate_value || p.scalars[node.second].aggregate_value;
    p.checked_expressions|=!node.pagination;
    return true;
}
template<class Catalog> consteval void bind_binary_scalar(plan& p,std::size_t index,std::meta::info type,std::string_view sql) {
    auto const& node=p.syntax.scalars[index];auto& bound=p.scalars[index];
    auto first_type=type,second_type=type;
    if(node.kind==scalar_kind::nullif) {
        auto const a=contextual_scalar_type<Catalog>(p,node.first),b=contextual_scalar_type<Catalog>(p,node.second);
        auto common=common_expression_type<Catalog>(p,node,common_scalar_type(a,b));if(common==std::meta::info{})common=type;
        // Comparison promotion must not rebind parameters inside the first
        // operand to a wider type and then narrow its returned value.
        first_type=a==std::meta::info{}?common:a;
        second_type=b==std::meta::info{}?common:b;
    }
    bind_scalar<Catalog>(p,node.first,first_type,sql);bind_scalar<Catalog>(p,node.second,second_type,sql);
    auto const& first=p.scalars[node.first];auto const& second=p.scalars[node.second];
    bound.aggregate_value=first.aggregate_value || second.aggregate_value ||
        (node.third!=max_scalar_nodes && p.scalars[node.third].aggregate_value);
    bound.nullable=(node.kind==scalar_kind::coalesce || extremum(node.kind)) ? first.nullable && second.nullable
        : node.kind==scalar_kind::nullif || first.nullable || second.nullable;
    bound.text_bytes=(node.kind==scalar_kind::nullif || (node.kind==scalar_kind::coalesce && !first.nullable))
        ? first.text_bytes : std::max(first.text_bytes,second.text_bytes);
}
template<class Catalog> consteval void bind_leaf_scalar(plan& p,std::size_t index,std::meta::info type,std::string_view sql) {
    auto const& node=p.syntax.scalars[index];auto& bound=p.scalars[index];
    bool const row_expression=!node.pagination;
    auto const value=node.value;
    bound.nullable=value.kind==operand_kind::null_value;
    if(value.kind==operand_kind::column) {
        bound.source=resolve<Catalog>(p,value.column);
        bound.type=scalar_type(column_type<Catalog>(p,bound.source));
        bound.nullable=nullable_type(column_type<Catalog>(p,bound.source));
        if(borrowed_payload_type(type))bound.text_bytes=ctdb::detail::text_capacity(member<Catalog>(p,bound.source));
    } else if(value.kind==operand_kind::parameter) {
        auto const parameter=value.parameter;
        if(p.parameter_used[parameter]) {
            auto const existing=parameter_type<Catalog>(p,parameter);
            (void)common_scalar_type(scalar_type(existing),type);
            bound.type=scalar_type(existing);bound.nullable=nullable_type(existing);
        } else {
            p.expression_parameters[parameter]=std::meta::substitute(^^std::optional,{type});
            p.parameter_used[parameter]=true;bound.nullable=true;
            p.parameter_count=std::max(p.parameter_count,parameter+1);
        }
        if(borrowed_payload_type(type)) {
            bound.text_bytes=256;p.expression_parameter_bytes[parameter]=256;p.checked_expressions|=row_expression;
        }
    } else if(value.kind==operand_kind::decimal) {
        if(!fractional_type(type))throw "ctdb SQL: decimal literals require a numeric context";
        p.checked_expressions|=row_expression;
    } else if(value.kind==operand_kind::bits) {
        if(!ctdb::detail::bit_type(type))throw "ctdb SQL: BIT literal type mismatch";
        bound.type=infer_scalar_type<Catalog>(p,index);p.checked_expressions|=row_expression;
    } else if(value.kind==operand_kind::string) {
        if(!ctdb::detail::bit_type(type) && !ctdb::detail::fixed_scalar_type(type) && !text_type(type) && !fractional_type(type) && !(std::meta::is_integral_type(type) && !bool_type(type)))
            throw "ctdb SQL: conditional expression types are incompatible";
        if(text_type(type)) {
            auto const text=decode_string(sql,value.begin,value.size);bound.text_bytes=std::max(std::size_t{1},text.size());
            if((type==^^ctdb::name_view) && !ctdb::detail::valid_utf8(text))p.checked_expressions|=row_expression;
        }
        else p.checked_expressions|=row_expression;
    }
    if(borrowed_payload_type(type))bound.text_bytes=std::max(bound.text_bytes,std::size_t{1});
}
template<class Catalog> consteval void bind_scalar(plan& p,std::size_t index,std::meta::info type,std::string_view sql) {
    auto const node=p.syntax.scalars[index];auto& bound=p.scalars[index];
    // Pagination is checked once before scanning, never in row preflight.
    bool const row_expression=!node.pagination;
    // Parents convert the result; they must not change an operator's own
    // arithmetic width (and thereby suppress overflow inside a child).
    if(node.kind!=scalar_kind::leaf) {
        auto const intrinsic=infer_scalar_type<Catalog>(p,index);
        if(intrinsic!=std::meta::info{})type=intrinsic;
    }
    bound.type=type;
    if(component_scalar(node.kind)) {
        auto const signature=describe_component<Catalog>(p,index);
        auto const children=node.children();
        for(std::size_t i=0;i<children.size();++i)if(children[i]!=max_scalar_nodes) {
            bind_scalar<Catalog>(p,children[i],signature.operands[i],sql);
            auto const& child=p.scalars[children[i]];
            bound.nullable|=child.nullable;bound.aggregate_value|=child.aggregate_value;
        }
        bound.nullable|=signature.nullable;bound.text_bytes=signature.text_bytes;
        p.checked_expressions|=row_expression && signature.checked;
        return;
    }
    if(arithmetic(node.kind))if(auto const types=specialized_arithmetic_operands<Catalog>(p,node);types.result!=std::meta::info{}) {
        bind_scalar<Catalog>(p,node.first,types.first,sql);
        if(!unary_arithmetic(node.kind))bind_scalar<Catalog>(p,node.second,types.second,sql);
        bound.nullable=p.scalars[node.first].nullable || (!unary_arithmetic(node.kind) && p.scalars[node.second].nullable);
        bound.aggregate_value=p.scalars[node.first].aggregate_value || (!unary_arithmetic(node.kind) && p.scalars[node.second].aggregate_value);
        p.checked_expressions|=row_expression;return;
    }
    if(node.kind==scalar_kind::grouping || node.kind==scalar_kind::current_date) {
        bound.nullable=false;
        p.checked_expressions|=row_expression && node.kind==scalar_kind::current_date && node.value.integer!=0;
        return;
    }
    if(node.kind==scalar_kind::array_literal) {
        auto const element=array_literal_element<Catalog>(p,node);
        bound.nullable=node.array_null;
        for(auto arg=node.first;arg!=max_scalar_nodes;arg=p.syntax.scalars[arg].second) {
            auto const child=p.syntax.scalars[arg].first;
            bind_scalar<Catalog>(p,child,element,sql);bound.aggregate_value|=p.scalars[child].aggregate_value;
        }
        p.checked_expressions|=!node.pagination;return;
    }
    if(node.kind==scalar_kind::string_agg_arguments || node.kind==scalar_kind::to_date) {
        if(node.kind==scalar_kind::to_date) {
            auto const& pattern=p.syntax.scalars[node.second];
            if(pattern.kind!=scalar_kind::leaf || (pattern.value.kind!=operand_kind::null_value && (pattern.value.kind!=operand_kind::string || !ctdb::detail::numeric_date_template(decode_string(sql,pattern.value.begin,pattern.value.size)))))throw "ctdb SQL: TO_DATE requires a literal numeric YYYY/MM/DD template";
        }
        for(auto child:{node.first,node.second}) {
            auto const source=contextual_scalar_type<Catalog>(p,child);
            if(source!=std::meta::info{} && !text_type(source))throw "ctdb SQL: text aggregate/date input requires TEXT operands";
            bind_scalar<Catalog>(p,child,source==std::meta::info{}?std::meta::dealias(^^std::string_view):source,sql);
            bound.aggregate_value|=p.scalars[child].aggregate_value;bound.nullable|=p.scalars[child].nullable;
        }
        p.checked_expressions|=!node.pagination;return;
    }

    if(node.kind==scalar_kind::repeat || node.kind==scalar_kind::md5 || node.kind==scalar_kind::digest || node.kind==scalar_kind::hmac || node.kind==scalar_kind::bytea_literal) {
        auto const value=node.kind==scalar_kind::repeat?repeated_literal(p.syntax,node,sql):constant_digest_input(p.syntax,index,sql);
        bound.nullable=!value.has_value();bound.text_bytes=value?std::max(std::size_t{1},value->size()):1;
        return;
    }
    if(node.kind==scalar_kind::values_column) { bind_values_column<Catalog>(p,index,type,sql);return; }
    if(node.kind==scalar_kind::number_format) {
        auto source=contextual_scalar_type<Catalog>(p,node.first);
        if(source==std::meta::info{})source=std::meta::dealias(^^typename std::int64_t);
        if(!std::meta::is_integral_type(source) || source==^^bool)throw "ctdb SQL: integer TO_CHAR requires an integer argument";
        auto const format=p.syntax.scalars[node.second];
        if(format.kind!=scalar_kind::leaf || (format.value.kind!=operand_kind::string && format.value.kind!=operand_kind::null_value))throw "ctdb SQL: TO_CHAR currently requires a literal format";
        bind_scalar<Catalog>(p,node.first,source,sql);
        bind_scalar<Catalog>(p,node.second,std::meta::dealias(^^std::string_view),sql);
        auto const pattern=format.value.kind==operand_kind::string?decode_string(sql,format.value.begin,format.value.size):std::string{};
        (void)ctdb::detail::parse_number_format<16384>(pattern);
        bound.nullable=p.scalars[node.first].nullable || p.scalars[node.second].nullable;
        bound.aggregate_value=p.scalars[node.first].aggregate_value;
        bound.text_bytes=std::max(std::size_t{32},pattern.size()+32);return;
    }
    if(node.kind==scalar_kind::mac_set7bit) {
        auto const source=contextual_scalar_type<Catalog>(p,node.first);
        if(source!=std::meta::info{} && source!=std::meta::dealias(^^ctdb::macaddr8_value))throw "ctdb SQL: MACADDR8_SET7BIT requires MACADDR8";
        bind_scalar<Catalog>(p,node.first,std::meta::dealias(^^ctdb::macaddr8_value),sql);
        bound.nullable=p.scalars[node.first].nullable;bound.aggregate_value=p.scalars[node.first].aggregate_value;return;
    }
    if(node.kind==scalar_kind::float_math || node.kind==scalar_kind::float_send || node.kind==scalar_kind::float_from_bits) {
        bool const exact_power=node.kind==scalar_kind::float_math && type==^^ctdb::decimal_value;
        if(exact_power) {
            auto const base=p.syntax.scalars[node.first];
            if(base.kind!=scalar_kind::leaf || base.value.kind!=operand_kind::integer || base.value.integer!=0)throw "ctdb SQL: general NUMERIC POWER is unsupported; use FLOAT8 explicitly";
        }
        for(auto child:std::array{node.first,node.second})if(child!=max_scalar_nodes) {
            auto source=contextual_scalar_type<Catalog>(p,child);
            if(node.kind==scalar_kind::float_from_bits) {
                auto const integer=std::meta::dealias(node.cast_type==data_type::real?^^typename std::int32_t:^^typename std::int64_t);
                if(source!=std::meta::info{} && source!=integer)throw "ctdb SQL: float bit construction requires a matching-width integer";
                source=integer;
            } else {
                if(source==std::meta::info{})source=node.kind==scalar_kind::float_send?reflected_type(node.cast_type):^^ctdb::floating_value;
                if(!fractional_type(source) && !(std::meta::is_integral_type(source) && !bool_type(source)))throw "ctdb SQL: floating functions require numeric operands";
            }
            if(node.kind==scalar_kind::float_math && (node.float_op==ctdb::detail::float_operation::ln || node.float_op==ctdb::detail::float_operation::exp) && source==^^ctdb::decimal_value)throw "ctdb SQL: NUMERIC logarithm/exponential is unsupported; use FLOAT8 explicitly";
            bind_scalar<Catalog>(p,child,source,sql);bound.nullable|=p.scalars[child].nullable;bound.aggregate_value|=p.scalars[child].aggregate_value;
        }
        if(node.kind==scalar_kind::float_send)bound.text_bytes=node.cast_type==data_type::real?4:8;
        p.checked_expressions|=row_expression;return;
    }
    if(node.kind==scalar_kind::input_valid || node.kind==scalar_kind::boolean_argument) { bind_validation_argument<Catalog>(p,index,sql);return; }
    if(node.kind==scalar_kind::temporal_part) { bind_temporal_part<Catalog>(p,index,sql);return; }
    if(numeric_function(node.kind)) { bind_numeric_function<Catalog>(p,index,sql);return; }
    if(node.kind==scalar_kind::sql_format || node.kind==scalar_kind::quote_text) {bind_sql_format<Catalog>(p,index,sql);return;}
    if(concat_function(node.kind)) {bind_concat_function<Catalog>(p,index,sql);return;}
    if(null_count(node.kind)) { bind_null_count<Catalog>(p,index,type,sql);return; }
    if(node.kind==scalar_kind::integer_function) {
        bind_integer_function<Catalog>(p,index,sql);return;
    }
    if(node.kind==scalar_kind::string_function) {
        bind_string_function<Catalog>(p,index,sql);return;
    }
    if(node.kind==scalar_kind::concatenate) { bind_concatenation<Catalog>(p,index,sql);return; }
    if(scalar_conversion(node.kind)) {
        bind_conversion<Catalog>(p,index,type,sql);return;
    }
    if(node.kind==scalar_kind::simple_case) { bind_simple_case<Catalog>(p,index,type,sql);return; }
    if(node.kind==scalar_kind::boolean_value) {bound.nullable=true;return;}
    if(node.kind==scalar_kind::reduction) {
        bind_scalar_reduction<Catalog>(p,index,type,sql);return;
    }
    if((node.kind==scalar_kind::add || node.kind==scalar_kind::subtract) && bind_date_arithmetic<Catalog>(p,index,sql))return;
    if(arithmetic(node.kind)) {
        if((type==^^ctdb::floating_value || type==^^ctdb::real_value) && node.kind==scalar_kind::remainder)throw "ctdb SQL: floating remainder is not supported";
        if((!fractional_type(type) && !std::meta::is_integral_type(type) && !numeric_type(type)) || bool_type(type))throw "ctdb SQL: arithmetic requires integer operands";
        if(node.kind==scalar_kind::integral_quotient) {
            for(auto child:{node.first,node.second}) {
                auto const source=contextual_scalar_type<Catalog>(p,child);
                if(source!=std::meta::info{} && (bool_type(source) || (!std::meta::is_integral_type(source) && !numeric_type(source) && source!=^^ctdb::decimal_value)))
                    throw "ctdb SQL: DIV requires exact numeric operands";
            }
        }
        if(node.kind!=scalar_kind::positive)p.checked_expressions|=row_expression;
    }
    if(unary_arithmetic(node.kind)) {
        bind_scalar<Catalog>(p,node.first,type,sql);
        auto const& child=p.scalars[node.first];
        bound.aggregate_value=child.aggregate_value;bound.nullable=child.nullable;
        return;
    }
    if(binary_scalar(node.kind)) { bind_binary_scalar<Catalog>(p,index,type,sql);return; }
    if(node.kind!=scalar_kind::leaf)throw "ctdb SQL: unhandled scalar binding";
    bind_leaf_scalar<Catalog>(p,index,type,sql);
}
// Compare parsed FILTER trees after resolving references, ignoring aliases and SQL formatting.
template<class Catalog> consteval bool same_filter(plan const&,std::size_t,std::size_t,std::string_view);
template<class Catalog> consteval bool same_scalar(plan const& p,std::size_t a,std::size_t b,std::string_view sql) {
    if(a==max_scalar_nodes || b==max_scalar_nodes)return a==b;
    auto const x=p.syntax.scalars[a],y=p.syntax.scalars[b];
    if(x.kind!=y.kind)return false;
    if(x.truncation!=y.truncation || x.extraction!=y.extraction || x.quoting!=y.quoting)return false;
    if(x.kind==scalar_kind::temporal_part && x.cast_type!=y.cast_type)return false;
    if(x.kind==scalar_kind::float_math && x.float_op!=y.float_op)return false;
    if((x.kind==scalar_kind::float_send || x.kind==scalar_kind::float_from_bits) && x.cast_type!=y.cast_type)return false;
    if(x.kind==scalar_kind::values_column)return x.value.integer==y.value.integer;
    if(x.kind==scalar_kind::boolean_value)return same_filter<Catalog>(p,x.condition,y.condition,sql);
    if(x.kind==scalar_kind::reduction) {
        auto const a=x.value.column,b=y.value.column;
        if(a.function!=b.function || a.aggregate_star!=b.aggregate_star || a.aggregate_distinct!=b.aggregate_distinct || !same_filter<Catalog>(p,a.filter_root,b.filter_root,sql))return false;
        if(a.aggregate_star)return true;
        if(a.expression!=max_scalar_nodes || b.expression!=max_scalar_nodes)return same_scalar<Catalog>(p,a.expression,b.expression,sql);
        return resolve<Catalog>(p,a)==resolve<Catalog>(p,b);
    }
    if(x.kind==scalar_kind::array_literal && (x.array_null!=y.array_null || x.array_cast!=y.array_cast || x.cast_type!=y.cast_type || x.cast_width!=y.cast_width))return false;
    if(x.kind==scalar_kind::concat_argument && x.variadic!=y.variadic)return false;
    if(x.kind==scalar_kind::integer_function && x.operation!=y.operation)return false;
    if(x.kind==scalar_kind::string_function && resolved_string_function<Catalog>(p,x)!=resolved_string_function<Catalog>(p,y))return false;
    if((scalar_conversion(x.kind) || x.kind==scalar_kind::input_valid) && (x.cast_type!=y.cast_type || x.cast_width!=y.cast_width))return false;
    if(x.kind!=scalar_kind::leaf)return same_scalar<Catalog>(p,x.first,y.first,sql) && same_scalar<Catalog>(p,x.second,y.second,sql) &&
        (x.kind!=scalar_kind::conditional || same_filter<Catalog>(p,x.condition,y.condition,sql)) &&
        same_scalar<Catalog>(p,x.third,y.third,sql) && same_scalar<Catalog>(p,x.fourth,y.fourth,sql);
    if(x.value.kind!=y.value.kind)return false;
    switch(x.value.kind) {
    case operand_kind::column:return resolve<Catalog>(p,x.value.column)==resolve<Catalog>(p,y.value.column);
    case operand_kind::parameter:return x.value.parameter==y.value.parameter;
    case operand_kind::decimal:return sql.substr(x.value.begin,x.value.size)==sql.substr(y.value.begin,y.value.size);
    case operand_kind::bits: {
        auto a=decode_string(sql,x.value.begin,x.value.size),b=decode_string(sql,y.value.begin,y.value.size);
        // Prefix spelling has no significance, but the literal payload does.
        a[0]=lower(a[0]);b[0]=lower(b[0]);return a==b;
    }
    case operand_kind::string:return decode_string(sql,x.value.begin,x.value.size)==decode_string(sql,y.value.begin,y.value.size);
    default:return x.value.integer==y.value.integer;
    }
}
template<class Catalog> consteval bool same_filter(plan const& p, std::size_t a, std::size_t b, std::string_view sql) {
    if (a == max_boolean_nodes || b == max_boolean_nodes) return a == b;
    auto const left = p.syntax.boolean_nodes[a], right = p.syntax.boolean_nodes[b];
    if (left.kind != right.kind) return false;
    if (left.kind == boolean_kind::constant) return left.left == right.left;
    if (left.kind == boolean_kind::scalar)return same_scalar<Catalog>(p,left.left,right.left,sql);
    if (left.kind == boolean_kind::comparison) {
        auto const& x = p.syntax.conditions[left.left];
        auto const& y = p.syntax.conditions[right.left];
        if (x.c_collation != y.c_collation || x.has_escape != y.has_escape) return false;
        if(x.has_escape) {
            if(x.escape.kind!=y.escape.kind)return false;
            if(dynamic_escape(x)) {if(!same_scalar<Catalog>(p,x.escape.begin,y.escape.begin,sql))return false;}
            else if(decode_string(sql,x.escape.begin,x.escape.size)!=decode_string(sql,y.escape.begin,y.escape.size))return false;
        }
        if (x.op != y.op || (x.left.expression!=max_scalar_nodes || y.left.expression!=max_scalar_nodes ? !same_scalar<Catalog>(p,x.left.expression,y.left.expression,sql) : resolve<Catalog>(p, x.left) != resolve<Catalog>(p, y.left)) || x.right.kind != y.right.kind)
            return false;
        if (unary_comparison(x.op)) return true;
        switch (x.right.kind) {
        case operand_kind::expression:return same_scalar<Catalog>(p,x.right.begin,y.right.begin,sql);
        case operand_kind::column: return resolve<Catalog>(p, x.right.column) == resolve<Catalog>(p, y.right.column);
        case operand_kind::parameter: return x.right.parameter == y.right.parameter;
        case operand_kind::string:
            return decode_string(sql, x.right.begin, x.right.size) == decode_string(sql, y.right.begin, y.right.size);
        default: return x.right.integer == y.right.integer;
        }
    }
    return same_filter<Catalog>(p, left.left, right.left, sql) &&
        (left.kind == boolean_kind::negation || same_filter<Catalog>(p, left.right, right.right, sql));
}
template<class Catalog> consteval std::size_t having_output(plan const& p, column_ref const& ref, std::string_view sql) {
    // Output aliases are deliberately not visible in HAVING in PostgreSQL.
    auto const source = ref.aggregate_star ? column_handle{} : resolve<Catalog>(p, ref);
    for (std::size_t i = 0; i < p.output_count; ++i) {
        auto const& out = p.outputs[i];
        if (out.expression==max_scalar_nodes && out.function == ref.function && out.aggregate_star == ref.aggregate_star && out.aggregate_distinct==ref.aggregate_distinct &&
            (ref.aggregate_star || out.source == source) && same_filter<Catalog>(p, out.filter_root, ref.filter_root, sql))
            return i;
    }
    // Non-null input columns make unfiltered COUNT(column) equal COUNT(*).
    // Keep this hidden cardinality as one scalar during reduction, not in public rows.
    if (ref.function == aggregate::count && !ref.aggregate_distinct && ref.filter_root == max_boolean_nodes &&
        (ref.aggregate_star || !nullable_type(column_type<Catalog>(p, resolve<Catalog>(p,ref))))) return max_columns;
    throw "ctdb SQL: HAVING references must appear in SELECT with the same aggregate and FILTER";
}
// Direct scalar edges only. Callers own recursion, aggregate boundaries and
// grouping equivalence; false stops visitation without evaluating later edges.
constexpr bool scalar_children_match(scalar_node const& node,auto&& scalar,auto&& boolean) {
    if(node.kind==scalar_kind::boolean_value)return boolean(node.condition);
    for(auto child:{node.first,node.second,node.third,node.fourth})
        if(child!=max_scalar_nodes && !scalar(child))return false;
    return node.kind!=scalar_kind::conditional || boolean(node.condition);
}
constexpr bool expression_aggregate(select_statement const&,std::size_t);
constexpr bool reference_aggregate(select_statement const& s,column_ref const& ref) {
    return ref.function!=aggregate::none || (ref.expression!=max_scalar_nodes && expression_aggregate(s,ref.expression));
}
constexpr bool boolean_aggregate(select_statement const& s,std::size_t index) {
    if(index==max_boolean_nodes)return false;
    auto const n=s.boolean_nodes[index];
    if(n.kind==boolean_kind::constant)return false;
    if(n.kind==boolean_kind::scalar)return expression_aggregate(s,n.left);
    if(n.kind==boolean_kind::comparison) {
        auto const c=s.conditions[n.left];
        return reference_aggregate(s,c.left) || (c.right.kind==operand_kind::expression && expression_aggregate(s,c.right.begin)) ||
            (dynamic_escape(c) && expression_aggregate(s,c.escape.begin));
    }
    return boolean_aggregate(s,n.left) || (n.kind!=boolean_kind::negation && boolean_aggregate(s,n.right));
}
constexpr bool expression_aggregate(select_statement const& s,std::size_t index) {
    if(index==max_scalar_nodes)return false;
    auto const n=s.scalars[index];
    if(n.kind==scalar_kind::reduction || n.kind==scalar_kind::grouping)return true;
    if(n.kind==scalar_kind::leaf)return false;
    return !scalar_children_match(n,[&](auto child){return !expression_aggregate(s,child);},
        [&](auto condition){return !boolean_aggregate(s,condition);});
}
// Every join-tree leaf uses the same equality proof. Bound relations are explicit, so future or null-extended rows cannot
// accidentally act as an index driver.
constexpr auto join_where_roots(select_statement const& syntax) {
    auto root=syntax.where_root;
    for(std::size_t i=0;i<syntax.relation_count;++i)
        if(null_extended(syntax,i))root=max_boolean_nodes;
    return std::array{root};
}
template<auto Roots,auto Bound,class Catalog> consteval auto tree_join_source(plan const& p,std::size_t target,std::meta::info field) {
    for(auto root:Roots)if(auto source=unique_join_source<Catalog>(p,root,target,field,Bound))return source;
    return std::optional<column_handle>{};
}
template<class Catalog,auto const& P,std::size_t Target,auto Roots,auto Bound> consteval unique_join tree_unique_join() {
    using Row=[:Catalog::row(P.tables[Target]):];
    for(auto const& key:ctdb::detail::unique_definitions<Row>()) {
        unique_join result;
        for(auto field:key.fields) {
            auto source=tree_join_source<Roots,Bound,Catalog>(P,Target,field);
            if(!source){result.size=0;break;}
            result.source[result.size]=*source;
            auto const fields=ctdb::detail::members<Row>();
            for(std::size_t i=0;i<fields.size();++i)if(fields[i]==field)result.target[result.size]={Target,i};
            ++result.size;
        }
        if(result.size)return result;
    }
    return {};
}
template<auto Roots,std::size_t Root> consteval auto join_predicates() {
    std::array<std::size_t,Roots.size()+1> result{};
    std::ranges::copy(Roots,result.begin());result.back()=Root;return result;
}
template<auto Bound,auto Node> consteval auto joined_relations() {
    auto result=Bound;
    for(std::size_t i=Node.first;i<Node.last;++i)result[i]=true;
    return result;
}

template<class Catalog> consteval void grouped_expression(plan const&,std::size_t,std::string_view);
template<class Catalog> consteval void grouped_column(plan const& p,column_ref const& ref,std::string_view sql) {
    if(ref.expression!=max_scalar_nodes) {grouped_expression<Catalog>(p,ref.expression,sql);return;}
    if(ref.function!=aggregate::none)return;
    auto const source=resolve<Catalog>(p,ref);
    for(auto key:std::span(p.grouping.data(),p.grouping_count))
        if(p.outputs[key].expression==max_scalar_nodes && p.outputs[key].source==source)return;
    if(!p.grouping_count)throw "ctdb SQL: cannot mix aggregate and nonaggregate results without GROUP BY";
    throw "ctdb SQL: selected nonaggregate column must occur in GROUP BY";
}
template<class Catalog> consteval void grouped_boolean(plan const& p,std::size_t index,std::string_view sql) {
    if(index==max_boolean_nodes)return;
    auto const n=p.syntax.boolean_nodes[index];
    if(n.kind==boolean_kind::constant)return;
    if(n.kind==boolean_kind::scalar){grouped_expression<Catalog>(p,n.left,sql);return;}
    if(n.kind==boolean_kind::comparison) {
        auto const c=p.syntax.conditions[n.left];grouped_column<Catalog>(p,c.left,sql);
        if(unary_comparison(c.op))return;
        if(c.right.kind==operand_kind::column)grouped_column<Catalog>(p,c.right.column,sql);
        if(c.right.kind==operand_kind::expression)grouped_expression<Catalog>(p,c.right.begin,sql);
        if(dynamic_escape(c))grouped_expression<Catalog>(p,c.escape.begin,sql);
    } else {
        grouped_boolean<Catalog>(p,n.left,sql);
        if(n.kind!=boolean_kind::negation)grouped_boolean<Catalog>(p,n.right,sql);
    }
}
template<class Catalog> consteval void grouped_expression(plan const& p,std::size_t index,std::string_view sql) {
    if(index==max_scalar_nodes)return;
    for(auto key:std::span(p.grouping.data(),p.grouping_count))
        if(p.outputs[key].expression!=max_scalar_nodes && same_scalar<Catalog>(p,index,p.outputs[key].expression,sql))return;
    auto const n=p.syntax.scalars[index];
    if(n.kind==scalar_kind::reduction || n.kind==scalar_kind::grouping)return;
    if(n.kind==scalar_kind::values_column)throw "ctdb SQL: selected nonaggregate column must occur in GROUP BY";
    if(n.kind==scalar_kind::leaf) {if(n.value.kind==operand_kind::column)grouped_column<Catalog>(p,n.value.column,sql);return;}
    (void)scalar_children_match(n,[&](auto child){grouped_expression<Catalog>(p,child,sql);return true;},
        [&](auto condition){grouped_boolean<Catalog>(p,condition,sql);return true;});
}
template<class Catalog> consteval void seed_parameter(plan& p,std::size_t index,std::meta::info type) {
    if(type==std::meta::info{})return;
    type=scalar_type(type);
    if(p.parameter_used[index] && scalar_type(parameter_type<Catalog>(p,index))!=type)throw "ctdb SQL: parameter has conflicting inferred types";
    p.expression_parameters[index]=optional_scalar(type);p.parameter_used[index]=true;p.parameter_count=std::max(p.parameter_count,index+1);
}
template<class Catalog> consteval void seed_scalar(plan&,std::size_t,std::meta::info);
template<class Catalog> consteval void seed_simple_case(plan& p,std::size_t index,std::meta::info expected) {
    auto const& n=p.syntax.scalars[index];
    auto const comparison=case_comparison_type<Catalog>(p,n);
    auto seed_comparison=[&](std::size_t child) {
        auto const intrinsic=contextual_scalar_type<Catalog>(p,child);
        seed_scalar<Catalog>(p,child,intrinsic==std::meta::info{}?comparison:intrinsic);
    };
    for_case_operand(p.syntax,n,seed_comparison);
    seed_scalar<Catalog>(p,n.second,expected);
}
template<class Catalog> consteval void seed_temporal_child(plan& p,std::size_t index,std::meta::info fallback) {
    auto const child=p.syntax.scalars[index].first;
    auto const source=contextual_scalar_type<Catalog>(p,child);
    seed_scalar<Catalog>(p,child,source==std::meta::info{}?fallback:source);
}
template<class Catalog> consteval bool seed_date_arithmetic(plan& p,std::size_t index) {
    auto const& n=p.syntax.scalars[index];
    auto const first=contextual_scalar_type<Catalog>(p,n.first),second=contextual_scalar_type<Catalog>(p,n.second);
    if((first!=^^ctdb::date_value) && (second!=^^ctdb::date_value))return false;
    auto const integer=std::meta::dealias(^^typename std::int32_t);
    seed_scalar<Catalog>(p,n.first,first==std::meta::info{}?integer:first);
    seed_scalar<Catalog>(p,n.second,second==std::meta::info{}?integer:second);
    return true;
}
template<class Catalog> consteval void seed_string_function(plan& p,std::size_t index) {
    auto const& n=p.syntax.scalars[index];auto const function=resolved_string_function<Catalog>(p,n);
    auto seed=[&](std::size_t child,bool integer) {
        auto const intrinsic=contextual_scalar_type<Catalog>(p,child);
        auto const fallback=integer?std::meta::dealias(^^typename std::int32_t):std::meta::dealias(^^std::string_view);
        seed_scalar<Catalog>(p,child,intrinsic==std::meta::info{}?fallback:intrinsic);
    };
    seed(n.first,false);
    if(n.second!=max_scalar_nodes)seed(n.second,ctdb::detail::string_integer_argument(function,1));
    if(n.third!=max_scalar_nodes)seed(n.third,ctdb::detail::string_integer_argument(function,2));
    if(n.fourth!=max_scalar_nodes)seed(n.fourth,true);
}
template<class Catalog> consteval void seed_concatenation(plan& p,std::size_t index) {
    auto const& n=p.syntax.scalars[index];
    auto const [a,b]=bit_concatenation_operands<Catalog>(p,n);
    if(ctdb::detail::bit_type(a) && ctdb::detail::bit_type(b)) {seed_scalar<Catalog>(p,n.first,a);seed_scalar<Catalog>(p,n.second,b);return;}
    for(auto child:{n.first,n.second}) {
        auto const intrinsic=contextual_scalar_type<Catalog>(p,child);
        seed_scalar<Catalog>(p,child,intrinsic==std::meta::info{}?std::meta::dealias(^^std::string_view):intrinsic);
    }
}
template<class Catalog> consteval void seed_binary_operands(plan& p,std::size_t index,std::meta::info expected) {
    auto const& n=p.syntax.scalars[index];
    auto a=arithmetic(n.kind)?contextual_scalar_type<Catalog>(p,n.first):infer_scalar_type<Catalog>(p,n.first);
    auto b=arithmetic(n.kind)?contextual_scalar_type<Catalog>(p,n.second):infer_scalar_type<Catalog>(p,n.second);
    if(ctdb::detail::bit_type(a) || ctdb::detail::bit_type(b)) {
        a=contextual_scalar_type<Catalog>(p,n.first);b=contextual_scalar_type<Catalog>(p,n.second);
    }
    auto const common=n.kind==scalar_kind::integral_quotient?^^ctdb::decimal_value:common_expression_type<Catalog>(p,n,common_scalar_type(a,b));
    if(n.kind!=scalar_kind::nullif) a=b=common==std::meta::info{}?expected:common;
    else {if(a==std::meta::info{})a=common;if(b==std::meta::info{})b=common;}
    seed_scalar<Catalog>(p,n.first,a);seed_scalar<Catalog>(p,n.second,b);
}
template<class Catalog> consteval void seed_scalar(plan& p,std::size_t index,std::meta::info expected) {
    auto const n=p.syntax.scalars[index];
    if(component_scalar(n.kind)) {
        auto const signature=describe_component<Catalog>(p,index);
        auto const children=n.children();
        for(std::size_t i=0;i<children.size();++i)if(children[i]!=max_scalar_nodes)
            seed_scalar<Catalog>(p,children[i],signature.operands[i]);
        return;
    }
    if(n.kind==scalar_kind::array_literal) {
        auto const element=array_literal_element<Catalog>(p,n);
        for(auto arg=n.first;arg!=max_scalar_nodes;arg=p.syntax.scalars[arg].second)seed_scalar<Catalog>(p,p.syntax.scalars[arg].first,element);
        return;
    }
    if(n.kind==scalar_kind::string_agg_arguments || n.kind==scalar_kind::to_date) {
        seed_scalar<Catalog>(p,n.first,std::meta::dealias(^^std::string_view));seed_scalar<Catalog>(p,n.second,std::meta::dealias(^^std::string_view));return;
    }
    if(n.kind==scalar_kind::grouping || n.kind==scalar_kind::current_date)return;
    if(n.kind==scalar_kind::number_format){auto const t=contextual_scalar_type<Catalog>(p,n.first);seed_scalar<Catalog>(p,n.first,t==std::meta::info{}?std::meta::dealias(^^typename std::int64_t):t);seed_scalar<Catalog>(p,n.second,std::meta::dealias(^^std::string_view));return;}
    if(n.kind==scalar_kind::mac_set7bit){seed_scalar<Catalog>(p,n.first,std::meta::dealias(^^ctdb::macaddr8_value));return;}
    if(n.kind==scalar_kind::repeat || n.kind==scalar_kind::md5 || n.kind==scalar_kind::digest || n.kind==scalar_kind::hmac || n.kind==scalar_kind::bytea_literal)return;
    if(n.kind==scalar_kind::values_column) {
        for(std::size_t row=0;row<p.syntax.values_rows;++row)
            seed_scalar<Catalog>(p,p.syntax.values_cells[row*p.syntax.values_columns+n.value.integer],expected);
        return;
    }
    if(n.kind==scalar_kind::leaf) {
        if(n.value.kind==operand_kind::parameter) {
            if(p.parameter_used[n.value.parameter]) {
                if(expected!=std::meta::info{})(void)common_scalar_type(scalar_type(parameter_type<Catalog>(p,n.value.parameter)),expected);
            } else seed_parameter<Catalog>(p,n.value.parameter,expected);
        }
        return;
    }
    if(n.kind==scalar_kind::simple_case) {
        seed_simple_case<Catalog>(p,index,expected);return;
    }
    if(n.kind==scalar_kind::sql_format || n.kind==scalar_kind::quote_text) {
        if(n.kind==scalar_kind::quote_text) {
            seed_scalar<Catalog>(p,n.first,contextual_scalar_type<Catalog>(p,n.first));return;
        }
        seed_scalar<Catalog>(p,n.first,std::meta::dealias(^^std::string_view));
        for(auto arg=n.second;arg!=max_scalar_nodes;arg=p.syntax.scalars[arg].second) {
            auto const child=p.syntax.scalars[arg].first;auto source=contextual_scalar_type<Catalog>(p,child);
            if(source==std::meta::info{})source=std::meta::dealias(^^std::string_view);
            seed_scalar<Catalog>(p,child,source);
        }
        return;
    }
    if(concat_function(n.kind)) {
        for(auto arg=n.first;arg!=max_scalar_nodes;arg=p.syntax.scalars[arg].second) {
            auto const child=p.syntax.scalars[arg].first;auto const source=contextual_scalar_type<Catalog>(p,child);
            seed_scalar<Catalog>(p,child,source);
        }
        if(n.second!=max_scalar_nodes)seed_scalar<Catalog>(p,n.second,std::meta::dealias(^^std::string_view));
        return;
    }
    if(null_count(n.kind)) {
        seed_scalar<Catalog>(p,n.first,contextual_scalar_type<Catalog>(p,n.first));
        if(n.second!=max_scalar_nodes)seed_scalar<Catalog>(p,n.second,std::meta::dealias(^^typename std::int32_t));
        return;
    }
    if(n.kind==scalar_kind::input_valid || n.kind==scalar_kind::boolean_argument) {
        auto type=contextual_scalar_type<Catalog>(p,n.first);
        if(type==std::meta::info{})type=n.kind==scalar_kind::input_valid?std::meta::dealias(^^std::string_view):^^bool;
        seed_scalar<Catalog>(p,n.first,type);return;
    }
    if(n.kind==scalar_kind::temporal_part) {
        seed_temporal_child<Catalog>(p,index,^^ctdb::time_value);return;
    }
    if(n.kind==scalar_kind::float_math || n.kind==scalar_kind::float_send || n.kind==scalar_kind::float_from_bits) {
        for(auto child:std::array{n.first,n.second})if(child!=max_scalar_nodes) {
            auto source=contextual_scalar_type<Catalog>(p,child);
            if(source==std::meta::info{})source=n.kind==scalar_kind::float_from_bits?std::meta::dealias(n.cast_type==data_type::real?^^typename std::int32_t:^^typename std::int64_t):n.kind==scalar_kind::float_send?reflected_type(n.cast_type):^^ctdb::floating_value;
            seed_scalar<Catalog>(p,child,source);
        }
        return;
    }
    if(numeric_function(n.kind)) {
        auto const source=contextual_scalar_type<Catalog>(p,n.first);
        seed_scalar<Catalog>(p,n.first,source==std::meta::info{}?(n.second==max_scalar_nodes?^^ctdb::floating_value:^^ctdb::decimal_value):source);
        if(n.second!=max_scalar_nodes)seed_scalar<Catalog>(p,n.second,std::meta::dealias(^^typename std::int32_t));
        return;
    }
    if(n.kind==scalar_kind::integer_function) {
        auto const types=integer_operands<Catalog>(p,n);
        seed_scalar<Catalog>(p,n.first,types.first);
        if(!ctdb::detail::integer_unary(n.operation))seed_scalar<Catalog>(p,n.second,types.second);
        return;
    }
    if((n.kind==scalar_kind::add || n.kind==scalar_kind::subtract) && seed_date_arithmetic<Catalog>(p,index))return;
    if(arithmetic(n.kind))if(auto const types=specialized_arithmetic_operands<Catalog>(p,n);types.result!=std::meta::info{}) {
        seed_scalar<Catalog>(p,n.first,types.first);if(!unary_arithmetic(n.kind))seed_scalar<Catalog>(p,n.second,types.second);return;
    }
    if(n.kind==scalar_kind::string_function) {
        seed_string_function<Catalog>(p,index);return;
    }
    if(n.kind==scalar_kind::concatenate) {
        seed_concatenation<Catalog>(p,index);return;
    }
    if(scalar_conversion(n.kind)) {
        auto const source=infer_scalar_type<Catalog>(p,n.first);
        seed_scalar<Catalog>(p,n.first,source==std::meta::info{}?reflected_type(n.cast_type):source);return;
    }
    if(unary_arithmetic(n.kind)) {
        auto const intrinsic=infer_scalar_type<Catalog>(p,n.first);
        seed_scalar<Catalog>(p,n.first,intrinsic==std::meta::info{}?expected:intrinsic);return;
    }
    if(n.kind==scalar_kind::boolean_value)return;
    if(n.kind==scalar_kind::reduction) {
        if(n.value.column.expression!=max_scalar_nodes) {
            auto const arg=n.value.column.expression;seed_scalar<Catalog>(p,arg,infer_scalar_type<Catalog>(p,arg));
        }
        return;
    }
    if(!binary_scalar(n.kind))throw "ctdb SQL: unhandled scalar parameter seeding";
    seed_binary_operands<Catalog>(p,index,expected);
}
template<class Catalog> consteval void seed_condition(plan& p,predicate const& c) {
    auto a=c.left.expression!=max_scalar_nodes ? contextual_scalar_type<Catalog>(p,c.left.expression) : scalar_type(column_type<Catalog>(p,resolve<Catalog>(p,c.left)));
    auto b=std::meta::info{};
    if(unary_comparison(c.op)) {
        if(c.op!=comparison::is_null)a=^^bool;
    } else {
        switch(c.right.kind) {
        case operand_kind::column:b=scalar_type(column_type<Catalog>(p,resolve<Catalog>(p,c.right.column)));break;
        case operand_kind::expression:b=contextual_scalar_type<Catalog>(p,c.right.begin);break;
        case operand_kind::parameter:if(p.parameter_used[c.right.parameter])b=scalar_type(parameter_type<Catalog>(p,c.right.parameter));break;
        case operand_kind::boolean:b=^^bool;break;
        case operand_kind::string:break;
        case operand_kind::integer:b=integer_literal_type(c.right.integer);break;
        default:break;
        }
    }
    if(a==std::meta::info{})a=b;
    if(c.left.expression!=max_scalar_nodes)seed_scalar<Catalog>(p,c.left.expression,a);
    if(!unary_comparison(c.op)) {
        if(c.right.kind==operand_kind::parameter)seed_parameter<Catalog>(p,c.right.parameter,pattern_comparison(c.op) && a==^^ctdb::name_view?std::meta::dealias(^^std::string_view):a);
        if(c.right.kind==operand_kind::expression)seed_scalar<Catalog>(p,c.right.begin,b==std::meta::info{}?a:b);
    }
}
template<class Catalog> consteval void seed_ordering_expressions(plan& p,std::span<ordering const> keys) {
    for(auto const& key:keys)
        if(key.column.expression!=max_scalar_nodes)
            seed_scalar<Catalog>(p,key.column.expression,infer_scalar_type<Catalog>(p,key.column.expression));
}
template<class Catalog> consteval void seed_row_count(plan& p,row_count const& count) {
    if(count.parameter)seed_parameter<Catalog>(p,count.parameter_index,^^typename std::int64_t);
    else if(count.expression!=max_scalar_nodes)
        seed_scalar<Catalog>(p,count.expression,infer_scalar_type<Catalog>(p,count.expression));
}
template<class Catalog> consteval void seed_query_clauses(plan& p) {
    if(p.syntax.values_alias.size)for(auto const index:std::span(p.syntax.values_expressions).first(p.syntax.values_columns))
        seed_scalar<Catalog>(p,index,infer_scalar_type<Catalog>(p,index));
    for(auto const& output:std::span(p.syntax.selections.data(),p.syntax.selection_count)) {
        auto const i=output.expression!=max_scalar_nodes?output.expression:output.column.expression;
        if(i!=max_scalar_nodes)seed_scalar<Catalog>(p,i,infer_scalar_type<Catalog>(p,i));
    }
    seed_ordering_expressions<Catalog>(p,std::span(p.syntax.distinct_columns).first(p.syntax.distinct_count));
    seed_ordering_expressions<Catalog>(p,std::span(p.syntax.ordering_columns).first(p.syntax.ordering_count));
    seed_ordering_expressions<Catalog>(p,std::span(p.syntax.grouping_columns).first(p.syntax.grouping_count));
    seed_row_count<Catalog>(p,p.syntax.limit);
    seed_row_count<Catalog>(p,p.syntax.offset);
}
template<class Catalog> consteval void seed_parameters(plan& p) {
    // Constraints from every clause are available before any result is generated.
    // At most 32 previously unknown parameters can acquire a type.
    for(std::size_t pass=0;pass<=max_parameters;++pass) {
        auto const before=p.expression_parameters;
        for(auto const& condition:std::span(p.syntax.conditions.data(),p.syntax.condition_count))
            seed_condition<Catalog>(p,condition);
        seed_query_clauses<Catalog>(p);
        if(before==p.expression_parameters)return;
    }
}
consteval name hidden_name(plan const& p) {
    for(std::size_t n=p.output_count;;++n) {
        auto const candidate=indexed_name("ctdb_internal_",n);
        if(!std::ranges::contains(std::span(p.outputs.data(),p.output_count),candidate,&output_field::identifier))return candidate;
    }
}
template<class Catalog> consteval std::size_t hidden_output(plan& p,column_ref const& ref,std::string_view sql) {
    auto const index=p.output_count;
    if(ref.expression!=max_scalar_nodes) {
        auto type=infer_scalar_type<Catalog>(p,ref.expression);
        if(type==std::meta::info{})type=std::meta::dealias(^^std::string_view);
        bind_scalar<Catalog>(p,ref.expression,type,sql);
        add_output(p,{},hidden_name(p));p.outputs[index].expression=ref.expression;
    } else add_output(p,resolve<Catalog>(p,ref),hidden_name(p));
    return index;
}
// PostgreSQL permits duplicate labels, but a name reference must select
// equivalent expressions. Ordinals remain unambiguous regardless of labels.
template<class Catalog> consteval std::size_t named_output(plan const& p,name label,std::string_view sql) {
    auto found=p.output_count;
    for(std::size_t i=0;i<p.visible_count;++i) {
        auto const& current=p.outputs[i];
        if(current.sql_identifier!=label)continue;
        if(found!=p.output_count) {
            auto const& previous=p.outputs[found];
            bool const equal=current.function!=aggregate::none && previous.function!=aggregate::none
                ?same_reduction<Catalog>(p,current,previous,sql)
                :current.function==aggregate::none && previous.function==aggregate::none &&
                    (current.expression!=max_scalar_nodes && previous.expression!=max_scalar_nodes
                        ?same_scalar<Catalog>(p,current.expression,previous.expression,sql)
                        :current.expression==previous.expression && current.source==previous.source);
            if(!equal)throw "ctdb SQL: ambiguous result label";
        } else found=i;
    }
    return found;
}
// ORDER BY and DISTINCT ON both prefer output aliases to input names.
template<class Catalog> consteval std::size_t sorting_output(plan& p,ordering const& key,std::string_view sql,bool allow_hidden) {
    std::size_t found = p.output_count;
    if (key.ordinal) found = key.ordinal - 1;
    else if(key.column.expression!=max_scalar_nodes) {
        auto const node=p.syntax.scalars[key.column.expression];
        auto const reduction=node.kind==scalar_kind::reduction ? bind_reduction<Catalog>(p,node.value.column,sql) : output_field{};
        for(std::size_t j=0;j<p.output_count;++j) {
            auto const& output=p.outputs[j];
            if((output.expression!=max_scalar_nodes && same_scalar<Catalog>(p,key.column.expression,output.expression,sql)) ||
               (node.kind==scalar_kind::reduction && output.function!=aggregate::none && same_reduction<Catalog>(p,reduction,output,sql))) {found=j;break;}
        }
    } else {
        if ((!key.c_collation || p.syntax.values_rows) && !key.column.qualifier.size)
            found=named_output<Catalog>(p,key.column.identifier,sql);
        if (found == p.output_count) {
            auto source = resolve<Catalog>(p, key.column);
            for (std::size_t j = 0; j < p.output_count; ++j)
                if (p.outputs[j].function == aggregate::none && p.outputs[j].expression==max_scalar_nodes && p.outputs[j].source == source) { found = j; break; }
        }
    }
    if(found==p.output_count && !key.ordinal && allow_hidden)found=hidden_output<Catalog>(p,key.column,sql);
    if(found>=p.output_count || (key.ordinal && key.ordinal>p.visible_count))throw "ctdb SQL: ORDER BY must name a selected field or valid ordinal";
    return found;
}
// Each join exposes an ordered SQL row: merged keys, remaining left columns,
// remaining right columns. These compile-time descriptors lower into the shared
// scalar AST; neither row payloads nor join-result buffers are created here.
struct join_column {name label;column_ref reference;std::meta::info type;};
consteval join_column const& join_column_named(std::vector<join_column> const& columns,name label) {
    auto const found=std::ranges::find(columns,label,&join_column::label);
    if(found==columns.end())throw "ctdb SQL: unknown column or relation qualifier";
    if(std::ranges::find(std::ranges::subrange(found+1,columns.end()),label,&join_column::label)!=columns.end())
        throw "ctdb SQL: ambiguous column; qualify it with a table alias";
    return *found;
}
consteval std::size_t join_column_expression(select_statement& s,column_ref ref) {
    if(ref.expression!=max_scalar_nodes)return ref.expression;
    return append_scalar(s,{.value={.kind=operand_kind::column,.column=ref}});
}
consteval column_ref convert_join_column(select_statement& s,join_column const& column,std::meta::info common) {
    if(column.type==common)return column.reference;
    for(auto target:{data_type::smallint,data_type::integer,data_type::bigint,data_type::text,data_type::character,data_type::varchar})
        if(std::meta::dealias(reflected_type(target))==common)
            return {.expression=append_scalar(s,{.kind=scalar_kind::coercion,.cast_type=target,.first=join_column_expression(s,column.reference)})};
    throw "ctdb SQL: unsupported merged join column conversion";
}
consteval join_column merge_join_column(select_statement& s,join_node& node,join_column const& left,join_column const& right) {
    auto const common=common_scalar_type(left.type,right.type);
    if(s.condition_count==max_predicates)throw "ctdb SQL: too many join predicates";
    auto const condition=s.condition_count++;
    auto const rhs=right.reference.expression==max_scalar_nodes
        ?operand{.kind=operand_kind::column,.column=right.reference}
        :operand{.kind=operand_kind::expression,.begin=right.reference.expression};
    s.conditions[condition]={.left=left.reference,.right=rhs};
    auto const root=append_boolean(s,{boolean_kind::comparison,condition});
    node.predicate=node.predicate==max_boolean_nodes?root:append_boolean(s,{boolean_kind::conjunction,node.predicate,root});
    s.join_root=s.join_root==max_boolean_nodes?root:append_boolean(s,{boolean_kind::conjunction,s.join_root,root});
    column_ref merged;
    if(node.kind==join_kind::full) {
        auto const a=join_column_expression(s,convert_join_column(s,left,common));
        auto const b=join_column_expression(s,convert_join_column(s,right,common));
        merged.expression=append_scalar(s,{.kind=scalar_kind::coalesce,.first=a,.second=b});
    } else if(node.kind==join_kind::right || (node.kind==join_kind::inner && left.type!=common && right.type==common))
        merged=convert_join_column(s,right,common);
    else merged=convert_join_column(s,left,common);
    return {left.label,merged,common};
}
struct join_binding {
    using column_list=std::vector<join_column>;
    struct exposed_source {name alias;std::size_t node;};
    using namespace_list=std::vector<exposed_source>;
    std::array<column_list,2*max_relations-1> columns,inputs;
    std::array<namespace_list,2*max_relations-1> namespaces,input_namespaces;
    consteval column_list const* visible(column_ref const& ref,select_statement const& s) const {
        auto scope=s.join_tree;
        bool const on_scope=ref.join_scope;
        if(on_scope) {
            for(std::size_t i=0;i<s.join_count;++i)
                if(s.joins[i].first==ref.scope_begin && s.joins[i].last==ref.scope_end){scope=i;break;}
        }
        if(!ref.qualifier.size)return on_scope?&inputs[scope]:&columns[scope];
        auto const& names=on_scope?input_namespaces[scope]:namespaces[scope];
        auto const found=std::ranges::find(names,ref.qualifier,&exposed_source::alias);
        return found==names.end()?nullptr:&columns[found->node];
    }
};
template<class Catalog> consteval join_binding bind_join_tree_columns(plan& p) {
    auto& s=p.syntax;
    join_binding binding;
    auto& [columns,inputs,namespaces,input_namespaces]=binding;
    for(std::size_t i=0;i<s.join_count;++i) {
        auto& node=s.joins[i];auto& output=columns[i];auto& visible=namespaces[i];
        if(node.leaf()) {
            for(auto const [ordinal,field]:reflected_members<Catalog>(p,node.first)|std::views::enumerate) {
                auto const label=make_name(column_name_of(field));
                column_ref ref{s.relations[node.first].alias,label};
                ref.member_ordinal=static_cast<std::size_t>(ordinal);
                ref.scope_begin=node.first;ref.scope_end=node.last;
                output.push_back({label,ref,scalar_type(column_type<Catalog>(p,resolve<Catalog>(p,ref)))});
            }
            visible.push_back({s.relations[node.first].alias,i});
        } else {
            auto const& left=columns[node.left];auto const& right=columns[node.right];
            std::vector<name> keys;
            if(node.natural) {
                for(auto const& column:left)if(std::ranges::contains(right,column.label,&join_column::label))keys.push_back(column.label);
            } else std::ranges::copy(std::span(s.using_columns).subspan(node.using_begin,node.using_count),std::back_inserter(keys));
            for(auto const& key:keys)output.push_back(merge_join_column(s,node,join_column_named(left,key),join_column_named(right,key)));
            for(auto const& side:{std::cref(left),std::cref(right)})
                std::ranges::copy_if(side.get(),std::back_inserter(output),[&](auto const& column){return !std::ranges::contains(keys,column.label);});
            for(auto child:{node.left,node.right})for(auto source:namespaces[child]) {
                if(std::ranges::contains(visible,source.alias,&join_binding::exposed_source::alias))throw "ctdb SQL: duplicate relation alias";
                visible.push_back(source);
            }
            if(node.predicate==max_boolean_nodes)node.predicate=append_boolean(s,{boolean_kind::constant,1});
        }
        // ON binds against child outputs before this node's own alias is applied.
        inputs[i]=output;input_namespaces[i]=visible;
        std::vector<std::size_t> aliases;
        for(auto alias=node.alias;alias!=s.source_aliases.size();alias=s.source_aliases[alias].previous)aliases.push_back(alias);
        for(auto index:aliases|std::views::reverse) {
            auto const& alias=s.source_aliases[index];
            if(alias.count>output.size())throw "ctdb SQL: more source column aliases than output columns";
            for(std::size_t c=0;c<alias.count;++c)output[c].label=s.source_column_names[alias.begin+c];
            visible={{alias.identifier,i}};
        }
    }
    return binding;
}
template<class Catalog> consteval void lower_join_columns(plan& p) {
    auto& s=p.syntax;
    if(!s.join_count)return;
    // Ordinary sources need no column rewriting. Keep their syntax intact and
    // avoid building descriptors when neither merging nor renaming is needed.
    if(!s.natural_join && !s.using_count && !s.source_alias_count) {
        for(std::size_t i=0;i<s.relation_count;++i)
            for(std::size_t j=0;j<i;++j)
                if(s.relations[i].alias==s.relations[j].alias)throw "ctdb SQL: duplicate relation alias";
        return;
    }
    auto const original_scalars=s.scalar_count,original_conditions=s.condition_count;
    auto const binding=bind_join_tree_columns<Catalog>(p);
    if(s.join_root==max_boolean_nodes)s.join_root=append_boolean(s,{boolean_kind::constant,1});
    auto visible_columns=[&](column_ref const& ref){return binding.visible(ref,s);};
    auto find=[&](column_ref const& ref)->std::optional<column_ref> {
        if(ref.expression!=max_scalar_nodes || !ref.identifier.size)return {};
        auto const* visible=visible_columns(ref);
        column_ref missing=ref;missing.unavailable=true;
        if(!visible)return missing;
        auto const found=std::ranges::find(*visible,ref.identifier,&join_column::label);
        if(found==visible->end())return missing;
        if(std::ranges::count(*visible,ref.identifier,&join_column::label)!=1) {
            missing.ambiguous=true;return missing;
        }
        return found->reference;
    };
    auto rewrite=[&](column_ref& ref) {
        if(auto const replacement=find(ref)) {
            ref.qualifier=replacement->qualifier;ref.identifier=replacement->identifier;ref.expression=replacement->expression;
            ref.scope_begin=replacement->scope_begin;ref.scope_end=replacement->scope_end;ref.member_ordinal=replacement->member_ordinal;
            ref.join_scope=replacement->join_scope;ref.unavailable=replacement->unavailable;ref.ambiguous=replacement->ambiguous;
        }
    };
    auto rewrite_operand=[&](operand& value) {
        if(value.kind!=operand_kind::column)return;
        if(auto const ref=find(value.column)) {
            if(ref->expression!=max_scalar_nodes)value={.kind=operand_kind::expression,.begin=ref->expression};
            else value.column=*ref;
        }
    };
    for(std::size_t i=0;i<original_scalars;++i) {
        auto& node=s.scalars[i];
        if(node.kind==scalar_kind::leaf && node.value.kind==operand_kind::column) {
            if(auto const ref=find(node.value.column)) {
                if(ref->expression!=max_scalar_nodes)node=s.scalars[ref->expression];
                else node.value.column=*ref;
            }
        } else if(node.kind==scalar_kind::reduction)rewrite(node.value.column);
    }
    for(auto& condition:std::span(s.conditions).first(original_conditions)) {
        rewrite(condition.left);rewrite_operand(condition.right);rewrite_operand(condition.escape);
    }
    for(auto& group:std::span(s.grouping_columns).first(s.grouping_count))rewrite(group.column);
    auto rewrite_sorting=[&](ordering& order) {
        bool const output_alias=!order.c_collation && !order.column.qualifier.size && order.column.expression==max_scalar_nodes &&
            std::ranges::any_of(std::span(s.selections).first(s.selection_count),[&](auto const& item) {
                return item.alias.size && item.alias==order.column.identifier;
            });
        if(!output_alias)rewrite(order.column);
    };
    for(auto& order:std::span(s.ordering_columns).first(s.ordering_count))rewrite_sorting(order);
    for(auto& key:std::span(s.distinct_columns).first(s.distinct_count))rewrite_sorting(key);
    auto const selections=s.selections;
    auto const count=s.selection_count;s.selection_count=0;
    auto append=[&](selection item) {
        if(s.selection_count==max_columns)throw "ctdb SQL: expanded projection exceeds 64 columns";
        s.selections[s.selection_count++]=item;
    };
    for(auto item:std::span(selections).first(count)) {
        if(item.star) {
            auto const* visible=visible_columns(item.column);
            if(!visible)throw "ctdb SQL: unknown star qualifier";
            for(auto const& column:*visible)
                append({.expression=column.reference.expression,.column=column.reference,.alias=column.label});
        } else {
            auto const name=item.column.identifier;
            if(!item.star)rewrite(item.column);
            if(!item.alias.size && item.function==aggregate::none && name.size)item.alias=name;
            if(item.function==aggregate::none && item.column.expression!=max_scalar_nodes) {
                item.expression=item.column.expression;
                if(!item.alias.size)item.alias=name;
            }
            append(item);
        }
    }
}
template<class Catalog> consteval void bind_sources(plan& result) {
    for (std::size_t r = 0; r < result.syntax.relation_count; ++r) {
        auto const found=std::ranges::find(Catalog::names,result.syntax.relations[r].table.view());
        if(found==Catalog::names.end())throw "ctdb SQL: unknown table";
        result.tables[r]=static_cast<std::size_t>(found-Catalog::names.begin());
    }
    lower_join_columns<Catalog>(result);
    seed_parameters<Catalog>(result);
}
template<class Catalog> consteval void bind_projection(plan& result,std::string_view sql) {
    if(result.syntax.values_alias.size)for(auto const index:std::span(result.syntax.values_expressions).first(result.syntax.values_columns))
        bind_scalar<Catalog>(result,index,infer_scalar_type<Catalog>(result,index),sql);
    for (std::size_t i = 0; i < result.syntax.selection_count; ++i) {
        auto const& selection = result.syntax.selections[i];
        if(selection.expression!=max_scalar_nodes) {
            auto type=infer_scalar_type<Catalog>(result,selection.expression);
            if(type==std::meta::info{})type=std::meta::dealias(^^std::string_view);
            bind_scalar<Catalog>(result,selection.expression,type,sql);
            add_output(result,{},selection.alias);
            result.outputs[result.output_count-1].expression=selection.expression;
        } else if (selection.function != aggregate::none) {
            auto output=bind_reduction<Catalog>(result,selection.column,sql);
            add_output(result,output.source,selection.alias,selection.function,selection.aggregate_star,selection.filter_root);
            result.outputs[result.output_count-1].argument=output.argument;
            result.outputs[result.output_count-1].aggregate_distinct=output.aggregate_distinct;
        } else if (selection.star) {
            bool expanded = false;
            for (std::size_t r = 0; r < result.syntax.relation_count; ++r) {
                if (selection.column.qualifier.size && selection.column.qualifier != result.syntax.relations[r].alias) continue;
                auto fields = reflected_members<Catalog>(result, r);
                for (std::size_t m = 0; m < fields.size(); ++m)
                    add_output(result, {r, m}, make_name(column_name_of(fields[m])));
                expanded = true;
            }
            if (!expanded) throw "ctdb SQL: unknown star qualifier";
        } else {
            auto column = resolve<Catalog>(result, selection.column);
            add_output(result, column, selection.alias.size ? selection.alias : selection.column.identifier);
        }
    }
}
template<class Catalog> consteval void bind_grouping(plan& result,std::string_view sql) {
    result.visible_count=result.output_count;
    for(auto const& out:std::span(result.outputs.data(),result.output_count))
        if(out.expression!=max_scalar_nodes)result.aggregates|=expression_aggregate(result.syntax,out.expression);
    // HAVING and an empty grouping set form a group even for empty input.
    result.aggregates |= result.syntax.empty_grouping || result.syntax.expanded_grouping || result.syntax.having_root != max_boolean_nodes;
    std::array<std::size_t,max_columns> mapped_keys{};std::size_t syntax_key{};
    for (auto const& group : std::span(result.syntax.grouping_columns.data(), result.syntax.grouping_count)) {
        std::size_t output = result.output_count;
        if (group.ordinal) output = group.ordinal - 1;
        else if(group.column.expression!=max_scalar_nodes) {
            for(std::size_t i=0;i<result.output_count;++i)
                if(result.outputs[i].expression!=max_scalar_nodes && same_scalar<Catalog>(result,group.column.expression,result.outputs[i].expression,sql)) {output=i;break;}
        } else {
            // PostgreSQL GROUP BY prefers an input column to an output alias.
            if (auto source = try_resolve<Catalog>(result, group.column)) {
                for (std::size_t i = 0; i < result.output_count; ++i)
                    if (result.outputs[i].function == aggregate::none && result.outputs[i].expression==max_scalar_nodes && result.outputs[i].source == *source) {
                        output = i; break;
                    }
                if(output==result.output_count)output=hidden_output<Catalog>(result,group.column,sql);
            } else if (!group.column.qualifier.size) {
                output=named_output<Catalog>(result,group.column.identifier,sql);
            }
        }
        if(group.column.expression!=max_scalar_nodes && output==result.output_count)output=hidden_output<Catalog>(result,group.column,sql);
        if (output >= result.output_count || (group.ordinal && group.ordinal>result.visible_count)) throw "ctdb SQL: invalid GROUP BY column or ordinal";
        if (result.outputs[output].function != aggregate::none)
            throw "ctdb SQL: GROUP BY cannot contain aggregates";
        auto const existing=std::ranges::find(std::span(result.grouping).first(result.grouping_count),output);
        auto const slot=static_cast<std::size_t>(existing-std::span(result.grouping).first(result.grouping_count).begin());
        if(slot==result.grouping_count)result.grouping[result.grouping_count++]=output;
        mapped_keys[syntax_key++]=slot;
    }
    if(result.syntax.expanded_grouping) {
        for(auto mask:result.syntax.groups.rows()) {
            std::uint64_t bound{};
            for(std::size_t i=0;i<syntax_key;++i)if(mask&(std::uint64_t{1}<<i))bound|=std::uint64_t{1}<<mapped_keys[i];
            result.groups.append(bound);
        }
        if(result.syntax.distinct_grouping)result.groups.distinct();
    }
    if (!result.aggregates && !result.grouping_count && result.syntax.distinct && !result.syntax.distinct_count)
        for (std::size_t i=0;i<result.output_count;++i)result.grouping[result.grouping_count++]=i;
    for (auto key : std::span(result.grouping.data(), result.grouping_count)) {
        auto const type = output_scalar_type<Catalog>(result, result.outputs[key]);
        if (!orderable_scalar_type(type))
            throw "ctdb SQL: GROUP BY/DISTINCT keys require integer, boolean or text columns";
    }
}
template<class Catalog> consteval void bind_condition_left(plan& result,bound_condition& condition,std::string_view sql) {
    if(condition.syntax.left.expression!=max_scalar_nodes) {
        auto const index=condition.syntax.left.expression;
        auto type=contextual_scalar_type<Catalog>(result,index);
        if(type==std::meta::info{}) {
            auto const rhs=condition.syntax.right;
            if(condition.syntax.op==comparison::is_true || condition.syntax.op==comparison::is_false || condition.syntax.op==comparison::is_unknown)type=^^bool;
            else if(unary_comparison(condition.syntax.op))type=std::meta::dealias(^^std::string_view);
            else if(rhs.kind==operand_kind::column)type=scalar_type(column_type<Catalog>(result,resolve<Catalog>(result,rhs.column)));
            else if(rhs.kind==operand_kind::expression)type=contextual_scalar_type<Catalog>(result,rhs.begin);
            else if(rhs.kind==operand_kind::integer)type=integer_literal_type(rhs.integer);
            else if(rhs.kind==operand_kind::boolean)type=^^bool;
            else type=std::meta::dealias(^^std::string_view);
            if(type==std::meta::info{})type=std::meta::dealias(^^std::string_view);
        }
        bind_scalar<Catalog>(result,index,type,sql);
    } else if (condition.syntax.having) {
        condition.left_output = having_output<Catalog>(result, condition.syntax.left, sql);
        result.hidden_count |= condition.left_output == max_columns;
    } else condition.left = resolve<Catalog>(result, condition.syntax.left);
}
template<class Catalog> consteval void bind_condition_pattern(plan& result,bound_condition& condition,std::string_view sql) {
    auto const& rhs=condition.syntax.right;
    if (rhs.kind != operand_kind::string && rhs.kind != operand_kind::parameter && rhs.kind != operand_kind::null_value && rhs.kind != operand_kind::expression && rhs.kind != operand_kind::column)
        throw "ctdb SQL: LIKE pattern must be a string literal or parameter";
    if(dynamic_escape(condition.syntax)) {
        auto const index=condition.syntax.escape.begin;
        auto escape_type=infer_scalar_type<Catalog>(result,index);
        if(escape_type==std::meta::info{})escape_type=^^std::string_view;
        if(!text_type(escape_type))throw "ctdb SQL: ESCAPE requires text";
        bind_scalar<Catalog>(result,index,escape_type,sql);
        result.checked_expressions|=!condition.syntax.pagination;
    } else if (condition.syntax.has_escape) {
        auto const& escape = condition.syntax.escape;
        auto parsed = ctdb::detail::parse_like_escape(decode_string(sql, escape.begin, escape.size));
        if (!parsed) throw "ctdb SQL: ESCAPE must be empty or one UTF8 character";
        condition.escape = *parsed;
    }
    if (rhs.kind == operand_kind::string && !dynamic_escape(condition.syntax)) {
        auto const pattern=decode_string(sql,rhs.begin,rhs.size);
        if(condition.syntax.op==comparison::regular) {
            (void)ctdb::detail::compile_regular_literal(pattern);
        } else if(condition.syntax.op==comparison::similar) {
            if(!ctdb::detail::validate_similar(pattern,condition.escape))throw "ctdb SQL: invalid or excessive SIMILAR TO pattern";
        } else if(!ctdb::detail::validate_pattern(pattern,condition.escape))throw "ctdb SQL: invalid LIKE pattern";
    }
    auto const source = condition.syntax.having ? result.outputs[condition.left_output].source : condition.left;
    if(condition.syntax.scalar_condition || condition.syntax.left.expression!=max_scalar_nodes || rhs.kind==operand_kind::expression || rhs.kind==operand_kind::column)result.checked_expressions|=!condition.syntax.pagination;
    if (!condition.syntax.scalar_condition && condition.syntax.left.expression==max_scalar_nodes && !std::ranges::contains(std::span(result.text_columns.data(), result.text_column_count), source))
        result.text_columns[result.text_column_count++] = source;
}
template<class Catalog> consteval void bind_condition_right(plan& result,bound_condition& condition,std::meta::info type,std::string_view sql) {
    auto const& rhs=condition.syntax.right;
    switch (rhs.kind) {
    case operand_kind::null_value: break;
    case operand_kind::expression: {
        auto other=contextual_scalar_type<Catalog>(result,rhs.begin);
        if(other==std::meta::info{})other=type;
        auto const node=result.syntax.scalars[rhs.begin];
        if(node.kind==scalar_kind::leaf && node.value.kind==operand_kind::decimal &&
            (type==^^ctdb::floating_value || type==^^ctdb::real_value))other=^^ctdb::floating_value;
        (void)common_scalar_type(type,other);
        bind_scalar<Catalog>(result,rhs.begin,other,sql);break;
    }
    case operand_kind::decimal:
        if(!fractional_type(type))throw "ctdb SQL: decimal predicate requires a numeric column";
        result.checked_expressions|=!condition.syntax.pagination;
        break;
    case operand_kind::default_value: throw "ctdb SQL: DEFAULT is not a predicate operand";
    case operand_kind::column:
        if (condition.syntax.having) {
            condition.right_output = having_output<Catalog>(result, rhs.column, sql);
            result.hidden_count |= condition.right_output == max_columns;
            if (result_reference_type<Catalog>(result, condition.right_output) != type)
                throw "ctdb SQL: comparison column types must match exactly";
        } else {
            condition.right = resolve<Catalog>(result, rhs.column);
            (void)common_scalar_type(type,scalar_type(column_type<Catalog>(result,condition.right)));
        }
        break;
    case operand_kind::parameter:
        if(condition.syntax.left.expression!=max_scalar_nodes) {
            auto const index=append_scalar(result.syntax,{.value=rhs,.pagination=condition.syntax.pagination});
            bind_scalar<Catalog>(result,index,type,sql);break;
        }
        if (result.parameter_used[rhs.parameter] && scalar_type(parameter_type<Catalog>(result, rhs.parameter)) != type)
            throw "ctdb SQL: parameter has conflicting inferred types";
        result.parameter_used[rhs.parameter] = true;
        result.parameter_sources[rhs.parameter] = condition.left;
        result.result_parameters[rhs.parameter] = condition.syntax.having;
        result.parameter_outputs[rhs.parameter] = condition.left_output;
        if (rhs.parameter + 1 > result.parameter_count) result.parameter_count = rhs.parameter + 1;
        break;
    case operand_kind::integer:
        // A comparison does not assign its literal to the column. Preserve
        // the literal's own width, just as for a literal on the left.
        if(type==std::meta::dealias(^^typename std::int16_t) || type==std::meta::dealias(^^typename std::int32_t) ||
           type==std::meta::dealias(^^typename std::int64_t) || numeric_type(type))
            (void)common_scalar_type(type,integer_literal_type(rhs.integer));
        else if(fractional_type(type))result.checked_expressions|=!condition.syntax.pagination;
        else validate_integer(type,rhs.integer);
        break;
    case operand_kind::boolean:
        if (!bool_type(type)) throw "ctdb SQL: boolean literal requires a boolean column";
        break;
    case operand_kind::bits:
        if(!ctdb::detail::bit_type(type))throw "ctdb SQL: BIT comparison requires BIT or VARBIT";
        result.checked_expressions|=!condition.syntax.pagination;break;
    case operand_kind::string:
        if (!ctdb::detail::bit_type(type) && !ctdb::detail::fixed_scalar_type(type) && !text_type(type) && (type!=^^ctdb::time_value) && (type!=^^ctdb::date_value) && (type!=^^ctdb::timestamp_value) && !fractional_type(type)) throw "ctdb SQL: string literal requires a text, temporal or numeric column";
        if(((type==^^ctdb::name_view) && !ctdb::detail::valid_utf8(decode_string(sql,rhs.begin,rhs.size))) || ctdb::detail::bit_type(type) || fractional_type(type) || (ctdb::detail::fixed_scalar_type(type) &&
            !ctdb::detail::valid_fixed_scalar_input(type,decode_string(sql,rhs.begin,rhs.size))))
            result.checked_expressions|=!condition.syntax.pagination;
        break;
    }
}
template<class Catalog> consteval void bind_conditions(plan& result,std::string_view sql) {
    for (std::size_t i = 0; i < result.syntax.condition_count; ++i) {
        auto& condition = result.conditions[i]; condition.syntax = result.syntax.conditions[i];
        bind_condition_left<Catalog>(result,condition,sql);
        auto const type = condition_type<Catalog>(result, condition);
        auto const op = condition.syntax.op;
        if (condition.syntax.c_collation && !text_type(type)) throw "ctdb SQL: COLLATE requires text";
        if (op == comparison::is_null) continue;
        if (op == comparison::is_true || op == comparison::is_false || op == comparison::is_unknown) {
            if (!bool_type(type)) throw "ctdb SQL: IS TRUE/FALSE/UNKNOWN requires a boolean expression";
            continue;
        }
        supported_comparison(type, op, condition.syntax.c_collation);
        if(pattern_comparison(op))bind_condition_pattern<Catalog>(result,condition,sql);
        bind_condition_right<Catalog>(result,condition,pattern_comparison(op) && type==^^ctdb::name_view?std::meta::dealias(^^std::string_view):type,sql);
    }
    for(auto const node:std::span(result.syntax.boolean_nodes.data(),result.syntax.boolean_count)) {
        if(node.kind!=boolean_kind::scalar)continue;
        auto type=infer_scalar_type<Catalog>(result,node.left);
        if(type!=std::meta::info{} && !bool_type(type))throw "ctdb SQL: boolean expression requires BOOLEAN";
        bind_scalar<Catalog>(result,node.left,^^bool,sql);
    }
}
template<class Catalog> consteval void bind_pagination(plan& result,std::string_view sql) {
    for (auto count : {result.syntax.limit, result.syntax.offset}) {
        if(count.expression!=max_scalar_nodes) {
            auto type=infer_scalar_type<Catalog>(result,count.expression);
            if(type==std::meta::info{} || !std::meta::is_integral_type(type) || bool_type(type))
                throw "ctdb SQL: pagination requires an integer expression";
            bind_scalar<Catalog>(result,count.expression,type,sql);
        }
        if (!count.parameter) continue;
        auto index = count.parameter_index;
        if (result.parameter_used[index] && scalar_type(parameter_type<Catalog>(result, index)) != std::meta::dealias(^^typename std::int64_t))
            throw "ctdb SQL: pagination parameter must have BIGINT type";
        result.parameter_used[index] = result.count_parameters[index] = true;
        if (index + 1 > result.parameter_count) result.parameter_count = index + 1;
    }
}
template<class Catalog> consteval void bind_ordering(plan& result,std::string_view sql,[[maybe_unused]] bool default_c_order) {
    for (std::size_t i = 0; i < result.syntax.ordering_count; ++i) {
        auto order = result.syntax.ordering_columns[i];
        auto const found=sorting_output<Catalog>(result,order,sql,!result.syntax.distinct || result.syntax.distinct_count);
        auto output = result.outputs[found];
        auto type = output_scalar_type<Catalog>(result,output);
        if (order.c_collation && !text_type(type)) throw "ctdb SQL: COLLATE requires text";
        if (!orderable_scalar_type(type))
            throw "ctdb SQL: ORDER BY supports integer/boolean results; text needs a collation";
        result.ordering[i] = {found, order.descending, order.nulls_first};
    }
    for(auto const& key:std::span(result.syntax.distinct_columns.data(),result.syntax.distinct_count)) {
        auto const output=sorting_output<Catalog>(result,key,sql,true);
        auto const type=output_scalar_type<Catalog>(result,result.outputs[output]);
        if(key.c_collation && !text_type(type))throw "ctdb SQL: COLLATE requires text";
        if(!orderable_scalar_type(type))throw "ctdb SQL: unsupported DISTINCT ON key type";
        bool duplicate=false;
        for(std::size_t i=0;i<result.distinct_count;++i)
            duplicate|=result.distinct_keys[i]==output && result.distinct_collations[i]==key.c_collation;
        if(!duplicate) {
            result.distinct_keys[result.distinct_count]=output;
            result.distinct_collations[result.distinct_count++]=key.c_collation;
        }
        auto const& out=result.outputs[output];
        result.aggregates|=out.function!=aggregate::none;
        if(out.expression!=max_scalar_nodes)result.aggregates|=expression_aggregate(result.syntax,out.expression);
    }
    if(result.distinct_count) {
        std::array<bool,max_ordering> matched{};
        std::size_t count{};
        for(std::size_t i=0;i<result.syntax.ordering_count;++i) {
            auto const order=result.ordering[i];
            std::size_t index{};
            while(index<result.distinct_count && (result.distinct_keys[index]!=order.output ||
                  result.distinct_collations[index]!=result.syntax.ordering_columns[i].c_collation))++index;
            if(index==result.distinct_count) {
                if(count!=result.distinct_count)throw "ctdb SQL: DISTINCT ON keys must match initial ORDER BY expressions";
            } else {
                if(!matched[index]) {matched[index]=true;++count;}
            }
        }
    }
}
template<class Catalog> consteval void validate_aggregate_scope(plan& result,std::string_view sql) {
    if(boolean_aggregate(result.syntax,result.syntax.join_root))throw "ctdb SQL: aggregates are not allowed in JOIN ON";
    if(boolean_aggregate(result.syntax,result.syntax.where_root))throw "ctdb SQL: aggregates are not allowed in WHERE";
    for(std::size_t i=0;i<result.syntax.scalar_count;++i) {
        result.scalars[i].aggregate_value=expression_aggregate(result.syntax,i);
        auto const node=result.syntax.scalars[i];
        if(node.kind==scalar_kind::reduction) {
            auto const ref=node.value.column;
            if((ref.expression!=max_scalar_nodes && expression_aggregate(result.syntax,ref.expression)) || boolean_aggregate(result.syntax,ref.filter_root))
                throw "ctdb SQL: aggregate calls cannot be nested";
        }
    }
    for(auto const& output:std::span(result.outputs.data(),result.output_count))
        if(boolean_aggregate(result.syntax,output.filter_root))throw "ctdb SQL: aggregate calls cannot be nested";
    if(result.aggregates || result.grouping_count) {
        for(auto key:std::span(result.grouping.data(),result.grouping_count))
            if(result.outputs[key].expression!=max_scalar_nodes && result.scalars[result.outputs[key].expression].aggregate_value)
                throw "ctdb SQL: GROUP BY cannot contain aggregates";
        for(auto const& output:std::span(result.outputs.data(),result.output_count)) {
            if(output.function!=aggregate::none)continue;
            if(output.expression!=max_scalar_nodes)grouped_expression<Catalog>(result,output.expression,sql);
            else {
                bool found=false;
                for(auto key:std::span(result.grouping.data(),result.grouping_count))found|=result.outputs[key].expression==max_scalar_nodes && result.outputs[key].source==output.source;
                if(!found)throw "ctdb SQL: selected nonaggregate column must occur in GROUP BY";
            }
        }
        grouped_boolean<Catalog>(result,result.syntax.having_root,sql);
    }
}
template<class Catalog> consteval std::size_t grouping_key(plan const& p,std::size_t index,std::string_view sql) {
    auto const ref=scalar_reference(p.syntax,index);
    for(std::size_t i=0;i<p.grouping_count;++i) {
        auto const& output=p.outputs[p.grouping[i]];
        if(ref.expression!=max_scalar_nodes && output.expression!=max_scalar_nodes && same_scalar<Catalog>(p,index,output.expression,sql))return i;
        if(ref.expression==max_scalar_nodes && output.expression==max_scalar_nodes && resolve<Catalog>(p,ref)==output.source)return i;
    }
    return max_columns;
}
// A target entry explicitly used as a grouping key owns that slot, even
// when another target entry has the same expression. Unselected aliases and
// expression operands use the first semantically matching grouping key in
// projection order. GROUPING arguments instead follow grouping-clause order.
template<class Catalog> consteval std::size_t output_grouping_key(plan const& p,std::size_t index,std::string_view sql) {
    for(std::size_t i=0;i<p.grouping_count;++i)if(p.grouping[i]==index)return i;
    auto const& output=p.outputs[index];
    if(output.function!=aggregate::none)return max_columns;
    for(std::size_t field=0;field<p.output_count;++field) {
        auto const slot=std::ranges::find(std::span(p.grouping).first(p.grouping_count),field);
        if(slot==std::span(p.grouping).first(p.grouping_count).end())continue;
        auto const& key=p.outputs[field];
        bool const matches=output.expression==max_scalar_nodes && key.expression==max_scalar_nodes?output.source==key.source:
            output.expression!=max_scalar_nodes && key.expression!=max_scalar_nodes && same_scalar<Catalog>(p,output.expression,key.expression,sql);
        if(matches)return static_cast<std::size_t>(slot-std::span(p.grouping).first(p.grouping_count).begin());
    }
    return max_columns;
}
template<class Catalog> consteval bool nullable_grouping_expression(plan const& p,std::size_t index,std::string_view sql) {
    if(index==max_scalar_nodes)return false;
    auto const node=p.syntax.scalars[index];
    if(node.kind==scalar_kind::reduction || node.kind==scalar_kind::grouping || node.kind==scalar_kind::grouping_argument)return false;
    auto const ref=scalar_reference(p.syntax,index);
    for(auto const& output:std::span(p.outputs).first(p.output_count))if(output.is_grouping_key) {
        bool const matches=ref.expression==max_scalar_nodes && output.expression==max_scalar_nodes?resolve<Catalog>(p,ref)==output.source:
            ref.expression!=max_scalar_nodes && output.expression!=max_scalar_nodes && same_scalar<Catalog>(p,index,output.expression,sql);
        if(matches)return output.grouping_nullable;
    }
    return !scalar_children_match(node,[&](auto child){return !nullable_grouping_expression<Catalog>(p,child,sql);},[](auto){return true;});
}
template<class Catalog> consteval void bind_grouping_sets(plan& p,std::string_view sql) {
    for(std::size_t i=0;i<p.syntax.scalar_count;++i)if(p.syntax.scalars[i].kind==scalar_kind::grouping) {
        if(!p.grouping_count)throw "ctdb SQL: GROUPING arguments must be grouping expressions";
        for(auto chain=p.syntax.scalars[i].first;chain!=max_scalar_nodes;chain=p.syntax.scalars[chain].second) {
            auto const key=grouping_key<Catalog>(p,p.syntax.scalars[chain].first,sql);
            if(key==max_columns)throw "ctdb SQL: GROUPING arguments must be grouping expressions";
            p.scalars[chain].source.member=key;
        }
    }
    if(!p.syntax.expanded_grouping)return;
    for(std::size_t i=0;i<p.output_count;++i) {
        auto const key=output_grouping_key<Catalog>(p,i,sql);
        if(key!=max_columns) {
            auto& output=p.outputs[i];output.is_grouping_key=true;
            if(output.expression!=max_scalar_nodes)output.grouping_input_nullable=p.scalars[output.expression].nullable;
            output.grouping_nullable=std::ranges::any_of(p.groups.rows(),[&](auto mask){return !(mask&(std::uint64_t{1}<<key));});
        }
    }
    for(std::size_t i=0;i<p.syntax.scalar_count;++i)if(p.scalars[i].type!=std::meta::info{})
        p.scalars[i].nullable|=nullable_grouping_expression<Catalog>(p,i,sql);
}
template<class Catalog> consteval void finish_bindings(plan& result) {
    for (std::size_t i = 0; i < result.parameter_count; ++i)
        if (!result.parameter_used[i]) throw "ctdb SQL: parameter numbering must be dense from $1";
    std::array<name,max_columns> labels{};
    for(std::size_t i=0;i<result.output_count;++i)labels[i]=result.outputs[i].sql_identifier;
    auto const members=cpp_names(std::span(labels).first(result.output_count));
    for(std::size_t i=0;i<result.output_count;++i)result.outputs[i].identifier=members[i];
}
// Phase ordering is intentional: projection/grouping establish output identity,
// predicates bind parameter types, and ordering may introduce hidden reductions.
template<class Catalog> consteval plan compile(std::string_view sql,bool default_c_order=false) {
    plan result;result.syntax=parse_select(sql);
    bind_sources<Catalog>(result);
    bind_projection<Catalog>(result,sql);
    bind_grouping<Catalog>(result,sql);
    bind_conditions<Catalog>(result,sql);
    bind_pagination<Catalog>(result,sql);
    bind_ordering<Catalog>(result,sql,default_c_order);
    validate_aggregate_scope<Catalog>(result,sql);
    bind_grouping_sets<Catalog>(result,sql);
    finish_bindings<Catalog>(result);
    return result;
}
constexpr name parameter_name(std::size_t index) {return indexed_name("p",index);}

template<class Value>constexpr bool checked_sum(std::optional<Value>& accumulator,std::type_identity_t<Value> const& value) {
    if(!accumulator) {accumulator=value;return true;}
    return ctdb::detail::add_numeric(*accumulator,value,*accumulator);
}

template<comparison Op, class L, class R> constexpr bool compare(L const& left, R const& right) {
    // PostgreSQL compares NUMERIC with floating types in FLOAT8. Keep the
    // REAL/integer operator's own conversion rules for integral operands.
    constexpr auto floating=[]<class T>{return std::same_as<T,ctdb::floating_value> || std::same_as<T,ctdb::real_value>;};
    constexpr auto numeric=[]<class T>{return std::same_as<T,ctdb::decimal_value> || std::same_as<T,ctdb::numeric_integer>;};
    if constexpr(!std::same_as<L,R> && ((floating.template operator()<L>() && (floating.template operator()<R>() || numeric.template operator()<R>())) ||
        (floating.template operator()<R>() && numeric.template operator()<L>()))) {
        // Accepted bounded exact values cannot overflow or underflow FLOAT8.
        static_assert(ctdb::decimal_value::precision<std::numeric_limits<double>::max_exponent10);
        static_assert(ctdb::decimal_value::precision<static_cast<std::size_t>(-std::numeric_limits<double>::min_exponent10));
        return compare<Op>(*ctdb::detail::fractional_cast<ctdb::floating_value>(left),*ctdb::detail::fractional_cast<ctdb::floating_value>(right));
    } else if constexpr (Op == comparison::equal) return left == right;
    else if constexpr (Op == comparison::not_equal) return left != right;
    else if constexpr (Op == comparison::less) return left < right;
    else if constexpr (Op == comparison::less_equal) return left <= right;
    else if constexpr (Op == comparison::greater) return left > right;
    else if constexpr (Op == comparison::greater_equal) return left >= right;
    else static_assert(false, "ctdb SQL: IS tests require nullable predicate evaluation");
}
enum class truth { no, yes, unknown };
constexpr truth as_truth(bool value) { return value ? truth::yes : truth::no; }
constexpr truth negate(truth value) {
    return value == truth::unknown ? value : as_truth(value == truth::no);
}
} // namespace detail
