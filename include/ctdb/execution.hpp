#pragma once
#include <ctdb/ctdb.hpp>
#include <algorithm>
#include <concepts>
#include <functional>
#include <limits>
#include <tuple>
#include <type_traits>
#include <utility>

namespace ctdb::execution {
// Borrowed row headers may be temporary. Traverse within callbacks rather than
// manufacturing iterators whose dereference could outlive a header's storage.
struct strategy_interface {
    template<class Self,class Visitor>
    constexpr void for_each(this Self const& self,Visitor&& visitor) {
        self.for_each_while([&](auto const& row) {std::invoke(visitor,row);return true;});
    }
};
struct adaptor_interface {};
template<class T> concept adaptor=std::derived_from<std::remove_cvref_t<T>,adaptor_interface>;
enum class access_kind {scan,primary_key,unique_key,choice};
inline constexpr auto unbounded=std::numeric_limits<std::size_t>::max();
namespace detail {
struct accept_row {
    template<class Row> constexpr bool operator()(Row const&) const {return true;}
};
struct read_action {constexpr void operator()() const {}};
}
template<class T> concept row_source=requires(T const& source) {
    typename T::row_type;
    {source.for_each_while(detail::accept_row{})}->std::same_as<bool>;
    source.read_scope(detail::read_action{});
};

template<class T> concept strategy=std::derived_from<std::remove_cvref_t<T>,strategy_interface>
    && row_source<std::remove_cvref_t<T>> && requires {
        typename std::integral_constant<access_kind,std::remove_cvref_t<T>::access>;
        typename std::integral_constant<std::size_t,std::remove_cvref_t<T>::max_rows>;
    };
template<class Operation,class Source> concept strategy_adaptor_for=std::invocable<Operation,Source>
    && strategy<std::invoke_result_t<Operation,Source>>;

template<strategy Source,adaptor Adaptor> requires strategy_adaptor_for<Adaptor,Source>
constexpr auto operator|(Source&& source,Adaptor&& operation) {
    return std::invoke(std::forward<Adaptor>(operation),std::forward<Source>(source));
}
template<adaptor Left,adaptor Right> struct composed_adaptor:adaptor_interface {
    [[no_unique_address]] Left left;
    [[no_unique_address]] Right right;
    constexpr composed_adaptor(Left l,Right r):left(std::move(l)),right(std::move(r)) {}
    template<class Self,strategy Source>
    constexpr auto operator()(this Self&& self,Source&& source)
        requires requires {std::forward<Source>(source) | std::forward_like<Self>(self.left) | std::forward_like<Self>(self.right);} {
        return std::forward<Source>(source) | std::forward_like<Self>(self.left) | std::forward_like<Self>(self.right);
    }
};
template<adaptor Left,adaptor Right> constexpr auto operator|(Left&& left,Right&& right) {
    return composed_adaptor<std::remove_cvref_t<Left>,std::remove_cvref_t<Right>>{
        std::forward<Left>(left),std::forward<Right>(right)};
}

template<row_source Table> struct scan_strategy:strategy_interface {
    using row_type=typename Table::row_type;
    using table_type=Table;
    static constexpr auto access=access_kind::scan;
    static constexpr std::size_t max_rows=[] consteval {
        if constexpr(requires {typename std::integral_constant<std::size_t,Table::max_rows>;})return Table::max_rows;
        else if constexpr(requires {typename std::integral_constant<std::size_t,Table::capacity>;})return Table::capacity;
        else return unbounded;
    }();
    Table const& table;
    constexpr explicit scan_strategy(Table const& value):table(value) {}
    scan_strategy(Table const&&)=delete;
    template<class Visitor> constexpr bool for_each_while(Visitor&& visitor) const {
        return table.for_each_while(std::forward<Visitor>(visitor));
    }
    template<class Function> constexpr void read_scope(Function&& function) const {
        table.read_scope(std::forward<Function>(function));
    }
};
template<row_source Table> constexpr auto scan(Table const& table) {return scan_strategy<Table>{table};}
template<class Table> auto scan(Table const&&)=delete;

template<class Source> concept root_scan=strategy<Source> && requires {typename std::remove_cvref_t<Source>::table_type;}
    && std::same_as<std::remove_cvref_t<Source>,scan_strategy<typename std::remove_cvref_t<Source>::table_type>>;
template<class Table,class Key> concept key_lookup_source=row_source<Table>
    && requires {typename Table::key_type;}
    && std::same_as<Key,typename Table::key_type>
    && requires(Table const& table,Key const& key) {table.with_key(key,detail::accept_row{});};
template<class Table,class Probe,std::meta::info... Fields> concept unique_lookup_source=row_source<Table>
    && ctdb::detail::complete_unique_key<typename Table::row_type,Fields...>()
    && requires(Table const& table,Probe const& probe) {table.template with_unique<Fields...>(probe,detail::accept_row{});};

// The same delegation/pinning seam is shared by every unary strategy.
template<strategy Source> struct unary_strategy:strategy_interface {
    using row_type=typename Source::row_type;
    using input_strategy=Source;
    static constexpr auto access=Source::access;
    static constexpr auto max_rows=Source::max_rows;
    [[no_unique_address]] Source source;
    constexpr explicit unary_strategy(Source value):source(std::move(value)) {}
    template<class Function> constexpr void read_scope(Function&& function) const {
        source.read_scope(std::forward<Function>(function));
    }
};
template<strategy Source,class Predicate> struct filter_strategy:unary_strategy<Source> {
    [[no_unique_address]] Predicate predicate;
    constexpr filter_strategy(Source source,Predicate test):unary_strategy<Source>(std::move(source)),predicate(std::move(test)) {}
    template<class Visitor> constexpr bool for_each_while(Visitor&& visitor) const {
        return this->source.for_each_while([&](auto const& row) {
            if(!std::invoke(predicate,row))return true;
            return bool(std::invoke(visitor,row));
        });
    }
};
template<strategy Source,class Function> struct transform_strategy:unary_strategy<Source> {
    using row_type=std::remove_cvref_t<std::invoke_result_t<Function const&,typename Source::row_type const&>>;
    [[no_unique_address]] Function function;
    constexpr transform_strategy(Source source,Function fn):unary_strategy<Source>(std::move(source)),function(std::move(fn)) {}
    template<class Visitor> constexpr bool for_each_while(Visitor&& visitor) const {
        return this->source.for_each_while([&](auto const& row) {
            // References stay references; prvalues live through the callback.
            auto&& output=std::invoke(function,row);
            return bool(std::invoke(visitor,std::as_const(output)));
        });
    }
};
template<strategy Source,bool Take> struct count_strategy:unary_strategy<Source> {
    std::uint64_t count;
    constexpr count_strategy(Source source,std::uint64_t value):unary_strategy<Source>(std::move(source)),count(value) {}
    template<class Visitor> constexpr bool for_each_while(Visitor&& visitor) const {
        auto remaining=count;
        if constexpr(Take) {
            if(!remaining)return true;
            bool stopped=false;
            auto const completed=this->source.for_each_while([&](auto const& row) {
                if(!std::invoke(visitor,row)) {stopped=true;return false;}
                return --remaining!=0;
            });
            // Reaching this strategy's bound is successful exhaustion. Only a
            // consumer's stop (or an upstream stop) returns false.
            return !stopped && (completed || remaining==0);
        } else return this->source.for_each_while([&](auto const& row) {
            if(remaining) {--remaining;return true;}
            return bool(std::invoke(visitor,row));
        });
    }
};
template<strategy Source> struct guarded_strategy:unary_strategy<Source> {
    bool enabled;
    constexpr guarded_strategy(Source source,bool value):unary_strategy<Source>(std::move(source)),enabled(value) {}
    template<class Visitor> constexpr bool for_each_while(Visitor&& visitor) const {
        return !enabled || this->source.for_each_while(std::forward<Visitor>(visitor));
    }
};

template<class Function,bool Transform> struct function_adaptor:adaptor_interface {
    [[no_unique_address]] Function function;
    constexpr explicit function_adaptor(Function fn):function(std::move(fn)) {}
    template<class Self,strategy Source>
    constexpr auto operator()(this Self&& self,Source&& source)
        requires std::constructible_from<std::remove_cvref_t<Source>,Source>
            && std::constructible_from<Function,decltype(std::forward_like<Self>(self.function))>
            && std::invocable<Function const&,typename std::remove_cvref_t<Source>::row_type const&>
            && (Transform ? !std::is_void_v<std::invoke_result_t<Function const&,typename std::remove_cvref_t<Source>::row_type const&>>
                          : std::predicate<Function const&,typename std::remove_cvref_t<Source>::row_type const&>) {
        using Input=std::remove_cvref_t<Source>;
        if constexpr(Transform)return transform_strategy<Input,Function>{std::forward<Source>(source),std::forward_like<Self>(self.function)};
        else return filter_strategy<Input,Function>{std::forward<Source>(source),std::forward_like<Self>(self.function)};
    }
};
template<class Function> constexpr auto filter(Function function) {return function_adaptor<Function,false>{std::move(function)};}
template<class Function> constexpr auto transform(Function function) {return function_adaptor<Function,true>{std::move(function)};}
template<bool Take> struct count_adaptor:adaptor_interface {
    std::uint64_t count;
    constexpr explicit count_adaptor(std::uint64_t value):count(value) {}
    template<strategy Source> requires std::constructible_from<std::remove_cvref_t<Source>,Source>
    constexpr auto operator()(Source&& source) const {
        return count_strategy<std::remove_cvref_t<Source>,Take>{std::forward<Source>(source),count};
    }
};
constexpr auto take(std::uint64_t count) {return count_adaptor<true>{count};}
constexpr auto drop(std::uint64_t count) {return count_adaptor<false>{count};}
struct when_adaptor:adaptor_interface {
    bool enabled;
    constexpr explicit when_adaptor(bool value):enabled(value) {}
    template<strategy Source> requires std::constructible_from<std::remove_cvref_t<Source>,Source>
    constexpr auto operator()(Source&& source) const {
        return guarded_strategy<std::remove_cvref_t<Source>>{std::forward<Source>(source),enabled};
    }
};
constexpr auto when(bool enabled) {return when_adaptor{enabled};}

// Access adaptors are candidate generators. Keep the residual predicate after
// prefer(..., full_scan), including when a materialized source has no index.
template<class Table,class Key> requires key_lookup_source<Table,Key>
struct key_strategy:unary_strategy<scan_strategy<Table>> {
    static constexpr auto access=access_kind::primary_key;
    static constexpr std::size_t max_rows=1;
    Key key;
    constexpr key_strategy(Table const& table,Key value):unary_strategy<scan_strategy<Table>>(scan(table)),key(std::move(value)) {}
    key_strategy(Table const&&,Key)=delete;
    template<class Visitor> constexpr bool for_each_while(Visitor&& visitor) const {
        bool completed=true;
        this->source.table.with_key(key,[&](auto const& row){completed=bool(std::invoke(visitor,row));});
        return completed;
    }
};
template<class Key> struct key_adaptor:adaptor_interface {
    Key key;
    constexpr explicit key_adaptor(Key value):key(std::move(value)) {}
    template<class Self,root_scan Source>
    constexpr auto operator()(this Self&& self,Source&& source)
        requires std::constructible_from<Key,decltype(std::forward_like<Self>(self.key))>
            && key_lookup_source<typename std::remove_cvref_t<Source>::table_type,Key> {
        using Table=typename std::remove_cvref_t<Source>::table_type;
        return key_strategy<Table,Key>{source.table,std::forward_like<Self>(self.key)};
    }
};
template<class Key> constexpr auto by_key(Key key) {return key_adaptor<Key>{std::move(key)};}

template<class Table,class Probe,std::meta::info... Fields> requires unique_lookup_source<Table,Probe,Fields...>
struct unique_strategy:unary_strategy<scan_strategy<Table>> {
    static constexpr auto access=access_kind::unique_key;
    static constexpr std::size_t max_rows=1;
    Probe probe;
    constexpr unique_strategy(Table const& table,Probe value):unary_strategy<scan_strategy<Table>>(scan(table)),probe(std::move(value)) {}
    unique_strategy(Table const&&,Probe)=delete;
    template<class Visitor> constexpr bool for_each_while(Visitor&& visitor) const {
        bool completed=true;
        this->source.table.template with_unique<Fields...>(probe,[&](auto const& row){completed=bool(std::invoke(visitor,row));});
        return completed;
    }
};
template<class Probe,std::meta::info... Fields> struct unique_adaptor:adaptor_interface {
    Probe probe;
    constexpr explicit unique_adaptor(Probe value):probe(std::move(value)) {}
    template<class Self,root_scan Source>
    constexpr auto operator()(this Self&& self,Source&& source)
        requires std::constructible_from<Probe,decltype(std::forward_like<Self>(self.probe))>
            && unique_lookup_source<typename std::remove_cvref_t<Source>::table_type,Probe,Fields...> {
        using Table=typename std::remove_cvref_t<Source>::table_type;
        return unique_strategy<Table,Probe,Fields...>{source.table,std::forward_like<Self>(self.probe)};
    }
};
template<std::meta::info... Fields,class Probe> constexpr auto by_unique(Probe probe) {
    return unique_adaptor<Probe,Fields...>{std::move(probe)};
}
struct full_scan_adaptor:adaptor_interface {
    template<root_scan Source> requires std::constructible_from<std::remove_cvref_t<Source>,Source>
    constexpr auto operator()(Source&& source) const {return std::forward<Source>(source);}
};
inline constexpr full_scan_adaptor full_scan{};

// Strategy generation composes too: applicability depends on the actual bound
// source type, not annotations alone. Ineligible branches are never instantiated.
template<adaptor... Rules> struct preferred_adaptor:adaptor_interface {
    [[no_unique_address]] std::tuple<Rules...> rules;
    constexpr explicit preferred_adaptor(Rules... values):rules(std::move(values)...) {}
    template<class Self,strategy Source>
    static consteval std::size_t selected() {
        template for(constexpr auto i:std::views::iota(std::size_t{},sizeof...(Rules)))
            if constexpr(strategy_adaptor_for<decltype(std::get<i>(std::declval<Self>().rules)),Source>)return i;
        return sizeof...(Rules);
    }
    template<class Self,strategy Source>
    constexpr auto operator()(this Self&& self,Source&& source)
        requires(selected<Self,Source>()<sizeof...(Rules)) {
        constexpr auto index=selected<Self,Source>();
        return std::forward<Source>(source) | std::get<index>(std::forward<Self>(self).rules);
    }
};
template<adaptor... Rules> constexpr auto prefer(Rules... rules) {return preferred_adaptor<Rules...>{std::move(rules)...};}

// When runtime facts matter, both typed alternatives remain visible to the
// compiler. Neither branch traverses until the resulting strategy is visited.
template<strategy Left,strategy Right> requires std::same_as<typename Left::row_type,typename Right::row_type>
struct choice_strategy:strategy_interface {
    using row_type=typename Left::row_type;
    using input_strategies=std::tuple<Left,Right>;
    static constexpr auto access=access_kind::choice;
    static constexpr auto max_rows=std::max(Left::max_rows,Right::max_rows);
private:
    bool const select_left_;
    [[no_unique_address]] Left left_;
    [[no_unique_address]] Right right_;
public:
    constexpr choice_strategy(bool choose,Left l,Right r):select_left_(choose),left_(std::move(l)),right_(std::move(r)) {}
    template<class Visitor> constexpr bool for_each_while(Visitor&& visitor) const {
        if(select_left_)return left_.for_each_while(std::forward<Visitor>(visitor));
        return right_.for_each_while(std::forward<Visitor>(visitor));
    }
    template<class Function> constexpr void read_scope(Function&& function) const {
        if(select_left_)left_.read_scope(std::forward<Function>(function));
        else right_.read_scope(std::forward<Function>(function));
    }
};
template<strategy Left,strategy Right> constexpr auto choose(bool select_left,Left left,Right right) {
    return choice_strategy<Left,Right>{select_left,std::move(left),std::move(right)};
}
} // namespace ctdb::execution
