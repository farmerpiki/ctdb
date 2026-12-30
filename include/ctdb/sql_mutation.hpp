#pragma once
#include <inplace_vector>
#include <ctdb/transactions.hpp>
#include <ctdb/detail/sql_mutation_parser.hpp>
#include <ctdb/detail/sql_copy.hpp>

namespace ctdb::sql {
struct statement_error {
    std::optional<ctdb::error> record{};
    std::optional<ctdb::storage_error> storage{};
};
using statement_status = std::expected<void, statement_error>;
namespace mutation_detail {
template<class T,class U> status assign_checked(T& target,U const& value) {
    if(ctdb::detail::present(value)) {
        using Scalar=ctdb::detail::scalar_t<T>;
        if constexpr(ctdb::detail::packed_bits<Scalar> && ctdb::detail::packed_bits<decltype(ctdb::detail::unbox(value))>) {
            auto const converted=ctdb::detail::bit_cast_value<Scalar>(ctdb::detail::unbox(value).view());
            if(!converted)return std::unexpected(converted.error());
            target=*converted;
        } else if constexpr(detail::fractional_type(^^Scalar) && detail::fractional_type(^^ctdb::detail::scalar_t<U>)) {
            auto const converted=ctdb::detail::fractional_cast<Scalar>(ctdb::detail::unbox(value));
            if(!converted)return std::unexpected(error::numeric_overflow);
            target=*converted;
        } else target=static_cast<Scalar>(ctdb::detail::unbox(value));
    }
    else if constexpr(ctdb::detail::nullable_type(^^T))target.reset();
    else return std::unexpected(error::not_null_violation);
    return {};
}
template<fixed_string SQL> struct mutation_descriptor { static constexpr auto value=parse_mutation(SQL.view()); };
template<fixed_string SQL> struct program_descriptor {
    static constexpr auto value=[] consteval {
        auto result=parse_program(SQL.view());
        // Read-only statements use exactly the same scoped query tree as query<>.
        // Modifying CTEs retain the owning, atomic statement pipeline.
        bool readonly=true;
        for(auto const& step:std::span(result.steps).first(result.count))
            readonly=readonly && read_query(SQL.view().substr(step.sql.begin,step.sql.end-step.sql.begin));
        if(readonly && result.count>1) {
            result={};result.count=1;result.steps[0].sql={0,SQL.view().size()};
        }
        return result;
    }();
};
template<fixed_string SQL,class Base> struct tracking_plan {
    static constexpr auto tables=[] consteval {
        std::array<unsigned,Base::size> stages{};
        std::array<bool,Base::size> required{};
        constexpr auto& program=program_descriptor<SQL>::value;
        template for (constexpr auto i:std::views::iota(std::size_t{},program.count)) {
            constexpr auto slice=program.steps[i].sql;
            constexpr auto ast=mutation_descriptor<fixed<make_text(SQL.view().substr(slice.begin,slice.end-slice.begin))>()>::value;
            if constexpr (ast.operation!=kind::select) {
                for (std::size_t table=0;table<Base::size;++table) if (Base::names[table]==ast.table.view()) {
                    ++stages[table]; required[table]=required[table] || ast.conflict_update || ast.has_source;
                }
            }
        }
        for (std::size_t table=0;table<Base::size;++table) required[table]=required[table] || stages[table]>1;
        return required;
    }();
};
using types = parameter_type_map;
consteval void add_type(types& result,std::size_t i,std::meta::info type) {
    merge_parameter_type(result,i,type,"ctdb SQL: statement parameter has conflicting types");
}
consteval types merge(types a,types const& b) {
    return merge_parameter_types(a,b,"ctdb SQL: statement parameter has conflicting types");
}
template<class Row> consteval auto field(name identifier) {
    for (auto m : ctdb::detail::members<Row>()) if (ctdb::sql::column_name_of(m) == identifier.view()) return m;
    throw "ctdb SQL: unknown mutation column";
}
template<class Row> consteval auto member_at(std::size_t i) { return ctdb::detail::members<Row>()[i]; }
template<class Row, std::size_t Rows> struct rowset {
    using row_type=Row;
    using codec=ctdb::detail::row_codec<Row>;
    using stored_type=typename codec::stored_type;
    std::inplace_vector<stored_type,Rows> data;
    void clear() noexcept { data.clear(); }
    std::size_t size() const noexcept { return data.size(); }
    status push(Row const& row) {
        if (data.size()==Rows) return std::unexpected(error::workspace_exhausted);
        if (auto valid=codec::validate(row); !valid) return valid;
        // Stage before publication; views may refer to an existing owned row.
        [[indeterminate]] auto stored=codec::encode(row);
        data.try_emplace_back(std::move(stored));
        return {};
    }
    Row at(std::size_t i) const { return codec::view(data[i]); }
    template<class F> void for_each(F&& visitor) const {
        for_each_while([&](auto row) { visitor(std::move(row)); return true; });
    }
    template<class F> bool for_each_while(F&& visitor) const {
        for (auto const& stored:data) if (!visitor(codec::view(stored))) return false;
        return true;
    }
    template<class F> void read_scope(F&& visitor) const { visitor(); }
};
template<std::size_t N> struct touched_rows {
    static_assert(N<=(std::numeric_limits<std::size_t>::max()-1)/2);
    struct entry { std::size_t table{},stage{}; std::uint64_t key{}; bool occupied{}; };
    std::array<entry,N*2+1> entries{};
    std::size_t size{},stage{};
    void clear() noexcept { for (auto& entry:entries) entry.occupied=false; size=0; }
    void set_stage(std::size_t value) noexcept { stage=value; }
    std::size_t slot(std::size_t table,std::uint64_t key) const noexcept {
        auto hash=key ^ (static_cast<std::uint64_t>(table)*0x9e3779b97f4a7c15ULL);
        hash^=hash>>30; hash*=0xbf58476d1ce4e5b9ULL; hash^=hash>>27; hash*=0x94d049bb133111ebULL; hash^=hash>>31;
        auto i=static_cast<std::size_t>(hash%entries.size());
        while (entries[i].occupied && (entries[i].table!=table || entries[i].key!=key)) i=(i+1)%entries.size();
        return i;
    }
    bool affected_here(std::size_t table,std::uint64_t key) const noexcept {
        const auto& entry=entries[slot(table,key)]; return entry.occupied && entry.stage==stage;
    }
    status touch(std::size_t table,std::uint64_t key) noexcept {
        auto& entry=entries[slot(table,key)];
        if (entry.occupied) return entry.stage==stage ? status{} : std::unexpected(error::overlapping_mutation);
        if (size==N) return std::unexpected(error::workspace_exhausted);
        entry={table,stage,key,true}; ++size; return {};
    }
};
template<> struct touched_rows<0> {
    void clear() noexcept {}
    void set_stage(std::size_t) noexcept {}
    bool affected_here(std::size_t,std::uint64_t) const noexcept { return false; }
    status touch(std::size_t,std::uint64_t) noexcept { return std::unexpected(error::workspace_exhausted); }
};
template<class Plan,std::size_t N> struct tracked_rows : touched_rows<N> {
    template<std::size_t Table> bool affected_here(std::uint64_t key) const noexcept {
        if constexpr (Plan::tables[Table]) return touched_rows<N>::affected_here(Table,key);
        else return false;
    }
    template<std::size_t Table> status touch(std::uint64_t key) noexcept {
        if constexpr (Plan::tables[Table]) return touched_rows<N>::touch(Table,key);
        else return {};
    }
};
template<auto Text, class Catalog> struct fragment {
    static constexpr auto normalized = normalize(Text.view());
    using query_type = query<fixed<normalized.sql>(), Catalog>;
    static consteval types parameter_types() {return mapped_parameter_types<query_type,normalized>();}
    template<class Params> static auto parameters(Params const& global) {
        return source_parameters<query_type,normalized>(global);
    }
    template<class Database, class Params, class F>
    static status run(Database const& db, Params const& params, F&& f, std::span<typename query_type::workspace_type> scratch) {
        return query_type{}.execute(db, parameters(params), std::forward<F>(f), scratch);
    }
};
// Borrowed one-row relations let conflict WHERE reuse the regular typed SQL
// predicate compiler without introducing another expression interpreter.
using detail::single_row;
template<class Policy,class... Relations>struct fragment_catalog:catalog<Relations...> {
    static constexpr auto computed_text_bytes=detail::computed_text_budget<Policy>();
};
template<fixed_string SQL, class Row, mutation Ast, class Catalog, bool Enabled = (Ast.conflict_where.end > Ast.conflict_where.begin)>
struct conflict_filter {
    static consteval types parameter_types() { return {}; }
    static std::expected<bool,error> matches(Row const&, Row const&, auto const&) { return true; }
};
template<fixed_string SQL, class Row, mutation Ast,class Catalog>
struct conflict_filter<SQL, Row, Ast,Catalog, true> {
    using catalog_type = fragment_catalog<Catalog,relation<"__ctdb_target", Row>, relation<"__ctdb_candidate", Row>>;
    static constexpr auto text = [] consteval {
        mutation_detail::text result;
        const auto target = Ast.alias.size ? Ast.alias : Ast.table;
        const auto key = make_name(ctdb::sql::column_name_of(ctdb::detail::key_member<Row>()));
        result.add("SELECT "); result.quoted(target); result.add("."); result.quoted(key);
        result.add(" FROM __ctdb_target AS "); result.quoted(target);
        result.add(" JOIN __ctdb_candidate AS excluded ON "); result.quoted(target);
        result.add("."); result.quoted(key); result.add("=excluded."); result.quoted(key);
        result.add(" WHERE "); result.add(SQL.view().substr(Ast.conflict_where.begin, Ast.conflict_where.end - Ast.conflict_where.begin));
        return result;
    }();
    using predicate = fragment<text, catalog_type>;
    static consteval types parameter_types() {
        constexpr auto syntax = predicate::query_type::local_plan.syntax;
        if (syntax.ordering_count || syntax.limit.specified || syntax.offset.specified)
            throw "ctdb SQL: conflict WHERE cannot use ORDER BY or LIMIT/OFFSET";
        return predicate::parameter_types();
    }
    static std::expected<bool,error> matches(Row const& old, Row const& excluded, auto const& params) {
        single_row<Row> target{old}, candidate{excluded};
        bool matched = false;
        auto const result=(typename predicate::query_type{}).execute(sql::bind<catalog_type>(target, candidate),
            predicate::parameters(params), [&](auto const&) { matched = true; });
        if (!result) return std::unexpected(result.error());
        return matched;
    }
};

using detail::cte_columns;
using detail::extended_catalog;
using detail::append_view;
template<class Table,auto Step> struct renamed_cte {
    using columns=cte_columns<typename Table::row_type,Step>;
    using row_type=typename columns::row_type;
    Table const& rows;
    template<class F> bool for_each_while(F&& visitor) const {
        return rows.for_each_while([&](auto const& row){return visitor(columns::rename(row));});
    }
    template<class F> void read_scope(F&& visitor) const {rows.read_scope(std::forward<F>(visitor));}
};
template<fixed_string SQL, class Catalog, class Base, bool Select = (mutation_descriptor<SQL>::value.operation == kind::select)>
struct component;
template<fixed_string SQL, class Catalog, class Base>
struct component<SQL, Catalog, Base, true> : fragment<make_text(SQL.view()), Catalog> {
    using source = fragment<make_text(SQL.view()), Catalog>;
    using result_type = typename source::query_type::result_type;
    template<std::size_t N> static consteval auto row_capacity() {
        return source::query_type::template output_capacity_for_base<Base::size>(N);
    }
    template<class Plan,std::size_t N> static consteval std::size_t tracking_capacity() { return 0; }
    template<std::size_t N> struct workspace {
        rowset<result_type, row_capacity<N>()> output;
        [[no_unique_address]] std::array<typename source::query_type::workspace_type, source::query_type::scratch_capacity(N)> scratch{};
    };
    template<class View, class Engine, class Params, class Work, class Touched>
    static status run(View const& view, Engine&, Params const& params, Work& work, Touched&) {
        work.output.clear(); status result;
        auto executed = source::run(view, params, stopping_sink{[&](auto const& row) { result = work.output.push(row); return bool(result); }}, work.scratch);
        return executed ? result : executed;
    }
};
template<fixed_string SQL, class Catalog, class Base>
struct component<SQL, Catalog, Base, false> : private ctdb::detail::transaction_engine {
    static constexpr auto& parsed = mutation_descriptor<SQL>::value;
    static constexpr auto table_index = [] consteval {
        for (std::size_t i = 0; i < Base::size; ++i) if (Base::names[i] == parsed.table.view()) return i;
        throw "ctdb SQL: mutation target must be a base table";
    }();
    using row_type = [:Base::row(table_index):];
    static constexpr auto ast = [] consteval {
        auto result=parsed;
        if ((result.operation==kind::values || result.operation==kind::insert_select) && !result.explicit_columns) {
            for(auto member:ctdb::detail::members<row_type>()) {
                if(result.operation==kind::values && !result.default_values && result.column_count==result.value_columns)break;
                result.columns[result.column_count++]=make_name(ctdb::sql::column_name_of(member));
            }
        }
        if (result.default_values) {
            result.cell_count=result.column_count;
            for (auto& cell:std::span(result.cells).first(result.cell_count)) cell.kind=operand_kind::default_value;
        } else if (result.operation==kind::values && result.value_columns!=result.column_count) throw "ctdb SQL: VALUES arity mismatch";
        return result;
    }();
    static consteval std::size_t column_position(std::meta::info member) {
        for (const auto i:std::views::iota(std::size_t{0},ast.column_count))
            if (ast.columns[i].view()==ctdb::sql::column_name_of(member)) return i;
        return ast.column_count;
    }

    static constexpr auto table_name = [] consteval {
        char chars[ast.table.size + 1]{}; for (std::size_t i = 0; i < ast.table.size; ++i) chars[i] = ast.table.bytes[i];
        return fixed_string(chars);
    }();
    static constexpr auto source_row_info=[] consteval {
        if constexpr(ast.has_source) {
            for(std::size_t i=0;i<Catalog::size;++i)
                if(Catalog::names[i]==ast.source_relation.table.view())return Catalog::row(i);
            throw "ctdb SQL: unknown relation";
        } else return ^^row_type;
    }();
    static_assert(ctdb::detail::keyed<row_type> ||
        ((ast.operation==kind::values || ast.operation==kind::insert_select) && !ast.conflict_nothing && !ast.conflict_update),
        "ctdb SQL: keyless tables currently support INSERT and queries only");
    using source_row_type=[:source_row_info:];
    static constexpr bool source_returning=returning_uses_source<Catalog,table_index>(ast,SQL.view());
    static constexpr bool captures_source=ast.has_source && (ast.operation==kind::update || source_returning);
    // CTEs shadow read relations, never the physical target of a modification.
    static constexpr bool shadowed_target=ast.operation!=kind::insert_select && Catalog::names[table_index]!=ast.table.view();
    static constexpr auto target_source=shadowed_target?source_relation_name<Catalog>():name{};
    using source_catalog=std::conditional_t<shadowed_target,extended_catalog<Catalog,row_type,target_source>,Catalog>;
    using source = fragment<source_sql<row_type,source_row_type>(ast,SQL.view(),source_returning,target_source),source_catalog>;
    static decltype(auto) source_view(auto const& view) {
        if constexpr(shadowed_target)return append_view<source_catalog>(view,std::get<table_index>(view.tables));
        else return (view);
    }
    using returning_catalog=std::conditional_t<source_returning,
        fragment_catalog<Catalog,relation<"__ctdb_target",row_type>,relation<"__ctdb_source",source_row_type>>,
        fragment_catalog<Catalog,relation<table_name,row_type>>>;
    using returning=fragment<returning_sql(ast,SQL.view(),source_returning),returning_catalog>;
    using returned=typename returning::query_type;
    using result_type = typename returned::result_type;
    using filter = conflict_filter<SQL, row_type, ast,Catalog>;
    template<class Params,class Retained>struct assignment_context {
        row_type const& old;
        Params const& params;
        Retained& retained;
        row_type const* excluded=nullptr;
        source_row_type const* source_row=nullptr;
    };
    template<operand Op> struct scalar_fragment {
        static constexpr bool conflict_assignment=ast.conflict_update &&
            !std::ranges::any_of(std::span(ast.cells).first(ast.cell_count),[](auto const& cell) {
                return cell.kind==operand_kind::expression && cell.begin==Op.begin;
            });
        using catalog_type=std::conditional_t<ast.has_source,
            fragment_catalog<Catalog,relation<"__ctdb_target",row_type>,relation<"__ctdb_source",source_row_type>>,
            std::conditional_t<conflict_assignment,
                fragment_catalog<Catalog,relation<"__ctdb_target",row_type>,relation<"__ctdb_candidate",row_type>>,
                fragment_catalog<Catalog,relation<"__ctdb_target",row_type>>>>;
        static constexpr auto expression_sql=[] consteval {
            text result;result.add("SELECT ");result.add(SQL.view().substr(Op.begin,Op.size));result.add(" AS ctdb_scalar_value FROM __ctdb_target AS ");
            auto const target=ast.alias.size?ast.alias:ast.table;result.quoted(target);
            if constexpr(ast.has_source) {
                result.add(" CROSS JOIN __ctdb_source AS ");result.quoted(ast.source_relation.alias);
            } else if constexpr(conflict_assignment) {
                auto const key=make_name(ctdb::sql::column_name_of(ctdb::detail::key_member<row_type>()));
                result.add(" JOIN __ctdb_candidate AS excluded ON ");result.quoted(target);result.add(".");result.quoted(key);
                result.add("=excluded.");result.quoted(key);
            }
            return result;
        }();
        using query=fragment<expression_sql,catalog_type>;
        using result_type=decltype(query::query_type::result_type::ctdb_scalar_value);
        // Freeze dependent reflection before instantiating the generic visitor.
        static constexpr bool retains_text=ctdb::detail::owned_text_type(^^result_type);
        static consteval void infer(types& bindings,std::meta::info target,bool columns) {
            if(!(detail::fractional_type(ctdb::detail::scalar_type(target)) && detail::fractional_type(ctdb::detail::scalar_type(^^result_type))) && !(ctdb::detail::bit_type(ctdb::detail::scalar_type(target)) && ctdb::detail::bit_type(ctdb::detail::scalar_type(^^result_type))) && ctdb::detail::scalar_type(target)!=ctdb::detail::scalar_type(^^result_type) && !(text_type(target) && text_type(^^result_type)))throw "ctdb SQL: assignment expression type mismatch";
            if(query::query_type::contains_aggregates)throw "ctdb SQL: aggregates are not allowed in assignments or VALUES";
            if(!columns) {
                auto const& syntax=query::query_type::local_plan.syntax;
                for(auto const& node:std::span(syntax.scalars.data(),syntax.scalar_count))
                    if(node.kind==scalar_kind::leaf && node.value.kind==operand_kind::column)throw "ctdb SQL: VALUES expressions cannot reference columns";
                for(auto const& condition:std::span(syntax.conditions.data(),syntax.condition_count)) {
                    if(condition.left.expression==max_scalar_nodes || (!unary_comparison(condition.op) && condition.right.kind==operand_kind::column))
                        throw "ctdb SQL: VALUES expressions cannot reference columns";
                }
                if(query::query_type::contains_aggregates)throw "ctdb SQL: aggregates are not allowed in assignments or VALUES";
            }
            bindings=merge(bindings,query::parameter_types());
        }
        template<class Context,class T> static status assign(Context const& context,T& target) {
            auto const& [row,params,retained,excluded,source_row]=context;
            single_row<row_type> old{row},candidate{excluded?*excluded:row};
            auto const evaluate=[&](auto const& view) {
                status assigned;
                auto const evaluated=query::run(view,params,[&](auto const& value){
                    if constexpr(retains_text) {
                        // The destination row is borrowed. Keep only transient
                        // expression payloads alive until that row is staged.
                        auto& owner=retained.[:field<std::remove_cvref_t<decltype(retained)>>(parameter_name(Op.begin)):];
                        owner=value.ctdb_scalar_value;
                        assigned=assign_checked(target,owner);
                    } else assigned=assign_checked(target,value.ctdb_scalar_value);
                },{});
                return evaluated ? assigned : evaluated;
            };
            if constexpr(ast.has_source) {
                single_row<source_row_type> input{*source_row};
                return evaluate(sql::bind<catalog_type>(old,input));
            } else if constexpr(conflict_assignment)return evaluate(sql::bind<catalog_type>(old,candidate));
            else return evaluate(sql::bind<catalog_type>(old));
        }
    };
    // Retain only owned expressions evaluated together. VALUES gets one
    // storage type per input row, never buffers for the entire VALUES list.
    template<auto Operands>struct retained_expressions {
        struct type;
        consteval {
            std::vector<std::meta::info> fields;
            template for(constexpr auto op:std::define_static_array(Operands)) {
                if constexpr(op.kind==operand_kind::expression) {
                    using Value=typename scalar_fragment<op>::result_type;
                    if constexpr(ctdb::detail::owned_text_type(^^Value))
                        fields.push_back(std::meta::data_member_spec(^^Value,{.name=parameter_name(op.begin).owned()}));
                }
            }
            std::meta::define_aggregate(^^type,fields);
        }
    };
    static consteval auto assignment_operands() {
        std::array<operand,ast.assignment_count> operands;
        std::ranges::transform(std::span(ast.assignments).first(ast.assignment_count),operands.begin(),&assignment::value);
        return operands;
    }
    template<std::size_t Row>static consteval auto cell_operands() {
        std::array<operand,ast.column_count> operands;
        std::ranges::copy(std::span(ast.cells).subspan(Row*ast.column_count,ast.column_count),operands.begin());
        return operands;
    }
    using retained_values=typename retained_expressions<assignment_operands()>::type;
    template<std::size_t Row>using retained_cells=typename retained_expressions<cell_operands<Row>()>::type;
    static consteval bool assignable_type(std::meta::info target,std::meta::info source) {
        return (ctdb::detail::bit_type(ctdb::detail::scalar_type(target)) && ctdb::detail::bit_type(ctdb::detail::scalar_type(source))) || ctdb::detail::scalar_type(target)==ctdb::detail::scalar_type(source) || (text_type(target) && text_type(source));
    }
    static consteval void infer(operand op, std::meta::info type, types& result, bool columns) {
        type = std::meta::dealias(type);
        auto const scalar=ctdb::detail::scalar_type(type);
        switch (op.kind) {
        case operand_kind::expression: break; // Bound by its shared SELECT fragment below.
        case operand_kind::null_value: break;
        case operand_kind::decimal: if(!fractional_type(scalar))throw "ctdb SQL: fractional assignment type mismatch"; break;
        case operand_kind::default_value: throw "ctdb SQL: DEFAULT must be a standalone assignment value";
        case operand_kind::parameter: add_type(result, op.parameter,optional_scalar(type)); break;
        case operand_kind::integer: if(!text_type(scalar) && !fractional_type(scalar))validate_integer(scalar, op.integer); break;
        case operand_kind::boolean: if (!bool_type(scalar)) throw "ctdb SQL: assignment boolean type mismatch"; break;
        case operand_kind::bits: if(!ctdb::detail::bit_type(scalar))throw "ctdb SQL: BIT assignment type mismatch";break;
        case operand_kind::string: if (!ctdb::detail::bit_type(scalar) && !ctdb::detail::fixed_scalar_type(scalar) && !text_type(scalar) && !std::meta::is_integral_type(scalar) && (scalar!=^^ctdb::time_value) && (scalar!=^^ctdb::date_value) && (scalar!=^^ctdb::timestamp_value) && !fractional_type(scalar)) throw "ctdb SQL: assignment text type mismatch"; break;
        case operand_kind::column:
            if (!columns) throw "ctdb SQL: VALUES requires literals or parameters";
            if constexpr (ast.conflict_update) {
                if (!op.column.qualifier.size) throw "ctdb SQL: ambiguous conflict assignment column; qualify target or excluded";
            }
            if (op.column.qualifier.size && op.column.qualifier != (ast.alias.size ? ast.alias : ast.table) &&
                !(ast.conflict_update && op.column.qualifier.view() == "excluded")) throw "ctdb SQL: unknown assignment qualifier";
            if (!assignable_type(type,std::meta::type_of(field<row_type>(op.column.identifier))))
                throw "ctdb SQL: assignment column types must match";
            break;
        }
    }
    static consteval types parameter_types() {
        types result = merge(merge(source::parameter_types(), filter::parameter_types()),returning::parameter_types());
        if constexpr (ast.conflict_update && (ast.alias.size ? ast.alias : ast.table).view() == "excluded")
            throw "ctdb SQL: alias the target table to distinguish it from excluded";
        if constexpr(ast.conflict_count) {
            std::vector<std::meta::info> fields;
            for(auto column:std::span(ast.conflict_columns).first(ast.conflict_count))fields.push_back(field<row_type>(column));
            bool matches=fields.size()==1 && fields.front()==ctdb::detail::key_member<row_type>();
            for(auto const& key:ctdb::detail::unique_definitions<row_type>())
                matches=matches || (key.fields.size()==fields.size() && std::ranges::all_of(fields,[&](auto f){return std::ranges::contains(key.fields,f);}));
            if(!matches)throw "ctdb SQL: ON CONFLICT target must match a primary or unique key";
        }
        if constexpr (ast.operation == kind::update || ast.operation == kind::erase) {
            constexpr auto syntax = source::query_type::local_plan.syntax;
            if (syntax.ordering_count || syntax.limit.specified || syntax.offset.specified)
                throw "ctdb SQL: UPDATE/DELETE cannot use ORDER BY or LIMIT/OFFSET";
        }
        if constexpr (ast.operation == kind::update || ast.conflict_update) {
            for (std::size_t i = 0; i < ast.assignment_count; ++i) {
                const auto a = ast.assignments[i]; const auto member = field<row_type>(a.column); const auto type = std::meta::type_of(member);
                if (member == ctdb::detail::key_member<row_type>()) throw "ctdb SQL: primary-key UPDATE is unsupported";
                for (std::size_t j = 0; j < i; ++j) if (ast.assignments[j].column == a.column) throw "ctdb SQL: duplicate SET column";
                const auto identity = ctdb::detail::identity_of(member);
                if (a.value.kind == operand_kind::default_value) {
                    if (!has_default(member)) throw "ctdb SQL: column has no default";
                    continue;
                }
                if (identity.mode == identity_mode::always) throw "ctdb SQL: GENERATED ALWAYS UPDATE requires DEFAULT";
                infer(a.value, type, result, true);
            }
        }
        if constexpr (ast.operation == kind::values || ast.operation == kind::insert_select) {
            for (const auto member:ctdb::detail::members<row_type>())
                if (column_position(member)==ast.column_count && !has_default(member))
                    throw "ctdb SQL: INSERT must specify every column without a default";
            for (std::size_t i = 0; i < ast.column_count; ++i) {
                const auto target=field<row_type>(ast.columns[i]);
                const auto identity=ctdb::detail::identity_of(target);
                const auto type = std::meta::type_of(target);
                for (std::size_t j = 0; j < i; ++j) if (ast.columns[j] == ast.columns[i]) throw "ctdb SQL: duplicate INSERT column";
                if constexpr (ast.operation == kind::values) {
                    for (const auto r:std::views::iota(std::size_t{0},ast.row_count)) {
                        const auto cell=ast.cells[r*ast.column_count+i];
                        if (cell.kind==operand_kind::default_value) {
                            if (!has_default(target)) throw "ctdb SQL: column has no default";
                        } else {
                            if (identity.mode==identity_mode::always && !ast.override_system && !ast.override_user) throw "ctdb SQL: explicit value for GENERATED ALWAYS requires OVERRIDING";
                            infer(cell,type,result,false);
                        }
                    }
                } else {
                    if (identity.mode==identity_mode::always && !ast.override_system && !ast.override_user) throw "ctdb SQL: explicit value for GENERATED ALWAYS requires OVERRIDING";
                    using SourceRow = typename source::query_type::result_type;
                    if (ctdb::detail::members<SourceRow>().size() != ast.column_count) throw "ctdb SQL: INSERT SELECT arity mismatch";
                    if (!assignable_type(type,std::meta::type_of(member_at<SourceRow>(i))))
                        throw "ctdb SQL: INSERT SELECT types must match";
                }
            }
        }
        template for(constexpr auto a:std::define_static_array(std::span(ast.assignments).first(ast.assignment_count))) {
            if constexpr(a.value.kind==operand_kind::expression) {
                scalar_fragment<a.value>::infer(result,std::meta::type_of(field<row_type>(a.column)),true);
            }
        }
        template for(constexpr auto i:std::views::iota(std::size_t{},ast.cell_count)) {
            constexpr auto cell=ast.cells[i];
            if constexpr(cell.kind==operand_kind::expression)
                scalar_fragment<cell>::infer(result,std::meta::type_of(field<row_type>(ast.columns[i%ast.column_count])),false);
        }
        if (returned::contains_aggregates) throw "ctdb SQL: RETURNING aggregates are unsupported";
        return result;
    }
    static consteval bool has_default(std::meta::info member) {
        return ctdb::detail::nullable_type(std::meta::type_of(member)) || ctdb::detail::identity_of(member).mode != identity_mode::none || detail::default_of(member).kind != detail::default_kind::none;
    }
    static consteval bool overrides_user_value(std::meta::info member) {
        const auto mode = ctdb::detail::identity_of(member).mode;
        return ast.override_user && (mode == identity_mode::always || mode == identity_mode::by_default);
    }
    template<std::meta::info Member, class Engine> static status generate(Engine& engine, row_type& row) {
        constexpr auto value=detail::default_of(Member);
        if constexpr (value.kind != detail::default_kind::none) {
            using T=[:std::meta::type_of(Member):];
            if constexpr (value.kind == detail::default_kind::null_value) row.[:Member:]=std::nullopt;
            else if constexpr (value.kind == detail::default_kind::text) {
                if constexpr(ctdb::detail::packed_bits<ctdb::detail::scalar_t<T>>)row.[:Member:]=*ctdb::detail::bit_input_value<ctdb::detail::scalar_t<T>>(value.text());
                else row.[:Member:]=value.text();
            }
            else row.[:Member:]=static_cast<T>(value.integer);
            return {};
        } else if constexpr (ctdb::detail::nullable_type(std::meta::type_of(Member))) {
            row.[:Member:]=std::nullopt;
            return {};
        } else {
            constexpr auto column=fixed<make_text(ctdb::sql::column_name_of(Member))>();
            auto next=row_sequence<table_name,column>(engine);
            if (!next) return std::unexpected(next.error());
            row.[:Member:]=*next;
            return {};
        }
    }

    // VALUES generates supplied DEFAULT/overridden cells in column-list order.
    // SELECT copies its supplied fields first, so it must generate overrides here.
    template<bool OverrideProvided, class Engine> static status generate_insert_defaults(Engine& engine, row_type& row) {
        status result;
        template for (constexpr auto m:std::define_static_array(ctdb::detail::members<row_type>())) {
            if constexpr (column_position(m)==ast.column_count || (OverrideProvided && overrides_user_value(m)))
                if (result) result=generate<m>(engine,row);
        }
        return result;
    }
    // Keep reflection expansion outside the generic SELECT callback: this also
    // avoids immediate-function escalation in GCC's reflection implementation.
    template<class Engine, class Context>
    static status assign(Engine& engine,Context const& context,row_type& row) {
        auto const& [old,params,retained,excluded,source_row]=context;
        template for (constexpr auto a : std::define_static_array(std::span(ast.assignments).first(ast.assignment_count))) {
            constexpr auto member = field<row_type>(a.column);
            using T = [:std::meta::type_of(member):];
            if constexpr(a.value.kind==operand_kind::expression) {
                if(auto assigned=scalar_fragment<a.value>::assign(context,row.[:member:]);!assigned)return assigned;
            } else if constexpr (a.value.kind == operand_kind::default_value) {
                if (auto generated = generate<member>(engine, row); !generated) return generated;
            } else {
                if(auto assigned=assign_value<T,a.value,member>(old,params,row.[:member:],excluded);!assigned)return assigned;
            }
        }
        return {};
    }
    static constexpr auto source_width=ast.operation==kind::insert_select ? ast.column_count : ctdb::detail::members<row_type>().size();
    template<class T,operand Op,std::meta::info Member,class Params>
    static status assign_value(row_type const& row,Params const& params,T& destination,row_type const* excluded=nullptr) {
        if constexpr((Op.kind==operand_kind::string || Op.kind==operand_kind::bits) && ctdb::detail::packed_bits<ctdb::detail::scalar_t<T>>) {
            static constexpr auto parsed=ctdb::detail::bit_input_value<ctdb::detail::scalar_t<T>>(detail::decode_string(SQL.view(),Op.begin,Op.size));
            if constexpr(!parsed)return std::unexpected(parsed.error());
            else return assign_checked(destination,*parsed);
        } else if constexpr(Op.kind==operand_kind::string && std::same_as<ctdb::detail::scalar_t<T>,ctdb::date_value>) {
            static constexpr auto parsed=ctdb::detail::date_input(detail::decode_string(SQL.view(),Op.begin,Op.size));
            if constexpr(!parsed)return std::unexpected(parsed.error());
            else return assign_checked(destination,*parsed);
        } else if constexpr(Op.kind==operand_kind::string && std::same_as<ctdb::detail::scalar_t<T>,ctdb::timestamp_value>) {
            static constexpr auto parsed=ctdb::detail::timestamp_input(detail::decode_string(SQL.view(),Op.begin,Op.size),ctdb::detail::time_precision_of(Member));
            if constexpr(!parsed)return std::unexpected(parsed.error());
            else return assign_checked(destination,*parsed);
        } else if constexpr(Op.kind==operand_kind::string && std::same_as<ctdb::detail::scalar_t<T>,ctdb::time_value>) {
            static constexpr auto parsed=ctdb::detail::time_input(detail::decode_string(SQL.view(),Op.begin,Op.size),ctdb::detail::time_precision_of(Member));
            if constexpr(!parsed)return std::unexpected(parsed.error());
            else return assign_checked(destination,*parsed);
        } else if constexpr(Op.kind==operand_kind::string && (std::meta::is_integral_type(ctdb::detail::scalar_type(^^T)) || ctdb::detail::fixed_scalar_type(ctdb::detail::scalar_type(^^T)))) {
            static constexpr auto parsed=ctdb::detail::text_input<ctdb::detail::scalar_t<T>>(detail::decode_string(SQL.view(),Op.begin,Op.size));
            if constexpr(!parsed)return std::unexpected(parsed.error());
            else return assign_checked(destination,*parsed);
        } else if constexpr((Op.kind==operand_kind::string || Op.kind==operand_kind::decimal) && (std::same_as<ctdb::detail::scalar_t<T>,ctdb::floating_value> || std::same_as<ctdb::detail::scalar_t<T>,ctdb::real_value> || std::same_as<ctdb::detail::scalar_t<T>,ctdb::decimal_value>)) {
            using scalar=ctdb::detail::scalar_t<T>;
            auto const& parsed=detail::fractional_literal<scalar,SQL,Op>();
            if(!parsed)return std::unexpected(parsed.error());
            return assign_checked(destination,*parsed);
        } else return assign_checked(destination,value<T,Op>(row,params,excluded));
    }
    template<class T, operand Op, class Params> static auto value(row_type const& row, Params const& params, row_type const* excluded = nullptr) {
        if constexpr (Op.kind == operand_kind::null_value) return std::optional<ctdb::detail::scalar_t<T>>{};
        else if constexpr (Op.kind == operand_kind::parameter) return params.[:field<Params>(parameter_name(Op.parameter + 1)):];
        else if constexpr (Op.kind == operand_kind::column) {
            if constexpr (ast.conflict_update && Op.column.qualifier.view() == "excluded")
                return (*excluded).[:field<row_type>(Op.column.identifier):];
            else return row.[:field<row_type>(Op.column.identifier):];
        }
        else if constexpr (Op.kind == operand_kind::string) {
            static constexpr auto bytes = std::define_static_string(detail::decode_string(SQL.view(), Op.begin, Op.size));
            return std::string_view(bytes);
        } else if constexpr(Op.kind==operand_kind::integer && text_type(^^T)) {
            // A literal has static lifetime; assignment still enforces the destination typmod.
            static constexpr auto bytes=std::define_static_string([] consteval {
                std::array<char,std::numeric_limits<std::int64_t>::digits10+2> buffer;
                auto const converted=std::to_chars(buffer.data(),buffer.data()+buffer.size(),Op.integer);
                if(converted.ec!=std::errc{})throw "ctdb SQL: integer literal formatting failed";
                return std::string(buffer.data(),converted.ptr);
            }());
            return std::string_view(bytes);
        } else return static_cast<T>(Op.integer);
    }
    template<std::size_t N> static consteval std::size_t row_capacity() {
        if constexpr (ast.operation==kind::values) return std::min(N,ast.row_count);
        else return source::query_type::template output_capacity_for_base<Base::size>(N);
    }
    template<class Plan,std::size_t N> static consteval std::size_t tracking_capacity() {
        return Plan::tables[table_index] ? row_capacity<N>() : 0;
    }
    template<std::size_t N> struct workspace {
        rowset<row_type, row_capacity<N>()> pending;
        [[no_unique_address]] rowset<result_type, ast.has_returning ? row_capacity<N>() : 0> output;
        [[no_unique_address]] std::array<typename source::query_type::workspace_type,
            source::query_type::scratch_capacity(N)> scratch{};
    };
    // Stage each target once. RETURNING owns only the selected result bytes,
    // while both target/source views are still valid and before mutation begins.
    static status stage_candidate(auto& engine,row_type const& old,source_row_type const* source_row,
                                  auto const& params,auto& work,auto& touched) {
        auto row=old;status result;
        retained_values retained;
        if constexpr(ast.operation==kind::insert_select)result=generate_insert_defaults<true>(engine,row);
        if constexpr(ast.operation==kind::update)result=assign(engine,assignment_context{old,params,retained,nullptr,source_row},row);
        if(!result)return result;
        if(auto normalized=ctdb::detail::row_codec<row_type>::normalize_temporal(row);!normalized)return normalized;
        if constexpr(ast.has_source) {
            auto const key=static_cast<std::uint64_t>(old.[:ctdb::detail::key_member<row_type>():]);
            // SET/defaults still evaluate for later matches; RETURNING does not.
            if(touched.template affected_here<table_index>(key)) {
                if constexpr(ast.operation==kind::update)return ctdb::detail::row_codec<row_type>::validate(row);
                else return {};
            }
            result=touched.template touch<table_index>(key);
            if(!result)return result;
        }
        result=work.pending.push(row);
        if(!result)return result;
        if constexpr(source_returning) {
            single_row<row_type> target{row};single_row<source_row_type> matched{*source_row};
            auto const executed=returning::run(sql::bind<returning_catalog>(target,matched),params,
                [&](auto const& output){if(result)result=work.output.push(output);},{});
            if(!executed)return executed;
        }
        return result;
    }
    template<class View,class Engine,class Params,class Work,class Touched>
    static status stage_rows(View const& view,Engine& engine,Params const& params,Work& work,Touched& touched) {
        status result;
        if constexpr (ast.operation == kind::values) {
            template for (constexpr auto r : std::views::iota(std::size_t{0}, ast.row_count)) {
                if (result) {
                    row_type row{};
                    retained_cells<r> retained;
                    assignment_context context{row,params,retained};
                    template for (constexpr auto c : std::views::iota(std::size_t{0}, ast.column_count)) {
                        constexpr auto m = field<row_type>(ast.columns[c]);
                        using Field = [:std::meta::type_of(m):];
                        constexpr auto cell=ast.cells[r*ast.column_count+c];
                        if constexpr (cell.kind==operand_kind::default_value || overrides_user_value(m)) {
                            if (result) result=generate<m>(engine,row);
                        } else if constexpr(cell.kind==operand_kind::expression) {
                            if(result)result=scalar_fragment<cell>::assign(context,row.[:m:]);
                        } else if(result)result=assign_value<Field,cell,m>(row,params,row.[:m:]);
                    }
                    if (result) result=generate_insert_defaults<false>(engine,row);
                    if (result) result=ctdb::detail::row_codec<row_type>::normalize_temporal(row);
                    if (result) result = work.pending.push(row);
                }
            }
        } else {
            auto const executed = source::run(source_view(view), params, stopping_sink{[&](auto const& input) {
                row_type old{};
                template for (constexpr auto i : std::views::iota(std::size_t{0}, source_width)) {
                    constexpr auto target = ast.operation == kind::insert_select ? field<row_type>(ast.columns[i]) : member_at<row_type>(i);
                    if(result)result=assign_checked(old.[:target:],input.[:member_at<std::remove_cvref_t<decltype(input)>>(i):]);
                }
                if(!result)return false;
                if constexpr(captures_source) {
                    source_row_type source_row{};
                    template for(constexpr auto i:std::views::iota(std::size_t{},ctdb::detail::members<source_row_type>().size()))
                        source_row.[:member_at<source_row_type>(i):]=input.[:member_at<std::remove_cvref_t<decltype(input)>>(source_width+i):];
                    result=stage_candidate(engine,old,&source_row,params,work,touched);
                } else result=stage_candidate(engine,old,nullptr,params,work,touched);
                return bool(result);
            }}, work.scratch);
            if (!executed) return executed;
        }
        return result;
    }
    template<class Engine,class Params,class Work,class Touched>
    static std::expected<bool,error> apply_conflict(Engine& engine,Params const& params,row_type const& row,
        Work& work,Touched& touched,std::size_t& applied) {
        status result;
        if constexpr (ast.conflict_nothing || ast.conflict_update) {
            const auto& table = engine.template get_table<table_name>();
            using Table = std::remove_cvref_t<decltype(table)>;
            result = Table::validate_record(row);
            if (!result) return std::unexpected(result.error());
            result=Base::template validate_checks<table_index>(row);
            if(!result)return std::unexpected(result.error());
            // Probe read-your-writes state, including earlier input rows.
            // Skipped rows do not run FK insertion checks or enter RETURNING.
            auto const lookup=[&]<std::size_t... I>(std::index_sequence<I...>) {
                return table.template conflicting_key<field<row_type>(ast.conflict_columns[I])...>(row);
            }(std::make_index_sequence<ast.conflict_count>{});
            if(!lookup) {result=std::unexpected(lookup.error());return std::unexpected(result.error());}
            auto const conflict=*lookup;
            if constexpr (ast.conflict_nothing) {
                if (conflict) return true;
            } else {
                row_type old{};
                if (conflict) {
                    auto const existing_key=*conflict;
                    table.with_key(existing_key,[&](auto const& existing){old=existing;});
                    if (touched.template affected_here<table_index>(static_cast<std::uint64_t>(existing_key))) {
                        result = std::unexpected(error::cardinality_violation); return std::unexpected(result.error());
                    }
                    auto const matched=filter::matches(old,row,params);
                    if (!matched) { result=std::unexpected(matched.error()); return std::unexpected(result.error()); }
                    if (!*matched) return true;
                    auto updated = old;
                    retained_values retained;
                    result = assign(engine,assignment_context{old,params,retained,&row},updated);
                    if (!result) return std::unexpected(result.error());
                    if(auto normalized=ctdb::detail::row_codec<row_type>::normalize_temporal(updated);!normalized)
                        return std::unexpected(normalized.error());
                    // Own old/excluded text before replacement can overwrite its source.
                    rowset<row_type, 1> staged;
                    result = staged.push(updated);
                    if (!result) return std::unexpected(result.error());
                    result = touched.template touch<table_index>(static_cast<std::uint64_t>(existing_key));
                    if (!result) return std::unexpected(result.error());
                    result = engine.template replace<table_name>(existing_key, staged.at(0));
                    if (!result) return std::unexpected(result.error());
                    work.pending.data[applied++] = staged.data[0];
                    return true;
                }
            }
        }
        return false;
    }
    template<class Engine,class Params,class Work,class Touched>
    static status apply_rows(Engine& engine,Params const& params,Work& work,Touched& touched) {
        status result;
        std::size_t applied{};
        for (const auto i : std::views::iota(std::size_t{0}, work.pending.size())) {
            const auto row = work.pending.at(i);
            const auto key=[&] {
                if constexpr(ctdb::detail::keyed<row_type>)return row.[:ctdb::detail::key_member<row_type>():];
                else return std::uint64_t{};
            }();
            if constexpr(ast.conflict_nothing || ast.conflict_update) {
                auto const handled=apply_conflict(engine,params,row,work,touched,applied);
                if(!handled)return std::unexpected(handled.error());
                if(*handled)continue;
            }
            if constexpr(ctdb::detail::keyed<row_type>) {
                result = touched.template touch<table_index>(static_cast<std::uint64_t>(key));
                if (!result) break;
            }
            if constexpr (ast.operation == kind::erase) result = engine.template erase<table_name>(key);
            else if constexpr (ast.operation == kind::update) result = engine.template replace<table_name>(key, row);
            else result = engine.template insert<table_name>(row);
            if (!result) break;
            if constexpr (ast.conflict_nothing || ast.conflict_update) {
                // Compact owned records, never borrowed views, after each success.
                if constexpr (decltype(work.pending.data)::capacity()>1)
                    if (applied != i) work.pending.data[applied] = work.pending.data[i];
                ++applied;
            }
        }
        if constexpr (ast.conflict_nothing || ast.conflict_update)
            while (work.pending.size()>applied) work.pending.data.pop_back();
        if (!result) return result;
        return result;
    }
    template<class Params,class Work>static status collect_returning(Params const& params,Work& work) {
        status result;
        if constexpr (ast.has_returning && !source_returning) {
            auto executed=returning::run(sql::bind<returning_catalog>(work.pending),params,stopping_sink{[&](auto const& row) {
                result=work.output.push(row);return bool(result);
            }},{});
            if(!executed)return executed;
        }
        return result;
    }
    template<class View,class Engine,class Params,class Work,class Touched>
    static status run(View const& view,Engine& engine,Params const& params,Work& work,Touched& touched) {
        work.pending.clear();
        work.output.clear();
        if(auto const staged=stage_rows(view,engine,params,work,touched);!staged)return staged;
        if(auto const applied=apply_rows(engine,params,work,touched);!applied)return applied;
        return collect_returning(params,work);
    }

};
template<fixed_string SQL, class Catalog, class Base, std::size_t I = 0,
         bool Last = (I + 1 == program_descriptor<SQL>::value.count)> struct chain;
template<fixed_string SQL, class Catalog, class Base, std::size_t I>
struct chain<SQL, Catalog, Base, I, true> {
    static constexpr auto& program = program_descriptor<SQL>::value;
    static constexpr auto slice = program.steps[I].sql;
    using part = component<fixed<make_text(SQL.view().substr(slice.begin, slice.end - slice.begin))>(), Catalog, Base>;
    using result_type = typename part::result_type;
    static consteval auto parameter_types() { return part::parameter_types(); }
    template<class Plan,std::size_t N> static consteval auto tracking_capacity() { return part::template tracking_capacity<Plan,N>(); }
    template<std::size_t N> struct workspace { typename part::template workspace<N> current; };
    template<class V, class E, class P, class W, class T>
    static status run(V const& view, E& engine, P const& params, W& work, T& touched) { touched.set_stage(I); return part::run(view, engine, params, work.current, touched); }
    static auto const& output(auto const& work) { return work.current.output; }
};
template<fixed_string SQL, class Catalog, class Base, std::size_t I>
struct chain<SQL, Catalog, Base, I, false> {
    static constexpr auto& program = program_descriptor<SQL>::value;
    static constexpr auto slice = program.steps[I].sql;
    using part = component<fixed<make_text(SQL.view().substr(slice.begin, slice.end - slice.begin))>(), Catalog, Base>;
    static_assert([] consteval {
        if constexpr (requires { part::ast; }) return part::ast.has_returning;
        else return true;
    }(), "ctdb SQL: data-modifying CTE requires RETURNING in this subset");
    using cte_row=std::conditional_t<program.steps[I].column_count==0,typename part::result_type,
        typename cte_columns<typename part::result_type,program.steps[I]>::row_type>;
    using extended = extended_catalog<Catalog, cte_row, program.steps[I].identifier,true>;
    using next = chain<SQL, extended, Base, I + 1>;
    using result_type = typename next::result_type;
    static consteval auto parameter_types() { return merge(part::parameter_types(), next::parameter_types()); }
    template<class Plan,std::size_t N> static consteval auto tracking_capacity() {
        return part::template tracking_capacity<Plan,N>()+next::template tracking_capacity<Plan,N>();
    }
    template<std::size_t N> struct workspace { typename part::template workspace<N> current; typename next::template workspace<N> rest; };
    template<class V, class E, class P, class W, class T>
    static status run(V const& view, E& engine, P const& params, W& work, T& touched) {
        touched.set_stage(I);
        if (auto result = part::run(view, engine, params, work.current, touched); !result) return result;
        if constexpr(program.steps[I].column_count!=0) {
            renamed_cte<std::remove_cvref_t<decltype(work.current.output)>,program.steps[I]> renamed{work.current.output};
            return next::run(append_view<extended>(view,renamed),engine,params,work.rest,touched);
        } else return next::run(append_view<extended>(view, work.current.output), engine, params, work.rest, touched);
    }
    static auto const& output(auto const& work) { return next::output(work.rest); }
};
} // namespace mutation_detail

// Executes one SQL statement as one durable transaction. No runtime SQL parsing.
template<fixed_string SQL, class Catalog> struct statement {
    using catalog_type = Catalog;
    using pipeline = mutation_detail::chain<SQL, Catalog, Catalog>;
    using result_type = typename pipeline::result_type;
    static constexpr std::string_view sql_text = SQL.view();
    static constexpr auto parameter_types = pipeline::parameter_types();
    using signature=detail::parameter_record<parameter_types>;
    using parameters=typename signature::parameters;
    static constexpr auto parameter_count=signature::parameter_count;
    template<std::size_t Rows> struct workspace {
        static_assert(Rows > 0);
        typename pipeline::template workspace<Rows> stages;
        using tracking=mutation_detail::tracking_plan<SQL,Catalog>;
        [[no_unique_address]] mutation_detail::tracked_rows<tracking,pipeline::template tracking_capacity<tracking,Rows>()> touched;
    };
    template<std::size_t Bytes, std::size_t... Capacities, std::size_t Rows, class Visitor>
    [[nodiscard]] statement_status execute(ctdb::transactional_database<Catalog, Bytes, Capacities...>& engine,
                                           parameters params, workspace<Rows>& work, Visitor&& visitor) const {
        auto begun = engine.begin();
        if (!begun) return std::unexpected(statement_error{.storage = begun.error()});
        work.touched.clear();
        auto executed = pipeline::run(engine.committed_view(), engine, params, work.stages, work.touched);
        if (!executed) {
            auto rolled_back = engine.rollback();
            if (!rolled_back) return std::unexpected(statement_error{.record = executed.error(), .storage = rolled_back.error()});
            return std::unexpected(statement_error{.record = executed.error()});
        }
        auto committed = engine.commit();
        if (!committed) return std::unexpected(statement_error{.storage = committed.error()});
        pipeline::output(work.stages).for_each(std::forward<Visitor>(visitor));
        return {};
    }
};
template<fixed_string SQL,class Catalog>
using copy_from=statement<detail::fixed<detail::lower_copy<SQL>()>(),Catalog>;
} // namespace ctdb::sql
