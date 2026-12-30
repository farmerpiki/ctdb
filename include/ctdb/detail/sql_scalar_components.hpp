#pragma once
#include <ctdb/detail/sql_scalar_kind.hpp>
#include <ctdb/array_value.hpp>
#include <ctdb/detail/identifier_input.hpp>
#include <ctdb/detail/money_math.hpp>

namespace ctdb::sql::detail {
// A component owns its signature and value semantics. The planner and query
// evaluator only supply child types/values, keeping the component independent
// of both central dispatch implementations.
inline constexpr std::array scalar_components{scalar_kind::parse_ident,
    scalar_kind::array_subscript,scalar_kind::array_conversion,
    scalar_kind::cash_words,scalar_kind::cash_larger,scalar_kind::cash_smaller,
    scalar_kind::make_date,scalar_kind::make_time,scalar_kind::temporal_finite,scalar_kind::width_bucket,scalar_kind::date_trunc};
constexpr bool component_scalar(scalar_kind kind) {return std::ranges::contains(scalar_components,kind);}
struct component_signature {
    std::meta::info result{};
    std::array<std::meta::info,4> operands{};
    bool nullable{},checked{};
    std::size_t text_bytes{};
    std::meta::info evaluation_type{};
};
template<scalar_kind Kind> struct scalar_component {
    static_assert(component_scalar(Kind),"ctdb SQL: unregistered scalar component");
    static constexpr std::string_view name=[] {
        if constexpr(Kind==scalar_kind::parse_ident)return "parse_ident";
        else if constexpr(Kind==scalar_kind::cash_words)return "cash_words";
        else if constexpr(Kind==scalar_kind::cash_larger)return "cashlarger";
        else if constexpr(Kind==scalar_kind::cash_smaller)return "cashsmaller";
        else if constexpr(Kind==scalar_kind::make_date)return "make_date";
        else if constexpr(Kind==scalar_kind::width_bucket)return "width_bucket";
        else if constexpr(Kind==scalar_kind::make_time)return "make_time";
        else if constexpr(Kind==scalar_kind::temporal_finite)return "isfinite";
        else return "";
    }();
    static constexpr unsigned arity=Kind==scalar_kind::cash_words || Kind==scalar_kind::temporal_finite?1:
        Kind==scalar_kind::cash_larger || Kind==scalar_kind::cash_smaller?2:
        Kind==scalar_kind::make_date || Kind==scalar_kind::make_time?3:Kind==scalar_kind::width_bucket?4:0;
    static consteval bool owns_text(std::meta::info result) {
        return Kind==scalar_kind::cash_words ||
            (Kind==scalar_kind::array_subscript && ctdb::detail::borrowed_text_type(result));
    }
    template<class Context> static consteval component_signature describe(Context const& context) {
        auto const& node=context.node;
        auto const first=context.intrinsic(node.first);
        auto const text=std::meta::dealias(^^std::string_view);
        if constexpr(Kind==scalar_kind::make_date) {
            auto const integer=std::meta::dealias(^^typename std::int32_t);
            for(auto child:node.children())if(child!=max_scalar_nodes) {
                auto const source=context.intrinsic(child);
                if(context.string_literal(child) || (source!=std::meta::info{} && source!=integer))
                    throw "ctdb SQL: MAKE_DATE requires INTEGER arguments";
            }
            return {^^ctdb::date_value,{integer,integer,integer},false,true};
        } else if constexpr(Kind==scalar_kind::make_time) {
            auto const integer=std::meta::dealias(^^typename std::int32_t);
            auto const children=node.children();
            for(auto child:std::span(children).first(2)) {
                auto const type=context.intrinsic(child);
                if(context.string_literal(child) || (type!=std::meta::info{} && type!=integer))throw "ctdb SQL: MAKE_TIME requires INTEGER hour and minute";
            }
            auto const second=context.intrinsic(node.third);
            if(second!=std::meta::info{} && (second==^^bool || (!std::meta::is_integral_type(second) && !context.fractional(second) && !context.numeric(second))))throw "ctdb SQL: MAKE_TIME requires numeric seconds";
            return {^^ctdb::time_value,{integer,integer,second==std::meta::info{}?^^ctdb::floating_value:second},false,true};
        } else if constexpr(Kind==scalar_kind::temporal_finite) {
            auto const source=first==std::meta::info{}?^^ctdb::timestamp_value:first;
            if((source!=^^ctdb::date_value) && (source!=^^ctdb::timestamp_value) && (source!=^^ctdb::zoned_timestamp_value))throw "ctdb SQL: ISFINITE requires DATE or TIMESTAMP";
            return {^^bool,{source}};
        } else if constexpr(Kind==scalar_kind::date_trunc) {
            auto const source=first==std::meta::info{}?^^ctdb::timestamp_value:first;
            if((source!=^^ctdb::timestamp_value) && (source!=^^ctdb::date_value) && (source!=^^ctdb::zoned_timestamp_value))throw "ctdb SQL: DATE_TRUNC requires DATE or TIMESTAMP";
            return {source==^^ctdb::date_value?^^ctdb::zoned_timestamp_value:source,{source},false,true};
        } else if constexpr(Kind==scalar_kind::width_bucket) {
            auto const integer=std::meta::dealias(^^typename std::int32_t);
            bool floating=false,exact=false;
            auto const children=node.children();
            for(auto child:std::span(children).first(3)) {
                auto const type=context.intrinsic(child);
                exact|=type==^^ctdb::decimal_value || context.numeric(type);
                floating|=type==^^ctdb::floating_value || type==^^ctdb::real_value;
            }
            auto const numeric=floating || !exact?^^ctdb::floating_value:^^ctdb::decimal_value;
            component_signature signature{integer,{},false,true};
            signature.evaluation_type=numeric;
            for(std::size_t i=0;i<children.size();++i) {
                auto type=context.intrinsic(children[i]);
                if(type==std::meta::info{})type=i==3?integer:numeric;
                if(i==3) {
                    if(type==^^bool || !std::meta::is_integral_type(type) || std::meta::size_of(type)>4)
                        throw "ctdb SQL: WIDTH_BUCKET count requires INTEGER";
                } else if(type==^^bool || (!std::meta::is_integral_type(type) && !context.fractional(type) && !context.numeric(type)))
                    throw "ctdb SQL: WIDTH_BUCKET requires numeric operands";
                signature.operands[i]=type;
            }
            return signature;
        } else if constexpr(Kind==scalar_kind::parse_ident) {
            if(first!=std::meta::info{} && !ctdb::detail::borrowed_text_type(first))throw "ctdb SQL: PARSE_IDENT requires TEXT";
            return {context.array(text),{first==std::meta::info{}?text:first,^^bool},false,true};
        } else if constexpr(Kind==scalar_kind::array_subscript || Kind==scalar_kind::array_conversion) {
            if(!ctdb::detail::array_type(first))throw "ctdb SQL: subscripting/casting requires an ARRAY";
            if constexpr(Kind==scalar_kind::array_subscript) {
                auto const integer=std::meta::dealias(^^typename std::int32_t);
                auto const subscript=context.intrinsic(node.second);
                if(subscript!=std::meta::info{} && subscript!=integer)throw "ctdb SQL: ARRAY subscripts require INTEGER";
                auto const result=ctdb::detail::array_element(first);
                return {result,{first,integer},true,true,owns_text(result)?ctdb::detail::array_text_bytes(first):0};
            } else {
                auto const element=context.reflected(node.cast_type);
                if(!ctdb::detail::borrowed_text_type(element) || !ctdb::detail::borrowed_text_type(ctdb::detail::array_element(first)))
                    throw "ctdb SQL: computed ARRAY casts currently require text elements";
                if(node.cast_width)throw "ctdb SQL: computed ARRAY casts do not support element typmods";
                return {std::meta::substitute(^^ctdb::array_value,{element,std::meta::reflect_constant(ctdb::detail::array_capacity(first)),
                    std::meta::reflect_constant(ctdb::detail::array_text_bytes(first))}),{first,{}},false,true};
            }
        } else if constexpr(Kind==scalar_kind::cash_words || Kind==scalar_kind::cash_larger || Kind==scalar_kind::cash_smaller) {
            for(auto child:{node.first,node.second})if(child!=max_scalar_nodes) {
                auto const type=child==node.first?first:context.intrinsic(child);
                if(type!=std::meta::info{} && type!=^^ctdb::money_value)throw "ctdb SQL: cash functions require MONEY";
            }
            return {Kind==scalar_kind::cash_words?text:^^ctdb::money_value,{^^ctdb::money_value,^^ctdb::money_value},
                false,false,Kind==scalar_kind::cash_words?512u:0u};
        } else static_assert(false,"ctdb SQL: missing component signature");
    }
    // Preserve left-to-right errors while keeping all child values alive through
    // the component call. No tuple materialization or dynamic dispatch is needed.
    template<class Result,auto Node,std::size_t Position=0,class Evaluate,class Apply>
    static std::expected<Result,error> arguments(Evaluate const& child,Apply const& apply) {
        constexpr auto children=Node.children();
        if constexpr(Position==children.size() || children[Position]==max_scalar_nodes)return apply();
        else return child.template operator()<children[Position]>().and_then([&](auto const& value) {
            return arguments<Result,Node,Position+1>(child,[&](auto const&... tail) {
                return apply(value,tail...);
            });
        });
    }
    template<class Result,class Scalar,class Operation,auto Node,class Evaluate>
    static std::expected<Result,error> evaluate(Evaluate const& child) {
        if constexpr(Kind==scalar_kind::make_date || Kind==scalar_kind::make_time || Kind==scalar_kind::temporal_finite || Kind==scalar_kind::width_bucket || Kind==scalar_kind::date_trunc) {
            return arguments<Result,Node>(child,[](auto const&... inputs)->std::expected<Result,error> {
                if(!(ctdb::detail::present(inputs) && ...))return Result{};
                auto apply=[](auto const&... values)->std::expected<Result,error> {
                    if constexpr(Kind==scalar_kind::make_date) {
                        auto const date=ctdb::make_date(values...);
                        if(!date)return std::unexpected(error::datetime_overflow);
                        return Result(*date);
                    } else if constexpr(Kind==scalar_kind::make_time) {
                        auto make=[](auto hour,auto minute,auto const& second)->std::expected<Result,error> {
                            auto const converted=ctdb::detail::fractional_cast<ctdb::floating_value>(second);
                            if(!converted)return std::unexpected(error::numeric_overflow);
                            auto const value=ctdb::make_time(hour,minute,converted->value);
                            if(!value)return std::unexpected(error::datetime_overflow);
                            return Result(*value);
                        };
                        return make(values...);
                    } else if constexpr(Kind==scalar_kind::temporal_finite) {
                        auto finite=[](auto value){if constexpr(std::same_as<decltype(value),ctdb::zoned_timestamp_value>)return value.utc.finite();else return value.finite();};
                        return Result(finite(values...));
                    } else if constexpr(Kind==scalar_kind::date_trunc) {
                        auto convert=[](auto value)->std::optional<ctdb::timestamp_value> {
                            if constexpr(std::same_as<decltype(value),ctdb::date_value>) {
                                if(!value.finite())return ctdb::timestamp_value::infinity(value.days<0);
                                if(value.days<ctdb::date_days(-4713,11,24) || value.days>ctdb::date_days(294276,12,31))return {};
                                return ctdb::timestamp_value{static_cast<std::int64_t>(value.days)*ctdb::microseconds_per_day};
                            } else if constexpr(std::same_as<decltype(value),ctdb::zoned_timestamp_value>)return value.utc;
                            else return value;
                        };
                        auto const value=convert(values...);if(!value)return std::unexpected(error::datetime_overflow);
                        auto const truncated=ctdb::truncate_timestamp(*value,std::to_underlying(Node.truncation));
                        if(!truncated)return std::unexpected(error::datetime_overflow);
                        if constexpr(std::same_as<Scalar,ctdb::zoned_timestamp_value>)return Result(Scalar{*truncated});
                        else return Result(*truncated);
                    } else {
                        auto bucket=[](auto const& operand,auto const& first,auto const& last,auto const& count)->std::expected<Result,error> {
                            using Value=Operation;
                            auto const x=ctdb::detail::fractional_cast<Value>(operand),a=ctdb::detail::fractional_cast<Value>(first),b=ctdb::detail::fractional_cast<Value>(last);
                            if(!x || !a || !b)return std::unexpected(error::numeric_overflow);
                            return ctdb::width_bucket(*x,*a,*b,static_cast<std::int32_t>(count))
                                .transform_error([](std::errc failure){return failure==std::errc::invalid_argument?error::invalid_width_bucket_argument:error::numeric_overflow;})
                                .transform([](auto result){return Result(result);});
                        };
                        return bucket(values...);
                    }
                };
                return apply(ctdb::detail::unbox(inputs)...);
            });
        } else return child.template operator()<Node.first>().and_then([&](auto const& first)->std::expected<Result,error> {
            if constexpr(Kind==scalar_kind::parse_ident) {
                auto parse=[&](auto const& strict)->std::expected<Result,error> {
                    if(!ctdb::detail::present(first) || !ctdb::detail::present(strict))return Result{};
                    return ctdb::detail::parse_identifier<Scalar>(std::string_view(ctdb::detail::unbox(first)),ctdb::detail::unbox(strict))
                        .transform([](auto value){return Result(std::move(value));});
                };
                if constexpr(Node.second==max_scalar_nodes)return parse(true);
                else return child.template operator()<Node.second>().and_then(parse);
            } else if constexpr(Kind==scalar_kind::array_conversion) {
                if(!ctdb::detail::present(first))return Result{};
                return ctdb::detail::text_array_cast<Scalar>(ctdb::detail::unbox(first))
                    .transform([](auto value){return Result(std::move(value));});
            } else if constexpr(Kind==scalar_kind::cash_words) {
                if(!ctdb::detail::present(first))return Result{};
                return Result(ctdb::detail::money_words(ctdb::detail::unbox(first)));
            } else return child.template operator()<Node.second>().transform([&](auto const& second)->Result {
                if(!ctdb::detail::present(first) || !ctdb::detail::present(second))return {};
                if constexpr(Kind==scalar_kind::array_subscript) {
                    auto const& array=ctdb::detail::unbox(first);auto const i=ctdb::detail::unbox(second);
                    if(i<=0 || static_cast<std::size_t>(i)>array.size())return {};
                    auto const element=array[static_cast<std::size_t>(i)-1];
                    if(!element)return {};
                    // Own text before the parent array's temporary expires.
                    return Result(*element);
                } else if constexpr(Kind==scalar_kind::cash_larger)
                    return Result(std::max(ctdb::detail::unbox(first),ctdb::detail::unbox(second)));
                else {
                    static_assert(Kind==scalar_kind::cash_smaller,"ctdb SQL: missing component evaluator");
                    return Result(std::min(ctdb::detail::unbox(first),ctdb::detail::unbox(second)));
                }
            });
        });
    }
};
struct component_call {scalar_kind kind;std::string_view name;unsigned arity;};
inline constexpr auto component_calls=[] consteval {
    constexpr auto count=[] consteval {
        std::size_t result{};
        template for(constexpr auto kind:scalar_components)
            if constexpr(scalar_component<kind>::arity!=0)++result;
        return result;
    }();
    std::array<component_call,count> calls{};
    std::size_t next{};
    template for(constexpr auto kind:scalar_components)
        if constexpr(scalar_component<kind>::arity!=0)
            calls[next++]={kind,scalar_component<kind>::name,scalar_component<kind>::arity};
    return calls;
}();
consteval auto visit_scalar_component(scalar_kind kind,auto const& action) {
    template for(constexpr auto candidate:scalar_components)
        if(kind==candidate)return action.template operator()<scalar_component<candidate>>();
    throw "ctdb SQL: unhandled scalar component";
}
} // namespace ctdb::sql::detail
