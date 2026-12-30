#ifndef CTDB_USE_MODULES
#include <array>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>

namespace sql=ctdb::sql;
using K=sql::detail::token_kind;
template<std::size_t N>constexpr bool tokens(std::string_view source,std::array<K,N> expected) {
    sql::detail::lexer lexer(source);
    for(auto kind:expected)if(lexer.next().kind!=kind)return false;
    return lexer.next().kind==K::end;
}
static_assert(tokens("/* outer /* inner ' -- ; */ \" ; */ SELECT/**/1--eof",std::array{K::identifier,K::number}));
static_assert(tokens("SELECT 1--ignored\r+2;",std::array{K::identifier,K::number,K::plus,K::number,K::semicolon}));
static_assert(tokens("SELECT 1--ignored\r\n+2;",std::array{K::identifier,K::number,K::plus,K::number,K::semicolon}));
static_assert(tokens("SELECT 1--ignored\n+2;",std::array{K::identifier,K::number,K::plus,K::number,K::semicolon}));
static_assert(tokens("SELECT\v1\f+\t2;",std::array{K::identifier,K::number,K::plus,K::number,K::semicolon}));
static_assert(tokens("SEL/* gap */ECT",std::array{K::identifier,K::identifier}));
static_assert(tokens("1/* gap */2",std::array{K::number,K::number}));
static_assert(tokens(R"sql(SELECT '/* not a comment */ -- ; ''quoted' AS "-- ; /* ""x";)sql",
    std::array{K::identifier,K::string,K::identifier,K::quoted_identifier,K::semicolon}));
static_assert(tokens("/* /* nested */ */--eof",std::array<K,0>{}));
using T=sql::create_table<"CREATE/**/TABLE t(id INTEGER PRIMARY KEY)">;
using C=sql::catalog<T>;
int main() {
    ctdb::table<T::row_type,1> table;
    using Q=sql::query<"SELECT 1--ignore\r+2 AS v; /* trailing /* nested */ */",C>;
    unsigned count{};
    auto const result=Q{}.execute(sql::bind<C>(table),[&](auto row){if(row.v!=3)std::abort();++count;});
    if(!result || count!=1)std::abort();
}
