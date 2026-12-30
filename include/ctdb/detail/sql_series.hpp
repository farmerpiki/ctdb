#pragma once
namespace ctdb::sql::detail {
struct series_source {
    std::size_t begin{},end{},count{};
    std::array<query_span,3> arguments{};
    name alias=make_name("generate_series");
    std::size_t column_count{};
    std::array<name,max_columns> columns{};
};
constexpr series_source find_series(std::string_view sql) {
    return find_table_function(sql,"generate_series",[&](parser& p) {
        series_source result;result.begin=p.current.begin;p.advance();p.expect(token_kind::left_paren);
        do {
            if(result.count==3)throw "ctdb SQL: GENERATE_SERIES requires two or three arguments";
            auto const begin=p.current.begin;query_scan argument;
            while(p.current.kind!=token_kind::end && !(argument.boundary() && (p.current.kind==token_kind::comma || p.current.kind==token_kind::right_paren)))argument.advance(p);
            result.arguments[result.count++]={begin,p.current.begin};
        }while(p.take(token_kind::comma));
        p.expect(token_kind::right_paren);
        if(result.count<2)throw "ctdb SQL: GENERATE_SERIES requires two or three arguments";
        if(auto const alias=parse_source_alias_name(p);alias.size){result.alias=alias;result.column_count=1;result.columns[0]=alias;}
        if(p.take(token_kind::left_paren)){result.column_count=1;result.columns[0]=p.identifier();p.expect(token_kind::right_paren);}
        result.end=p.current.begin;return result;
    });
}
// Inclusive, signed, strided input view. Advancing never overflows, including
// an endpoint at the minimum or maximum representable integer.
template<std::signed_integral T> struct integer_series_view:std::ranges::view_interface<integer_series_view<T>> {
    T start,stop,step;
    struct iterator {
        using value_type=T;using difference_type=std::ptrdiff_t;using iterator_concept=std::input_iterator_tag;
        T value,stop,step;bool done;
        constexpr T operator*() const{return value;}
        constexpr iterator& operator++() {
            if((step>0 && value>std::numeric_limits<T>::max()-step) || (step<0 && value<std::numeric_limits<T>::min()-step))done=true;
            else {value+=step;done=step>0?value>stop:value<stop;}return *this;
        }
        constexpr void operator++(int){++*this;}
        constexpr bool operator==(std::default_sentinel_t) const{return done;}
    };
    constexpr integer_series_view(T first,T last,T stride):start(first),stop(last),step(stride){}
    constexpr iterator begin() const{return {start,stop,step,step==0 || (step>0?start>stop:start<stop)};}
    constexpr std::default_sentinel_t end() const{return {};}
};
template<fixed_string Args,class Catalog>struct series_leaf:basic_query<Args,Catalog> {
    using arguments=basic_query<Args,Catalog>;
    static_assert(!arguments::contains_aggregates,"ctdb SQL: aggregates are not allowed in table-function arguments");
    static constexpr auto fields=std::define_static_array(ctdb::detail::members<typename arguments::result_type>());
    static constexpr auto value_type=[] consteval {
        auto type=std::meta::dealias(^^typename std::int32_t);
        for(auto field:fields) {
            auto const value=ctdb::detail::scalar_type(std::meta::type_of(field));
            if(!std::meta::is_integral_type(value) || value==^^bool)throw "ctdb SQL: GENERATE_SERIES requires integer arguments";
            type=common_scalar_type(type,value);
        }
        return type;
    }();
    using value_t=[:value_type:];
    struct result_type {value_t generate_series;};
    static constexpr auto node_kind=query_node_kind::table_function;
    using input_nodes=std::tuple<arguments>;
    static constexpr bool access_transparent=false;
    static consteval std::optional<operand> unresolved_literal(std::size_t){return {};}
    template<std::meta::info Field>static consteval std::meta::info output_origin(){return {};}
    template<std::size_t BaseTables>static consteval std::size_t output_capacity_for_base(std::size_t capacity){return capacity;}
    static constexpr bool requires_checked_execution=true;
    static consteval std::size_t output_capacity(std::size_t capacity,bool=false){return capacity;}
    static consteval std::size_t scratch_capacity(std::size_t){return 0;}
private:
    friend struct query_execution_access;
    template<execution_phase Phase,class Database,class Visitor,class Work>
    status execute_stage(Database const& db,typename arguments::parameters const& params,Visitor&& visitor,Work work) const {
        status result;
        auto const checked=query_execution_access::run<Phase,arguments>(db,params,stopping_sink{[&](auto const& row) {
            if(!ctdb::detail::present(row.[:fields[0]:]) || !ctdb::detail::present(row.[:fields[1]:]) || !ctdb::detail::present(row.[:fields[2]:]))return true;
            auto const start=static_cast<value_t>(ctdb::detail::unbox(row.[:fields[0]:]));
            auto const stop=static_cast<value_t>(ctdb::detail::unbox(row.[:fields[1]:]));
            auto const step=static_cast<value_t>(ctdb::detail::unbox(row.[:fields[2]:]));
            if(step==0){result=std::unexpected(error::invalid_parameter);return false;}
            for(auto value:integer_series_view(start,stop,step))if(!emit(visitor,result_type{value}))return false;
            return true;
        }},work);
        return !checked?checked:result;
    }
};
template<fixed_string SQL,class Catalog,auto Source=find_series(SQL.view())>struct series_definition {
    static constexpr auto inner_text=[] consteval {
        text result;result.add("SELECT ");
        for(std::size_t i=0;i<3;++i) {
            if(i)result.add(",");
            if(i<Source.count)result.add(SQL.view().substr(Source.arguments[i].begin,Source.arguments[i].end-Source.arguments[i].begin));
            else result.add("1");
            result.add(" AS ");result.quoted(indexed_name("series_argument_",i));
        }
        return normalize(result.view());
    }();
    using inner=series_leaf<fixed<inner_text.sql>(),Catalog>;
    struct columns:cte_columns<typename inner::result_type,Source> {static constexpr bool preserves_access=false,owns_payload=false;};
    using row_type=typename columns::row_type;
    static constexpr auto source_name=source_relation_name<Catalog>();
    using catalog_type=extended_catalog<Catalog,row_type,source_name>;
    static constexpr auto outer_text=[] consteval {
        text result;result.add(SQL.view().substr(0,Source.begin));result.quoted(source_name);result.add(" AS ");result.quoted(Source.alias);result.add(" ");result.add(SQL.view().substr(Source.end));return normalize(result.view());
    }();
    using outer=query<fixed<outer_text.sql>(),catalog_type>;
    static constexpr auto node_kind=query_node_kind::derived;
    static constexpr bool is_set_expression=false;
};
template<fixed_string SQL,class Catalog>using series_query=source_query<SQL,Catalog,series_definition<SQL,Catalog>>;
}
