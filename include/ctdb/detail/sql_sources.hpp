#pragma once
namespace ctdb::sql::detail {
// CTE and derived-source column renaming preserves reflected types and
// annotations. Only row headers change; payloads remain borrowed.
template<class Row,auto Step,bool Renamed=(Step.column_count!=0)> struct cte_columns {
    struct row_type;
    consteval {
        auto const members=ctdb::detail::members<Row>();
        if(Step.column_count>members.size())throw "ctdb SQL: more CTE column names than output columns";
        std::vector<std::meta::info> fields;
        std::vector<name> names;
        for(std::size_t i=0;i<members.size();++i)
            names.push_back(i<Step.column_count?Step.columns[i]:make_name(ctdb::sql::column_name_of(members[i])));
        auto const member_names=cpp_names(names);
        for(std::size_t i=0;i<members.size();++i) {
            auto annotations=std::meta::annotations_of(members[i]);
            auto const old=std::meta::annotations_of_with_type(members[i],^^column_name);
            std::erase_if(annotations,[&](auto annotation){return std::ranges::contains(old,annotation);});
            annotations.push_back(std::meta::reflect_constant(column_name{names[i]}));
            fields.push_back(std::meta::data_member_spec(std::meta::type_of(members[i]),
                {.name=member_names[i].owned(),.annotations=annotations}));
        }
        std::meta::define_aggregate(^^row_type,fields);
    }
    static constexpr row_type rename(Row const& row) {
        row_type result{};
        template for(constexpr auto i:std::views::iota(std::size_t{},ctdb::detail::members<Row>().size()))
            result.[:ctdb::detail::members<row_type>()[i]:]=row.[:ctdb::detail::members<Row>()[i]:];
        return result;
    }
};
template<class Row,auto Step> struct cte_columns<Row,Step,false> {using row_type=Row;static constexpr Row const& rename(Row const& row){return row;}};
template<class Catalog, class Row, name Name,bool Shadow=false> struct extended_catalog {
    static constexpr date_order input_date_order=Catalog::input_date_order;
    static constexpr auto size = Catalog::size + 1;
    static constexpr auto computed_text_bytes=computed_text_budget<Catalog>();
    static constexpr auto names = [] {
        std::array<std::string_view, size> result{};
        for (std::size_t i = 0; i < Catalog::size; ++i) result[i] = Shadow && Catalog::names[i]==Name.view()?std::string_view{}:Catalog::names[i];
        result.back() = Name.view(); return result;
    }();
    static consteval auto row(std::size_t i) { return i == Catalog::size ? ^^Row : Catalog::row(i); }
    consteval { if constexpr(!Shadow)for (auto n : Catalog::names) if (n == Name.view()) throw "ctdb SQL: CTE name duplicates catalog relation"; }
};
template<class Catalog, class Row> auto append_view(auto const& db, Row const& rows) {
    return std::apply([&](auto const&... tables) { return sql::bind<Catalog>(tables..., rows); }, db.tables);
}
// Composition keeps rows callback-scoped. Buffering is an explicit ownership or
// relational requirement, never the default adapter implementation.
enum class materialization_reason {none,payload_lifetime,reused_source,set_membership};
template<class Row> consteval bool owns_row_payload() {
    return std::ranges::any_of(ctdb::detail::members<Row>(),[](auto field){return ctdb::detail::owned_text_type(std::meta::type_of(field)) || ctdb::detail::array_type(std::meta::type_of(field));});
}
template<class Row,class Runner> struct query_rows {
    using row_type=Row;
    using key_type=ctdb::detail::key_type<Row>;
    Runner runner;
    status& failure;
    template<class Run,class F> bool traverse(Run&& run,F&& f) const {
        bool completed=true;
        auto const executed=std::invoke(run,stopping_sink{[&](auto const& row) {
            completed=bool(std::invoke(f,row));return completed;
        }});
        if(!executed)failure=executed;
        return bool(failure) && completed;
    }
    template<class F> bool for_each_while(F&& f) const {return traverse(runner,std::forward<F>(f));}
    template<class F> void read_scope(F&& f) const {std::invoke(std::forward<F>(f));}
    template<class F> bool with_key(key_type key,F&& f) const
        requires requires {runner.by_key(key,ctdb::execution::detail::accept_row{});} {
        bool found=false;
        traverse([&](auto&& sink){return runner.by_key(key,sink);},[&](Row const& row){found=true;std::invoke(f,row);return true;});
        return found;
    }
    template<std::meta::info... Fields,class F> bool with_unique(Row const& probe,F&& f) const
        requires requires {runner.template by_unique<Fields...>(probe,ctdb::execution::detail::accept_row{});} {
        bool found=false;
        traverse([&](auto&& sink){return runner.template by_unique<Fields...>(probe,sink);},[&](Row const& row){found=true;std::invoke(f,row);return true;});
        return found;
    }
};
template<class Row,class Runner,class Range> struct cached_query_rows:query_rows<Row,Runner> {
    Range rows;
    constexpr cached_query_rows(Runner runner,status& failure,Range range):query_rows<Row,Runner>{std::move(runner),failure},rows(std::move(range)) {}
    template<class F> bool for_each_while(F&& f) const {
        for(auto const& row:rows)if(!std::invoke(f,row))return false;
        return true;
    }
};
template<class Key> struct key_access {
    Key key;
    template<class Query,class Table> auto candidates(Table const& table) const {
        return execution::scan(table)|execution::by_key(key);
    }
};
template<class Probe,std::meta::info... Fields> struct unique_access {
    Probe probe;
    template<class Query,class Table> auto candidates(Table const& table) const {
        typename Table::row_type key{};
        template for(constexpr auto field:std::array{Fields...})key.[:Query::template output_origin<field>():]=probe.[:field:];
        return execution::scan(table)|execution::by_unique<Query::template output_origin<Fields>()...>(key);
    }
};

// Preserve index identities only across semantically transparent projections.
// Renaming affects labels, not the field-to-base-field provenance.
template<class Query,class Catalog,auto Step> struct projected_columns {
    using input=typename Query::result_type;
    static_assert(Query::node_kind==query_node_kind::select || requires {Query::access_transparent;},
        "ctdb SQL: composed query must declare access transparency");
    static constexpr bool preserves_access=[] consteval {
        if constexpr(Query::node_kind!=query_node_kind::select && !requires {Query::access_transparent;})return false;
        else if constexpr(requires {Query::access_transparent;})return Query::access_transparent;

        else {
            constexpr auto const& p=Query::local_plan;
            return p.syntax.relation_count==1 && !Query::contains_aggregates && !Query::requires_checked_execution
                && !p.distinct_count && !p.grouping_count && !p.syntax.ordering_count
                && p.syntax.limit.all && !p.syntax.offset.dynamic() && p.syntax.offset.value==0
                && std::ranges::all_of(std::span(p.outputs).first(p.output_count),[](auto const& output) {
                    return output.expression==max_scalar_nodes && output.function==aggregate::none;
                });
        }
    }();
    using binding_catalog=typename Query::binding_catalog;
    static consteval std::meta::info origin(std::size_t index) {
        if constexpr(preserves_access) {
            constexpr auto const& p=Query::local_plan;
            auto const output=p.outputs[index];
            if(output.expression==max_scalar_nodes && output.function==aggregate::none && output.source.relation==0) {
                auto const field=member<binding_catalog>(p,output.source);
                if(std::meta::dealias(std::meta::type_of(field))==std::meta::dealias(std::meta::type_of(ctdb::detail::members<input>()[index])))return field;
            }
        }
        return {};
    }
    static consteval std::size_t position(std::meta::info field) {
        for(std::size_t i=0;i<ctdb::detail::members<input>().size();++i)if(origin(i)==field)return i;
        return ctdb::detail::members<input>().size();
    }
    struct annotated_row;
    consteval {
        std::vector<std::meta::info> fields;
        auto const members=ctdb::detail::members<input>();
        for(std::size_t i=0;i<members.size();++i) {
            auto annotations=std::meta::annotations_of(members[i]);
            auto const field=origin(i);
            if(field!=std::meta::info{} && position(field)==i) {
                for(auto annotation:std::meta::annotations_of_with_type(field,^^ctdb::primary_key))annotations.push_back(annotation);
                if constexpr(preserves_access) {
                    using Base=[:binding_catalog::row(Query::local_plan.tables[0]):];
                    for(auto const& key:ctdb::detail::unique_definitions<Base>()) {
                        if(!std::ranges::contains(key.fields,field))continue;
                        if(std::ranges::all_of(key.fields,[&](auto f){return position(f)<members.size();}))
                            annotations.push_back(std::meta::reflect_constant(ctdb::unique_key{key.group,key.nulls_not_distinct}));
                    }
                }
            }
            fields.push_back(std::meta::data_member_spec(std::meta::type_of(members[i]),
                {.name=std::meta::identifier_of(members[i]),.annotations=annotations}));
        }
        std::meta::define_aggregate(^^annotated_row,fields);
    }
    using renamed=cte_columns<annotated_row,Step>;
    using row_type=typename renamed::row_type;
    static row_type rename(input const& row) {
        annotated_row header{};
        template for(constexpr auto i:std::views::iota(std::size_t{},ctdb::detail::members<input>().size()))
            header.[:ctdb::detail::members<annotated_row>()[i]:]=row.[:ctdb::detail::members<input>()[i]:];
        return renamed::rename(header);
    }
    template<std::meta::info Field> static consteval auto input_field() {
        auto const members=ctdb::detail::members<row_type>();
        for(std::size_t i=0;i<members.size();++i)if(members[i]==Field)return ctdb::detail::members<input>()[i];
        return std::meta::info{};
    }
    template<std::meta::info Field> static consteval auto base_field() {
        auto const members=ctdb::detail::members<row_type>();
        for(std::size_t i=0;i<members.size();++i)if(members[i]==Field)return origin(i);
        return std::meta::info{};
    }
    static constexpr bool owns_payload=owns_row_payload<row_type>();
};

template<class Catalog>consteval name source_relation_name() {
    for(std::size_t n=Catalog::size;;++n) {
        text value;value.add("__ctdb_source_");value.add(parameter_name(n+1).view());
        auto const candidate=make_name(value.view());
        if(!std::ranges::contains(Catalog::names,candidate.view()))return candidate;
    }
}
using parameter_type_map=std::array<std::meta::info,max_parameters>;
consteval void merge_parameter_type(parameter_type_map& types,std::size_t index,std::meta::info type,
    char const* conflict="ctdb SQL: composed query parameter has conflicting types") {
    type=std::meta::dealias(type);
    auto& target=types[index];
    if(target!=std::meta::info{} && target!=type)throw conflict;
    target=type;
}
consteval parameter_type_map merge_parameter_types(parameter_type_map into,parameter_type_map const& from,
    char const* conflict="ctdb SQL: composed query parameter has conflicting types") {
    for(std::size_t i=0;i<from.size();++i)
        if(from[i]!=std::meta::info{})merge_parameter_type(into,i,from[i],conflict);
    return into;
}
template<auto Types,bool StatementDate=false>struct parameter_record {
    static constexpr auto parameter_count=[] consteval {
        std::size_t count{};
        for(std::size_t i=0;i<Types.size();++i)if(Types[i]!=std::meta::info{})count=i+1;
        for(std::size_t i=0;i<count;++i)if(Types[i]==std::meta::info{})throw "ctdb SQL: parameter numbering must be contiguous";
        return count;
    }();
    struct parameters;
    consteval {
        std::vector<std::meta::info> fields;
        for(std::size_t i=0;i<parameter_count;++i)
            fields.push_back(std::meta::data_member_spec(Types[i],{.name=parameter_name(i+1).owned()}));
        if constexpr(StatementDate)fields.push_back(std::meta::data_member_spec(^^std::optional<ctdb::date_value>,{.name="ctdb_statement_date"}));
        std::meta::define_aggregate(^^parameters,fields);
    }
};
template<class Query,auto Normalized>consteval parameter_type_map mapped_parameter_types() {
    parameter_type_map result{};
    auto const members=ctdb::detail::members<typename Query::parameters>();
    for(std::size_t i=0;i<Normalized.count;++i)
        merge_parameter_type(result,Normalized.originals[i],std::meta::type_of(members[i]));
    return result;
}
template<class Query,auto Normalized,class Params> constexpr auto source_parameters(Params const& params) {
    typename Query::parameters result{};
    template for(constexpr auto i:std::views::iota(std::size_t{},Normalized.count))
        result.[:ctdb::detail::members<typename Query::parameters>()[i]:]=params.[:ctdb::detail::members<Params>()[Normalized.originals[i]]:];
    if constexpr(requires {result.ctdb_statement_date;params.ctdb_statement_date;})result.ctdb_statement_date=params.ctdb_statement_date;
    return result;
}
template<class Query,auto Normalized>struct query_part {
    using query_type=Query;
    static constexpr auto normalized=Normalized;
};
template<class... Parts>struct composed_parameters {
    static constexpr auto parameter_types=[] consteval {
        parameter_type_map types{};
        template for(constexpr auto part:std::array{^^Parts...}) {
            using Part=[:part:];
            types=merge_parameter_types(types,mapped_parameter_types<typename Part::query_type,Part::normalized>());
        }
        return types;
    }();
    static constexpr bool needs_statement_date=(requires(typename Parts::query_type::parameters params){params.ctdb_statement_date;} || ...);
    using signature=parameter_record<parameter_types,needs_statement_date>;
    using parameters=typename signature::parameters;
    static constexpr auto parameter_count=signature::parameter_count;
};
}
