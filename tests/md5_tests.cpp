#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::println(stderr,"md5 line {}: {}",__LINE__,#__VA_ARGS__);std::abort();}}while(false)
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
using C=ctdb::sql::catalog<T>;
constexpr bool digest_is(std::string_view input,std::string_view expected) {
    auto const value=ctdb::detail::md5_hex(input);
    return std::string_view(value.data(),value.size())==expected;
}
static_assert(digest_is("abc","900150983cd24fb0d6963f7d28e17f72"));
int main() {
    allocation_probe::scope allocations;
    std::array<char,1000> bytes;bytes.fill('a');
    CHECK(digest_is(std::string_view(bytes.data(),0),"d41d8cd98f00b204e9800998ecf8427e"));
    CHECK(digest_is(std::string_view(bytes.data(),1),"0cc175b9c0f1b6a831c399e269772661"));
    CHECK(digest_is(std::string_view(bytes.data(),55),"ef1772b6dff9a122358552954ad0df65"));
    CHECK(digest_is(std::string_view(bytes.data(),56),"3b0c8ac703f828b04c6c197006d17218"));
    CHECK(digest_is(std::string_view(bytes.data(),63),"b06521f39153d618550606be297466d5"));
    CHECK(digest_is(std::string_view(bytes.data(),64),"014842d480b571495a4a0363793f7367"));
    CHECK(digest_is(std::string_view(bytes.data(),65),"c743a45e0d2e6a95cb859adae0248435"));
    CHECK(digest_is(std::string_view(bytes.data(),119),"8a7bd0732ed6a28ce75f6dabc90e1613"));
    CHECK(digest_is(std::string_view(bytes.data(),120),"5f61c0ccad4cac44c75ff505e1f1e537"));
    CHECK(digest_is(std::string_view(bytes.data(),127),"020406e1d05cdc2aa287641f7ae2cc39"));
    CHECK(digest_is(std::string_view(bytes.data(),128),"e510683b3f5ffe4093d021808bc6ff70"));
    CHECK(digest_is(std::string_view(bytes.data(),1000),"cabe45dcc9ae5b66ba86600cca6b8ba8"));
    CHECK(digest_is(std::string_view("\0\xff\x80" "a",4),"e8a37916d8663b7ced242d0fb34028d6"));
    ctdb::table<T::row_type,4> table;
    using Q=ctdb::sql::query<R"sql(SELECT md5(NULL) AS n,md5(NULL::bytea) AS b,
        md5('abc'::text) AS t,md5(md5('abc')) AS nested,
        length(md5(repeat('a',56))) AS len,
        md5('\x00ff8061'::bytea) AS hex,
        md5(CAST('\000\377\200a' AS bytea)) AS escaped,
        md5('\x00 ff 80 61'::bytea) AS spaced,
        md5('\\'::bytea) AS slash
        WHERE md5('abc')='900150983cd24fb0d6963f7d28e17f72')sql",C>;
    unsigned count{};
    CHECK(Q{}.execute(ctdb::sql::bind<C>(table),[&](auto const& row){
        ++count;CHECK(!row.n && !row.b && row.t=="900150983cd24fb0d6963f7d28e17f72");
        CHECK(row.nested=="ec0405c5aef93e771cd80e0db180b88b" && row.len==32);
        CHECK(row.hex=="e8a37916d8663b7ced242d0fb34028d6" && row.escaped==row.hex && row.spaced==row.hex);
        CHECK(row.slash=="28d397e87306b8631f3ed80d858d35f0");
    }));
    CHECK(count==1);
    CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
