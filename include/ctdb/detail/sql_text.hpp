#pragma once
#include <ctdb/detail/sql_parser.hpp>
namespace ctdb::sql::detail {
// Shared lexical context for query-expression boundaries. AS consumes one
// label even when it is a reserved word; qualified names are not clauses.
struct query_scan {
    std::size_t depth{};
    token_kind previous=token_kind::end;
    bool label{};
    constexpr bool boundary() const { return !depth && !label && previous!=token_kind::dot; }
    constexpr void advance(parser& p) {
        if(p.current.kind==token_kind::left_paren)++depth;
        else if(p.current.kind==token_kind::right_paren) {
            if(!depth)throw "ctdb SQL: unmatched query parenthesis";
            --depth;
        }
        label=!label && previous!=token_kind::dot && p.keyword("as");
        previous=p.current.kind;
        p.advance();
    }
};
// A single relation-position scanner serves built-in table-function adapters.
// The parser callback owns its arguments, aliases and replacement boundaries.
constexpr auto find_table_function(std::string_view sql,std::string_view function,auto parse) {
    parser p(sql);query_scan scan;bool source=false,from=false;std::size_t join_depth{};
    while(p.current.kind!=token_kind::end) {
        if(scan.boundary() && source) {
            source=false;
            if(p.current.kind==token_kind::left_paren && !starts_query_source(p)) {
                ++join_depth;source=true;p.advance();continue;
            }
            if(p.keyword(function))return parse(p);
        }
        if(scan.boundary()) {
            if(join_depth && p.current.kind==token_kind::right_paren) {--join_depth;p.advance();continue;}
            if(p.keyword("from")){from=true;source=true;}
            else if(p.keyword("join") || (from && p.current.kind==token_kind::comma))source=true;
            else if(p.keyword("where") || p.keyword("group") || p.keyword("order") || p.keyword("having"))from=false;
        }
        scan.advance(p);
    }
    return decltype(parse(p)){};
}
struct query_span { std::size_t begin{}, end{}; };
struct cte_step { name identifier; query_span sql; std::array<name,max_columns> columns{}; std::size_t column_count{},begin{}; };
struct cte_program { std::array<cte_step, 9> steps{}; std::size_t count{}; };
constexpr void parse_cte_columns(parser& p,cte_step& step) {
    if(!p.take(token_kind::left_paren))return;
    do {
        if(step.column_count==step.columns.size())throw "ctdb SQL: too many CTE column names";
        step.columns[step.column_count++]=p.identifier();
    } while(p.take(token_kind::comma));
    p.expect(token_kind::right_paren);
}
// Called after AS (. The final right parenthesis belongs to this CTE.
constexpr query_span parse_cte_body(parser& p) {
    auto const begin=p.current.begin;unsigned depth=1;
    while(depth) {
        if(p.current.kind==token_kind::end)throw "ctdb SQL: unterminated CTE";
        if(p.current.kind==token_kind::semicolon)throw "ctdb SQL: semicolon inside CTE is unsupported";
        if(p.current.kind==token_kind::left_paren)++depth;
        if(p.current.kind==token_kind::right_paren)--depth;
        if(depth)p.advance();
    }
    auto const end=p.current.begin;p.advance();
    return {begin,end};
}
constexpr cte_program parse_ctes(std::string_view sql) {
    if (sql.size() > 16384) throw "ctdb SQL: statement exceeds 16384 bytes";
    parser p(sql); cte_program result;
    if (p.take("with")) {
        if (p.keyword("recursive")) throw "ctdb SQL: recursive WITH is unsupported";
        do {
            if (result.count == 8) throw "ctdb SQL: WITH supports at most 8 CTEs";
            cte_step current;current.begin=p.current.begin;current.identifier=p.identifier();
            for(auto const& previous:std::span(result.steps).first(result.count))
                if(previous.identifier==current.identifier)throw "ctdb SQL: duplicate CTE name in WITH clause";
            parse_cte_columns(p,current);
            p.expect("as");p.expect(token_kind::left_paren);
            current.sql=parse_cte_body(p);result.steps[result.count++]=current;
        } while (p.take(token_kind::comma));
    }
    result.steps[result.count++] = {{}, {p.current.begin, sql.size()}};
    return result;
}
// Only composition may reuse validation, within the same pinned read scope and
// parameter snapshot. Public execution always enters the checked stage.
enum class execution_phase {checked,validated};
struct query_execution_access {
    template<execution_phase Phase,class Query,class Database,class Params,class Visitor,class Work>
    static status run(Database const& db,Params const& params,Visitor&& visitor,Work work) {
        return Query{}.template execute_stage<Phase>(db,params,std::forward<Visitor>(visitor),work);
    }
};
// Internal consumers opt into cancellation; public visitor return values retain
// their existing meaning (ignored). A false sink result stops publication.
template<class F> struct stopping_sink {
    F callback;
    template<class Row> bool operator()(Row const& row) {return std::invoke(callback,row);}
};
template<class T> inline constexpr bool is_stopping_sink=false;
template<class F> inline constexpr bool is_stopping_sink<stopping_sink<F>> = true;
template<class F,class Row> bool emit(F& visitor,Row const& row) {
    if constexpr(is_stopping_sink<std::remove_cvref_t<F>>)return std::invoke(visitor,row);
    else {std::invoke(visitor,row);return true;}
}
struct text {
    std::array<char, 16384> bytes{};
    std::size_t size{};
    constexpr void add(std::string_view s) { for (char c : s) { if (size == bytes.size()) throw "ctdb SQL: statement exceeds 16384 bytes"; bytes[size++] = c; } }
    constexpr void quoted(name n) { add("\""); for (char c : n.view()) { if (c == '"') add("\""); add(std::string_view(&c, 1)); } add("\""); }
    constexpr auto view() const { return std::string_view(bytes.data(), size); }
};
template<auto Text> consteval auto fixed() {
    char value[Text.size + 1]{};
    for (std::size_t i = 0; i < Text.size; ++i) value[i] = Text.bytes[i];
    return fixed_string(value);
}
constexpr text make_text(std::string_view s) { text result; result.add(s); return result; }
struct normalized { text sql; std::array<std::size_t, max_parameters> originals{}; std::size_t count{}; };
constexpr void append_normalized_parameter(normalized& result,std::string_view sql,token parameter) {
    auto const original=unsigned_number(sql.substr(parameter.begin+1,parameter.size-1));
    if(!original || original>max_parameters)throw "ctdb SQL: parameter must be $1..$32";
    std::size_t local{};
    while(local<result.count && result.originals[local]!=original-1)++local;
    if(local==result.count)result.originals[result.count++]=original-1;
    result.sql.add("$");
    std::array<char,std::numeric_limits<std::size_t>::digits10+1> digits{};
    auto const [end,error]=std::to_chars(digits.data(),digits.data()+digits.size(),local+1);
    if(error!=std::errc{})throw "ctdb SQL: parameter formatting failed";
    result.sql.add(std::string_view(digits.data(),end));
}
constexpr normalized normalize(std::string_view sql) {
    normalized result; lexer lex(sql); std::size_t previous{};
    while (true) {
        auto token = lex.next();
        result.sql.add(sql.substr(previous, token.begin - previous));
        if (token.kind == token_kind::end) break;
        if(token.kind==token_kind::parameter)append_normalized_parameter(result,sql,token);
        else result.sql.add(sql.substr(token.begin,token.size));
        previous = token.begin + token.size;
    }
    return result;
}
constexpr void sort_workspace(auto rows,auto const& compare) {
    if(rows.size()<2)return;
    std::ranges::make_heap(rows,compare);
    std::ranges::sort_heap(rows,compare);
}

}
