#pragma once
namespace ctdb::sql::detail {
enum class set_operation {none,unite,intersect,except};
struct set_shape {
    set_operation operation{};
    bool all{},grouped{};
    std::size_t begin{},left_end{},right_begin{},end{},tail{},group_end{};
};
constexpr bool query_tail(parser const& p){return p.keyword("order") || p.keyword("limit") || p.keyword("offset") || p.keyword("fetch");}
constexpr set_shape split_set(std::string_view sql) {
    parser p(sql);set_shape result;result.begin=p.current.begin;
    bool const parentheses=p.current.kind==token_kind::left_paren;
    query_scan scan;unsigned precedence=3;std::size_t tail=sql.size();
    while(p.current.kind!=token_kind::end && p.current.kind!=token_kind::semicolon) {
        if(scan.boundary() && query_tail(p))tail=std::min(tail,p.current.begin);
        if(scan.boundary() && (p.keyword("union") || p.keyword("intersect") || p.keyword("except"))) {
            if(tail!=sql.size())throw "ctdb SQL: a set-operation branch with ordering or pagination requires parentheses";
            auto const op=p.keyword("union")?set_operation::unite:p.keyword("intersect")?set_operation::intersect:set_operation::except;
            unsigned const rank=op==set_operation::intersect?2:1;
            auto const boundary=p.current.begin;p.advance();bool const all=p.take("all");
            if(!all)(void)p.take("distinct");
            if(rank<=precedence){precedence=rank;result.operation=op;result.all=all;result.left_end=boundary;result.right_begin=p.current.begin;}
            scan.previous=token_kind::identifier;continue;
        }
        if(p.current.kind==token_kind::right_paren && scan.depth==1 && parentheses && !result.group_end)
            result.group_end=p.current.begin;
        scan.advance(p);
    }
    if(scan.depth)throw "ctdb SQL: unterminated query expression";
    result.end=p.current.begin;result.tail=std::min(tail,result.end);p.finish();
    if(result.operation==set_operation::none && parentheses) {
        result.grouped=true;
        parser suffix(sql.substr(result.group_end+1,result.end-result.group_end-1));
        if(suffix.current.kind!=token_kind::end && !query_tail(suffix))throw "ctdb SQL: unsupported syntax after parenthesized query";
        result.tail=suffix.current.kind==token_kind::end?result.end:result.group_end+1;
    }
    return result;
}
consteval void validate_set_order(select_statement const& syntax) {
    for(auto const& order:std::span(syntax.ordering_columns).first(syntax.ordering_count))
        if(!order.ordinal && (order.column.expression!=max_scalar_nodes || order.column.qualifier.size || order.c_collation))
            throw "ctdb SQL: set ORDER BY requires an output name or ordinal";
}
consteval void validate_set_tail(std::string_view tail) {
    text syntax;syntax.add("SELECT * FROM __ctdb_set ");syntax.add(tail);
    validate_set_order(parse_select(syntax.view()));
}
template<fixed_string SQL,class Catalog,auto Shape=split_set(SQL.view())>struct grouped_query {
    static constexpr auto body=make_text(SQL.view().substr(Shape.begin+1,Shape.group_end-Shape.begin-1));
    using child=query<fixed<body>(),Catalog>;
    static constexpr auto rewritten=[] consteval {
        if(Shape.tail==Shape.end)return body;
        if constexpr(child::is_set_expression)validate_set_tail(SQL.view().substr(Shape.tail,Shape.end-Shape.tail));
        text value;value.add("SELECT * FROM (");value.add(body.view());value.add(") AS __ctdb_group ");
        value.add(SQL.view().substr(Shape.tail,Shape.end-Shape.tail));
        return value;
    }();
    // A transparent pair of parentheses retains unknown literal typing. A
    // pagination/order wrapper creates a real source boundary.
    struct paged:derived_query<fixed<rewritten>(),Catalog,find_derived(rewritten.view()),child::is_set_expression> {
        static constexpr bool is_set_expression=child::is_set_expression;
    };
    using implementation=std::conditional_t<Shape.tail==Shape.end,child,paged>;
};
// Reflection determines the common row once. Runtime conversion only widens
// supported numeric values and preserves character ownership; unknown literals use
// the existing checked input routines.
template<class Left,class Right>struct set_row {
    static constexpr auto left_members=std::define_static_array(ctdb::detail::members<typename Left::result_type>());
    static constexpr auto right_members=std::define_static_array(ctdb::detail::members<typename Right::result_type>());
    static_assert(left_members.size()==right_members.size(),"ctdb SQL: set operands must have the same number of columns");
    static consteval auto column_type(std::size_t i) {
        auto const a=Left::unresolved_literal(i)?std::meta::info{}:scalar_type(std::meta::type_of(left_members[i]));
        auto const b=Right::unresolved_literal(i)?std::meta::info{}:scalar_type(std::meta::type_of(right_members[i]));
        auto type=common_scalar_type(a,b);
        return type==std::meta::info{}?std::meta::dealias(^^std::string_view):type;
    }
    struct row_type;
    consteval {
        std::vector<std::meta::info> fields;
        for(std::size_t i=0;i<left_members.size();++i) {
            auto type=column_type(i);
            std::vector<std::meta::info> annotations{std::meta::reflect_constant(column_name{make_name(ctdb::sql::column_name_of(left_members[i]))})};
            if(borrowed_payload_type(type))annotations.push_back(std::meta::reflect_constant(ctdb::max_bytes{
                std::max(ctdb::detail::text_capacity(left_members[i]),ctdb::detail::text_capacity(right_members[i]))}));
            if(text_type(type) && (ctdb::detail::owned_text_type(std::meta::type_of(left_members[i])) || ctdb::detail::owned_text_type(std::meta::type_of(right_members[i]))))
                type=std::meta::substitute(^^ctdb::text_value,{std::meta::reflect_constant(std::max(ctdb::detail::text_capacity(left_members[i]),ctdb::detail::text_capacity(right_members[i]))),type});
            if(nullable_type(std::meta::type_of(left_members[i])) || nullable_type(std::meta::type_of(right_members[i])))type=std::meta::substitute(^^std::optional,{type});
            fields.push_back(std::meta::data_member_spec(type,{.name=std::meta::identifier_of(left_members[i]),.annotations=annotations}));
        }
        std::meta::define_aggregate(^^row_type,fields);
    }
    template<class Child,std::size_t Index,class Value>static auto convert_value(Value const& value) {
        constexpr auto field=ctdb::detail::members<row_type>()[Index];
        using Target=[:std::meta::type_of(field):];using Scalar=ctdb::detail::scalar_t<Target>;
        using Result=std::expected<Target,error>;
        constexpr auto literal=Child::unresolved_literal(Index);
        if constexpr(literal && literal->kind==operand_kind::null_value)return Result(Target{});
        else {
            if(!present(value))return Result(Target{});
            if constexpr(literal && !text_type(column_type(Index))) {
                constexpr auto text_bytes=std::define_static_array(decode_string(Child::literal_sql_text,literal->begin,literal->size));
                constexpr std::string_view text(text_bytes.data(),text_bytes.size());
                if constexpr(binary_type(column_type(Index))) {
                    constexpr auto bytes=std::define_static_array(decode_bytea(text));
                    return Result(Target(Scalar(std::string_view(bytes.data(),bytes.size()))));
                } else if constexpr(numeric_type(column_type(Index))) {
                    auto const parsed=Scalar::parse(ctdb::detail::trim_input(text));
                    if(!parsed)return Result(std::unexpected(parsed.error()==std::errc::result_out_of_range?error::numeric_overflow:error::invalid_text_representation));
                    return Result(Target(*parsed));
                } else return ctdb::detail::text_input<Scalar>(text).transform([](auto scalar){return Target(scalar);});
            } else return Result(Target(static_cast<Scalar>(unbox(value))));
        }
    }
    template<class Child>static std::expected<row_type,error> convert(typename Child::result_type const& value) {
        row_type result{};
        template for(constexpr auto i:std::views::iota(std::size_t{},left_members.size())) {
            auto const field=convert_value<Child,i>(value.[:ctdb::detail::members<typename Child::result_type>()[i]:]);
            if(!field)return std::unexpected(field.error());
            result.[:ctdb::detail::members<row_type>()[i]:]=*field;
        }
        return result;
    }
    static std::strong_ordering compare(row_type const& a,row_type const& b) {
        template for(constexpr auto field:std::define_static_array(ctdb::detail::members<row_type>())) {
            auto const& left=a.[:field:];auto const& right=b.[:field:];
            if(present(left)!=present(right))return present(left)<=>present(right);
            if(present(left))if(auto const order=unbox(left)<=>unbox(right);order!=0)return order;
        }
        return std::strong_ordering::equal;
    }
};
template<fixed_string SQL,class Catalog,auto Shape=split_set(SQL.view())>struct set_query : query_execution {
    static constexpr auto left_text=normalize(SQL.view().substr(Shape.begin,Shape.left_end-Shape.begin));
    static constexpr auto right_text=normalize(SQL.view().substr(Shape.right_begin,Shape.tail-Shape.right_begin));
    using left=query<fixed<left_text.sql>(),Catalog>;
    using right=query<fixed<right_text.sql>(),Catalog>;
    using conversion=set_row<left,right>;
    using row_type=typename conversion::row_type;
    static constexpr auto source_name=source_relation_name<Catalog>();
    using catalog_type=extended_catalog<Catalog,row_type,source_name>;
    using binding_catalog=catalog_type;
    static constexpr auto outer_text=[] consteval {
        text result;result.add("SELECT * FROM ");result.quoted(source_name);result.add(" ");result.add(SQL.view().substr(Shape.tail,Shape.end-Shape.tail));
        validate_set_tail(SQL.view().substr(Shape.tail,Shape.end-Shape.tail));return normalize(result.view());
    }();
    using outer=basic_query<fixed<outer_text.sql>(),catalog_type,true>;
    using signature=composed_parameters<query_part<left,left_text>,query_part<right,right_text>,query_part<outer,outer_text>>;
    using parameters=typename signature::parameters;
    static constexpr auto parameter_count=signature::parameter_count;
    using result_type=typename outer::result_type;
    // This leaf plan belongs only to the final adapter, not the query tree.
    static constexpr auto const& local_plan=outer::local_plan;
    static constexpr auto node_kind=query_node_kind::set;
    // A set result has multiple branch origins and no single base key identity.
    static constexpr bool access_transparent=false;
    using input_nodes=std::tuple<left,right>;
    static constexpr bool contains_aggregates=left::contains_aggregates || right::contains_aggregates;
    static constexpr std::string_view sql_text=SQL.view();
    static constexpr auto literal_sql_text=sql_text;
    static constexpr bool is_set_expression=true,reads_input_rows=true;
    static consteval std::optional<operand> unresolved_literal(std::size_t){return {};}
    static constexpr bool uses_primary_key_lookup=false,uses_unique_key_lookup=false,uses_primary_key_join=false,
        uses_reverse_primary_key_join=false,uses_unique_key_join=false,uses_reverse_unique_key_join=false;
    template<std::size_t Slot> static consteval std::size_t source_uses() {
        return left::template source_uses<Slot>() + right::template source_uses<Slot>();
    }
    static constexpr auto read_tables=[] consteval {
        std::array<bool,Catalog::size> result{};
        for(std::size_t i=0;i<Catalog::size;++i)result[i]=left::read_tables[i] || right::read_tables[i];
        return result;
    }();
    static constexpr auto materialization=[] consteval {
        if constexpr(Shape.operation!=set_operation::unite || !Shape.all)return materialization_reason::set_membership;
        else if constexpr(outer::needs_workspace && owns_row_payload<row_type>())return materialization_reason::payload_lifetime;
        else return materialization_reason::none;
    }();
    static constexpr bool streams=materialization==materialization_reason::none;
    static constexpr bool needs_workspace=!streams || left::needs_workspace || right::needs_workspace || outer::needs_workspace;
    struct entry {row_type row{};bool right{};};
    struct workspace_type {
        [[no_unique_address]] std::conditional_t<streams,empty_workspace<left,3>,entry> value{};
        [[no_unique_address]] source_workspace_type<left> first{};
        [[no_unique_address]] source_workspace_type<right,1> second{};
        [[no_unique_address]] source_workspace_type<outer,2> parent{};
    };
    static consteval std::size_t source_capacity(std::size_t capacity) {
        auto const a=left::output_capacity(capacity),b=right::output_capacity(capacity);
        if(a>std::numeric_limits<std::size_t>::max()-b)throw "ctdb SQL: set capacity overflow";
        return a+b;
    }
    static consteval std::size_t combined_capacity(std::size_t capacity) {
        if constexpr(Shape.operation==set_operation::intersect)return std::min(left::output_capacity(capacity),right::output_capacity(capacity));
        else if constexpr(Shape.operation==set_operation::except)return left::output_capacity(capacity);
        else return source_capacity(capacity);
    }
    static consteval std::size_t output_capacity(std::size_t capacity,bool=false){return outer::output_capacity(combined_capacity(capacity));}
    template<std::size_t BaseTables>static consteval std::size_t output_capacity_for_base(std::size_t capacity) {
        return output_capacity(capacity);
    }
    template<std::size_t Table>static consteval bool preserves_source_bound() {return false;}
    static consteval std::size_t scratch_capacity(std::size_t capacity) {
        return std::max({streams?capacity:source_capacity(capacity),left::scratch_capacity(capacity),right::scratch_capacity(capacity),outer::scratch_capacity(combined_capacity(capacity))});
    }
    static auto execution_needs_input(parameters const& params){return outer::execution_needs_input(source_parameters<outer,outer_text>(params));}
    static std::size_t combine(auto rows) {
        if constexpr(Shape.operation==set_operation::unite && Shape.all)return rows.size();
        else {
            sort_workspace(rows,[](auto const& a,auto const& b){return conversion::compare(a.row,b.row)<0;});
            std::size_t output{};
            for(std::size_t begin=0;begin<rows.size();) {
                auto end=begin;std::size_t left_count{},right_count{},representative=begin;
                do {
                    if(rows[end].right)++right_count;else{++left_count;representative=end;}
                    ++end;
                }while(end<rows.size() && conversion::compare(rows[begin].row,rows[end].row)==0);
                auto const count=[&] {
                    if constexpr(Shape.operation==set_operation::unite)return std::size_t{1};
                    else if constexpr(Shape.operation==set_operation::intersect)return Shape.all?std::min(left_count,right_count):std::size_t(left_count && right_count);
                    else return Shape.all?(left_count>right_count?left_count-right_count:0):std::size_t(left_count && !right_count);
                }();
                if(count) {
                    auto const row=rows[representative];
                    std::ranges::fill_n(rows.begin()+output,count,row);
                    output+=count;
                }
                begin=end;
            }
            return output;
        }
    }
    template<class Child> static consteval bool conversion_can_fail() {
        for(std::size_t i=0;i<conversion::left_members.size();++i)
            if(auto literal=Child::unresolved_literal(i);literal && literal->kind!=operand_kind::null_value && !text_type(conversion::column_type(i)))return true;
        return false;
    }
    static constexpr bool requires_checked_execution=!streams || left::requires_checked_execution || right::requires_checked_execution || outer::requires_checked_execution || conversion_can_fail<left>() || conversion_can_fail<right>();
    template<execution_phase Phase,class Database,class Work> struct source_runner {
        Database const& db;parameters const& params;Work work;
        bool validated=false;
        template<class Child,auto Normalized,class Member,class F> status branch(Member member,F& visitor,bool& completed) const {
            status conversion_error;
            auto scratch=source_workspace<Child>(work,member);
            auto sink=stopping_sink{[&](auto const& row) {
                auto const converted=conversion::template convert<Child>(row);
                if(!converted){conversion_error=std::unexpected(converted.error());return false;}
                completed=emit(visitor,*converted);return completed;
            }};
            auto const child_params=source_parameters<Child,Normalized>(params);
            auto const executed=[&] {
                if constexpr(Phase==execution_phase::validated)
                    return query_execution_access::run<Phase,Child>(db,child_params,sink,scratch);
                else {
                    if(validated)return query_execution_access::run<execution_phase::validated,Child>(db,child_params,sink,scratch);
                    return query_execution_access::run<execution_phase::checked,Child>(db,child_params,sink,scratch);
                }
            }();
            return !conversion_error?conversion_error:executed;
        }
        template<class F> status operator()(F visitor) const {
            bool completed=true;
            auto const first=branch<left,left_text>(&workspace_type::first,visitor,completed);
            if(!first || !completed)return first;
            return branch<right,right_text>(&workspace_type::second,visitor,completed);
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
        auto run=[&] {
            if constexpr(streams) {
                status source_error;
                source_runner<Phase,decltype(db),decltype(work)> runner{db,params,work};
                query_rows<row_type,decltype(runner)> source{std::move(runner),source_error};
                if constexpr(Phase==execution_phase::checked && (left::requires_checked_execution || right::requires_checked_execution || conversion_can_fail<left>() || conversion_can_fail<right>()))if(*needed) {
                    source.for_each_while(execution::detail::accept_row{});
                    if(!source_error){result=source_error;return;}
                    source.runner.validated=true;
                }
                auto parent=source_workspace<outer>(work,&workspace_type::parent);
                auto const executed=query_execution_access::run<Phase,outer>(append_view<catalog_type>(db,source),source_parameters<outer,outer_text>(params),std::forward<F>(visitor),parent);
                result=!source_error?source_error:executed;
            } else {
            auto rows=workspace_member(work,&workspace_type::value);std::size_t count{};
            auto collect=[&]<class Child,auto Normalized>(auto member,bool right) {
                auto scratch=source_workspace<Child>(work,member);
                auto const executed=query_execution_access::run<Phase,Child>(db,source_parameters<Child,Normalized>(params),
                    stopping_sink{[&](auto const& row) {
                        if(count==rows.size()){result=std::unexpected(error::workspace_exhausted);return false;}
                        auto const converted=conversion::template convert<Child>(row);
                        if(!converted){result=std::unexpected(converted.error());return false;}
                        rows[count++]={*converted,right};
                        return true;
                    }},scratch);
                if(!executed)result=executed;
                return bool(result);
            };
            if(*needed) {
                if(!collect.template operator()<left,left_text>(&workspace_type::first,false))return;
                if(!collect.template operator()<right,right_text>(&workspace_type::second,true))return;
                count=combine(rows.first(count));
            }
            auto headers=workspace_member(rows,&entry::row);
            borrowed_rows<row_type,decltype(headers)> source{headers,count};
            auto parent=source_workspace<outer>(work,&workspace_type::parent);
            result=query_execution_access::run<Phase,outer>(append_view<catalog_type>(db,source),source_parameters<outer,outer_text>(params),std::forward<F>(visitor),parent);
            }
        };
        if(*needed)pin_sources<read_tables>(db,run);else run();
        return result;
    }
};
}
