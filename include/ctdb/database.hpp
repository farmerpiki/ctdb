#pragma once
#include <ctdb/sequence.hpp>

namespace ctdb {
namespace detail {
// Engine adapters share a private access seam, rather than declaring higher
// layers in this module. Protected operations remain unavailable to applications.
class database_engine {
protected:
    static decltype(auto) database_tables(auto& db) noexcept {return (db.storage_.tables);}
    static decltype(auto) database_sequences(auto& db) noexcept {return (db.sequences_);}
    static bool database_readers(auto const& db) noexcept {return db.has_readers();}
    template<std::size_t Index> static bool database_references(auto const& db,auto const& row) noexcept {
        return db.template references_exist<Index>(row);
    }
    template<sql::fixed_string Name,class Database> static consteval auto database_index() {
        return Database::template index<Name>();
    }
};
template<class Schema, std::size_t Index> struct database_row {
    using type = [:Schema::row(Index):];
};
template<class Schema, class Sequence, std::size_t... Capacities> struct database_storage;
template<class Schema, std::size_t... I, std::size_t... Capacities>
struct database_storage<Schema, std::index_sequence<I...>, Capacities...> {
    std::tuple<table<typename database_row<Schema, I>::type, Capacities>...> tables;
};
struct foreign_key_binding {
    std::size_t source_table{},target_table{},group{},size{};
    std::array<std::size_t,sql::detail::max_columns> source{},target{};
    bool match_full{},primary{};
};
template<class Schema> consteval auto foreign_keys() {
    std::vector<foreign_key_binding> result;
    for(std::size_t source=0;source<Schema::size;++source) {
        auto const fields=std::meta::nonstatic_data_members_of(Schema::row(source),std::meta::access_context::current());
        for(auto field:fields)for(auto annotation:std::meta::annotations_of_with_type(field,^^sql::references)) {
            auto const reference=std::meta::extract<sql::references>(annotation);
            std::size_t target=Schema::size;
            for(std::size_t i=0;i<Schema::size;++i)
                if(Schema::names[i]==reference.table.view()) {target=i;break;}
            if(target==Schema::size)throw "ctdb: foreign key references unknown table";
            auto const target_fields=std::meta::nonstatic_data_members_of(Schema::row(target),std::meta::access_context::current());
            std::meta::info target_field;
            for(auto candidate:target_fields)
                if(reference.column.size?sql::column_name_of(candidate)==reference.column.view():
                   !std::meta::annotations_of_with_type(candidate,^^primary_key).empty()) {target_field=candidate;break;}
            if(target_field==std::meta::info{})throw "ctdb: foreign key references unknown column";
            if(scalar_type(std::meta::type_of(field))!=scalar_type(std::meta::type_of(target_field)))
                throw "ctdb: foreign key types must match exactly";
            auto found=std::ranges::find_if(result,[&](auto const& key){
                return reference.group!=sql::detail::max_columns && key.source_table==source && key.group==reference.group;
            });
            if(found==result.end()) {
                result.push_back({.source_table=source,.target_table=target,.group=reference.group,.match_full=reference.match_full});
                found=std::prev(result.end());
            }
            if(found->target_table!=target || found->match_full!=reference.match_full)
                throw "ctdb: inconsistent foreign key annotations";
            auto const source_index=static_cast<std::size_t>(std::ranges::find(fields,field)-fields.begin());
            auto const target_index=static_cast<std::size_t>(std::ranges::find(target_fields,target_field)-target_fields.begin());
            if(found->size==found->source.size() ||
               std::ranges::contains(std::span(found->source).first(found->size),source_index) ||
               std::ranges::contains(std::span(found->target).first(found->size),target_index))
                throw "ctdb: repeated foreign key column";
            found->source[found->size]=source_index;found->target[found->size++]=target_index;
        }
    }
    for(auto& key:result) {
        auto const fields=std::meta::nonstatic_data_members_of(Schema::row(key.target_table),std::meta::access_context::current());
        key.primary=key.size==1 && !std::meta::annotations_of_with_type(fields[key.target[0]],^^primary_key).empty();
        bool unique=key.primary;
        for(auto const& definition:unique_definitions(Schema::row(key.target_table)))
            if(definition.fields.size()==key.size && std::ranges::all_of(std::span(key.target).first(key.size),
                [&](auto field){return std::ranges::contains(definition.fields,fields[field]);}))unique=true;
        if(!unique)throw "ctdb: foreign key target must be a complete primary or unique key";
    }
    return result;
}
template<class Schema> consteval auto database_member(std::size_t table, std::size_t column) {
    return std::meta::nonstatic_data_members_of(Schema::row(table), std::meta::access_context::current())[column];
}
} // namespace detail

// Own all related tables so mutations cannot bypass constraints through normal APIs.
// No transactions, cascades or concurrency: every call is one checked record mutation.
template<class Schema, std::size_t... Capacities> class database {
    friend class detail::database_engine;
    static_assert(sizeof...(Capacities) == Schema::size, "ctdb: one capacity per catalog table is required");
    detail::database_storage<Schema, std::make_index_sequence<Schema::size>, Capacities...> storage_;
    detail::sequence_bank<Schema> sequences_;
    static constexpr auto foreign_keys = std::define_static_array(detail::foreign_keys<Schema>());
    template<sql::fixed_string Name> static consteval auto index() {
        for (std::size_t i = 0; i < Schema::size; ++i) if (Schema::names[i] == Name.view()) return i;
        throw "ctdb: unknown database table name";
    }
    bool has_readers() const noexcept {
        return std::apply([](auto const&... tables) { return (tables.has_readers() || ...); }, storage_.tables);
    }
    template<std::size_t Index> static constexpr bool constrained_record=
        Schema::template has_enforced_checks<Index> ||
        std::ranges::any_of(foreign_keys,[](auto const& key){return key.source_table==Index || key.target_table==Index;});
    // Constraints inspect the same assignment-normalized values that storage owns.
    template<std::size_t Index,class Row,class Action> static status with_record(Row const& row,Action&& action) noexcept {
        if constexpr(!constrained_record<Index>)return action(row);
        else {
            using codec=detail::row_codec<Row>;
            if(auto valid=codec::validate(row);!valid)return valid;
            auto checked=[&](auto const& value)->status {
                if(auto valid=Schema::template validate_checks<Index>(value);!valid)return valid;
                return action(value);
            };
            if constexpr(codec::normalizes_assignment) {
                [[indeterminate]] auto normalized=codec::encode(row);
                return checked(codec::view(normalized));
            } else return checked(row);
        }
    }
    template<auto Reference,class Source,class Target> static bool reference_matches(Source const& source,Target const& target) noexcept {
        template for(constexpr auto i:std::views::iota(std::size_t{},Reference.size)) {
            auto const& a=source.[:detail::database_member<Schema>(Reference.source_table,Reference.source[i]):];
            auto const& b=target.[:detail::database_member<Schema>(Reference.target_table,Reference.target[i]):];
            if(!detail::present(a) || !detail::present(b) || detail::unbox(a)!=detail::unbox(b))return false;
        }
        return true;
    }
    template<auto Reference,class Row,class Action,std::size_t... I>
    bool with_referenced(Row const& row,Action&& action,std::index_sequence<I...>) const noexcept {
        auto const& table=std::get<Reference.target_table>(storage_.tables);
        if constexpr(Reference.primary)return table.with_key(detail::unbox(row.[:detail::database_member<Schema>(Reference.source_table,Reference.source[0]):]),std::forward<Action>(action));
        else {
            using Target=typename detail::database_row<Schema,Reference.target_table>::type;
            Target probe{};
            ((probe.[:detail::database_member<Schema>(Reference.target_table,Reference.target[I]):]=detail::unbox(row.[:detail::database_member<Schema>(Reference.source_table,Reference.source[I]):])),...);
            return table.template with_unique<detail::database_member<Schema>(Reference.target_table,Reference.target[I])...>(probe,std::forward<Action>(action));
        }
    }
    template<std::size_t Index,class Row> bool references_exist(Row const& row,[[maybe_unused]] bool replacing=false) const noexcept {
        template for(constexpr auto reference:foreign_keys) {
            if constexpr(reference.source_table==Index) {
                std::size_t present{};
                template for(constexpr auto i:std::views::iota(std::size_t{},reference.size))
                    present+=detail::present(row.[:detail::database_member<Schema>(reference.source_table,reference.source[i]):]);
                if(present!=reference.size) {
                    if constexpr(reference.match_full)if(present!=0)return false;
                } else {
                    bool found=false;
                    if constexpr(reference.target_table==Index)found=reference_matches<reference>(row,row);
                    if(!found)with_referenced<reference>(row,[&](auto const& target) {
                        if constexpr(reference.target_table==Index && detail::keyed<Row>) {
                            // The old self row will disappear on replacement. Only
                            // the candidate above can satisfy its new self reference.
                            if(replacing && target.[:detail::key_member<Row>():]==row.[:detail::key_member<Row>():])return;
                        }
                        found=true;
                    },std::make_index_sequence<reference.size>{});
                    if(!found)return false;
                }
            }
        }
        return true;
    }
    template<std::size_t Index,class Row> bool is_referenced(Row const& old,Row const* replacement=nullptr) const noexcept {
        template for(constexpr auto reference:foreign_keys) {
            if constexpr(reference.target_table==Index) {
                bool changed=replacement==nullptr;
                if(replacement) {
                    template for(constexpr auto i:std::views::iota(std::size_t{},reference.size))
                        changed=changed || old.[:detail::database_member<Schema>(reference.target_table,reference.target[i]):]!=replacement->[:detail::database_member<Schema>(reference.target_table,reference.target[i]):];
                }
                if(changed) {
                    auto const unreferenced=std::get<reference.source_table>(storage_.tables).for_each_while([&](auto const& source) {
                        if constexpr(reference.source_table==Index)
                            if(source.[:detail::key_member<Row>():]==old.[:detail::key_member<Row>():])return true;
                        return !reference_matches<reference>(source,old);
                    });
                    if(!unreferenced)return true;
                }
            }
        }
        return false;
    }

public:
    template<sql::fixed_string Name> using row_type = typename detail::database_row<Schema, index<Name>()>::type;
    template<sql::fixed_string Name> using key_type = detail::key_type<row_type<Name>>;
    template<sql::fixed_string Table, sql::fixed_string Column> using sequence_type = [:detail::sequence_bank<Schema>::template value_type<Table,Column>():];
    template<sql::fixed_string Table, sql::fixed_string Column>
    [[nodiscard]] std::expected<sequence_type<Table,Column>,error> nextval() noexcept {
        constexpr auto i=detail::sequence_bank<Schema>::template index<Table,Column>();
        auto& state=sequences_.states[i];
        if (state.exhausted) return std::unexpected(error::sequence_exhausted);
        const auto value=state.consume(sequences_.definitions[i]); state.high=value; state.called=true;
        return static_cast<sequence_type<Table,Column>>(value);
    }
    template<sql::fixed_string Table, sql::fixed_string Column>
    [[nodiscard]] status setval(sequence_type<Table,Column> value, bool called=true) noexcept {
        constexpr auto i=detail::sequence_bank<Schema>::template index<Table,Column>();
        if (!sequences_.states[i].restore(sequences_.definitions[i],static_cast<std::uint64_t>(value),called)) return std::unexpected(error::sequence_exhausted);
        return {};
    }
    template<sql::fixed_string Table, sql::fixed_string Column>
    [[nodiscard]] auto sequence_position() const noexcept {
        constexpr auto i=detail::sequence_bank<Schema>::template index<Table,Column>();
        const auto& state=sequences_.states[i];
        return ctdb::sequence_position<sequence_type<Table,Column>>{static_cast<sequence_type<Table,Column>>(state.high),state.called};
    }
    database() = default;
    database(database const&) = delete;
    database& operator=(database const&) = delete;
    database(database&&) = delete;
    database& operator=(database&&) = delete;

    auto view() const & {
        return std::apply([](auto const&... tables) { return sql::bind<Schema>(tables...); }, storage_.tables);
    }
    auto view() const && = delete;
    template<sql::fixed_string Name> auto const& get_table() const & { return std::get<index<Name>()>(storage_.tables); }
    template<sql::fixed_string Name> auto const& get_table() const && = delete;

    template<sql::fixed_string Name> [[nodiscard]] status insert(row_type<Name> const& row) noexcept {
        if (has_readers()) return std::unexpected(error::readers_active);
        return with_record<index<Name>()>(row,[&](auto const& value)->status {
            if(!references_exist<index<Name>()>(value))return std::unexpected(error::foreign_key_violation);
            return std::get<index<Name>()>(storage_.tables).insert(value);
        });
    }
    template<sql::fixed_string Name>
    [[nodiscard]] status replace(key_type<Name> key, row_type<Name> const& row) noexcept requires(detail::keyed<row_type<Name>>) {
        if (has_readers()) return std::unexpected(error::readers_active);
        auto& table = std::get<index<Name>()>(storage_.tables);
        if constexpr(!constrained_record<index<Name>()>)return table.replace(key,row);
        row_type<Name> previous{};
        if (!table.with_key(key,[&](auto const& old){previous=old;})) return std::unexpected(error::not_found);
        if (row.[:detail::key_member<row_type<Name>>():] != key) return std::unexpected(error::key_change);
        return with_record<index<Name>()>(row,[&](auto const& value)->status {
            if(!references_exist<index<Name>()>(value,true))return std::unexpected(error::foreign_key_violation);
            if(is_referenced<index<Name>()>(previous,&value))return std::unexpected(error::referenced_row);
            return table.replace(key,value);
        });
    }
    template<sql::fixed_string Name> [[nodiscard]] status erase(key_type<Name> key) noexcept requires(detail::keyed<row_type<Name>>) {
        if (has_readers()) return std::unexpected(error::readers_active);
        auto& table = std::get<index<Name>()>(storage_.tables);
        bool referenced=false;
        if (!table.with_key(key,[&](auto const& old){referenced=is_referenced<index<Name>()>(old);}))
            return std::unexpected(error::not_found);
        if (referenced) return std::unexpected(error::referenced_row);
        return table.erase(key);
    }
};
} // namespace ctdb
