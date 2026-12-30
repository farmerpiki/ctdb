#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#include "upstream/support.hpp"
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,v TEXT,n INTEGER)",64>;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
template<ctdb::sql::fixed_string SQL>using S=ctdb::sql::statement<SQL,C>;
static_assert(ctdb::detail::unquoted_identifier("hello"));
static_assert(ctdb::detail::unquoted_identifier("abort"));
static_assert(!ctdb::detail::unquoted_identifier("select"));
static_assert(!ctdb::detail::unquoted_identifier("between"));
static_assert(!ctdb::detail::unquoted_identifier("a$b"));
static_assert(ctdb::detail::parse_sql_format<8>("%2$*1$L %%").pieces[0].argument==1);
static_assert(ctdb::detail::parse_sql_format<8>("%0$s").failure==ctdb::error::invalid_parameter);
static_assert(ctdb::detail::parse_sql_format<8>("%2147483648s").failure==ctdb::error::numeric_overflow);
struct format_case {
    std::optional<std::string_view> pattern{},a{},b{},c{};
};
void format_matrix(ctdb::database<C,8> const& db) {
    using Dynamic=Q<"SELECT format($1::text,$2::text,$3::text,$4::text) AS v">;
    auto check=[&](format_case const& test) {
        auto literal=[](auto text) {
            if(!text)return std::string("NULL::text");
            std::string value="'";
            for(char c:*text){value+=c;if(c=='\'')value+=c;}
            return value+"'::text";
        };
        auto const sql="SELECT format("+literal(test.pattern)+","+literal(test.a)+","+literal(test.b)+","+literal(test.c)+") AS v";
        std::optional<std::string> value;std::size_t emitted{};
        auto const result=Dynamic{}.execute(db.view(),{.p1=test.pattern,.p2=test.a,.p3=test.b,.p4=test.c},[&](auto row){++emitted;if(row.v)value=std::string(*row.v);});
        require(result || !emitted);
        std::putchar('[');string(sql);std::putchar(',');string(result?"00000":sqlstate(result.error()));std::print(",[");
        if(emitted){std::print("[[\"v\",");if(value)string(*value);else std::print("null");std::print("]]");}
        std::println("]]");
    };
    constexpr format_case cases[]{
        {"Hello"},{"%%"},{"%s/%s/%s","é😊",{},"end"},{"%L/%I","a'b\\c","A\"B"},
        {"%s/%I/%L",{},{},{}},{"%I","hello_42"},{"%I","$abc"},{"%I","é"},
        {"%I","a b"},{"%I",""},{"%L",""},{"%L",{}},{"%s",{}},
        {"%2$s %s %1$s %s","first","second","third"},{"%3$s %1$s %s","first","second","third"},
        {">>%2$*1$s<<","-5","é😊"},{">>%2$*1$I<<","8","a\"b"},
        {">>%2$*1$L<<","8","a'b"},{">>%-*s<<","8","abc"},{"%*s","  +8  ","x"},
        {"%*s","0x8","x"},{"%*s","8_0","x"},{"%*s",{},"x"},
        {"%*s","-2147483648","x"},{"%*s","2147483648","x"},{"%*s","xyz","x"},
        {"%0$s","x"},{"%*0$s","x"},{"%1$","x"},{"%1$1","x"},{"%x","x"},
        {"%10-s","x"},{"%*1s","x"},{"%4$s","x"},{"%2147483648s","x"},
        {"%*s %x","xyz","x"},{"%I %2147483648s",{},"x"},{"%1$*2$s:%s","a","5","b"},
        {">>%3$*2$s:%1$s<<","a","-5","é😊"},{">>%-5s<<","é😊"},{"%0s","x"},
        {{},"ignored"}
    };
    for(auto const& test:cases)check(test);
    for(auto keyword:ctdb::detail::sql_quote_keywords)check({"%I",keyword});
    for(auto keyword:{"abort","absolute","float8","text","value","public","uuid","format","varchar"})check({"%I",keyword});
}
int main(int argc,char** argv) {
    ctdb::database<C,8> db;require(db.insert<"t">({1,"é😊",-7}));require(db.insert<"t">({2,{},10}));
    ctdb::database<C,8> unicode;
    require(unicode.insert<"t">({1,"😊😊😊😊😊😊😊😊😊😊😊😊😊😊😊😊",0}));
    if(argc==2){require(std::string_view(argv[1])=="--format-matrix");format_matrix(db);return 0;}
    require(argc==1);
    allocation_probe::scope allocations;
    require(Q<"SELECT format('>>%5s<<','é😊') AS v">{}.execute(db.view(),[](auto row){require(row.v==">>   é😊<<");}));
    require(Q<"SELECT format('%64s',v) AS v FROM t">{}.execute(unicode.view(),[](auto row){require(row.v.size()==112 && std::string_view(row.v).substr(0,48)==std::string_view("                                                "));}));
    require(Q<"SELECT format('Hello %s %1$s %s','World','again') AS v">{}.execute(db.view(),[](auto row){require(row.v=="Hello World World again");}));
    require(Q<"SELECT format('>>%2$*1$L<<',-10,NULL) AS v">{}.execute(db.view(),[](auto row){require(row.v==">>NULL      <<");}));
    require(Q<"SELECT format('%I %L %s','select',true,false) AS v">{}.execute(db.view(),[](auto row){require(row.v=="\"select\" 't' f");}));
    require(Q<"SELECT format('>>%5s<<',v) AS v FROM t WHERE id=1">{}.execute(db.view(),[](auto row){require(row.v==">>   é😊<<");}));
    require(Q<"SELECT format($1::text,$2::integer,v) AS v FROM t WHERE id=1">{}.execute(db.view(),{.p1=">>%*s<<",.p2=-5},[](auto row){require(row.v==">>é😊   <<");}));
    require(Q<"SELECT quote_ident('a\"b') AS i,quote_literal(E'a\\\\b') AS l,quote_nullable(NULL) AS n,quote_literal(NULL) AS z">{}.execute(db.view(),[](auto row){require(row.i=="\"a\"\"b\"" && row.l=="E'a\\\\b'" && row.n=="NULL" && !row.z);}));
    require(Q<"SELECT format('%s',SUM(n)) AS v FROM t">{}.execute(db.view(),[](auto row){require(row.v=="3");}));
    using Ordered=Q<"SELECT id,format('%s',v) AS v FROM t ORDER BY format('%s',v),id">;
    std::array<Ordered::workspace_type,8> work;unsigned count{};
    require(Ordered{}.execute(db.view(),{},[&](auto row){require(row.id==(count++?1:2));},work));require(count==2);
    using Derived=Q<"WITH s AS (SELECT format('%s!',v) AS v FROM t) SELECT length(v) AS n FROM s ORDER BY n">;
    std::array<Derived::workspace_type,8> derived;count=0;
    require(Derived{}.execute(db.view(),{},[&](auto row){require(row.n==(count++?3:1));},derived));require(count==2);
    auto failure=[&]<ctdb::sql::fixed_string SQL>(ctdb::error expected,typename Q<SQL>::parameters params={}) {
        unsigned rows{};auto const result=Q<SQL>{}.execute(db.view(),params,[&](auto){++rows;});
        require(!result && result.error()==expected && !rows);
    };
    failure.template operator()<"SELECT format('%I',v) FROM t">(ctdb::error::null_value_not_allowed);
    failure.template operator()<"SELECT format('%s %s',v) FROM t">(ctdb::error::invalid_parameter);
    failure.template operator()<"SELECT format('%*s',-2147483648,v) FROM t">(ctdb::error::numeric_overflow);
    failure.template operator()<"SELECT format('%*s','xyz',v) FROM t">(ctdb::error::invalid_text_representation);
    failure.template operator()<"SELECT format('%*s %x','xyz',v) FROM t">(ctdb::error::invalid_text_representation);
    failure.template operator()<"SELECT format('%I %2147483648s',NULL,v) FROM t">(ctdb::error::null_value_not_allowed);
    failure.template operator()<"SELECT format($1::text,v) FROM t">(ctdb::error::invalid_parameter,{.p1="%x"});
    failure.template operator()<"SELECT format($1::text,v) FROM t">(ctdb::error::text_too_long,{.p1="%5000s"});
    char directory[]="/dev/shm/ctdb-format-XXXXXX";require(::mkdtemp(directory));
    std::array<char,256> path;require(ctdb::detail::disk::c_string(path,{directory,"/wal"}));
    for(bool preallocated:{false,true}) {
        ctdb::transactional_database<C,16384,8> wal(ctdb::wal_options{.preallocate_bytes=preallocated?65536ul:0ul});
        require(wal.create(path.data()));require(wal.begin());require(wal.insert<"t">({1,"é😊",-7}));require(wal.insert<"t">({2,{},10}));require(wal.commit());
        using Bad=S<"UPDATE t SET v=format('%I',v) RETURNING v">;
        Bad::workspace<8> mutation;auto const failed=Bad{}.execute(wal,{},mutation,[](auto){require(false);});
        require(!failed && failed.error().record==ctdb::error::null_value_not_allowed);
        require(wal.get_table<"t">().with_key(1,[](auto row){require(row.v=="é😊");}));
        using Good=S<"UPDATE t SET v=format('%s!',v) RETURNING v">;
        Good::workspace<8> good;unsigned changed{};
        require(Good{}.execute(wal,{},good,[&](auto){++changed;}));require(changed==2);
        require(wal.compact());require(wal.close());require(wal.open(path.data()));
        require(wal.get_table<"t">().with_key(1,[](auto row){require(row.v=="é😊!");}));
        require(wal.close());require(::unlink(path.data())==0);
    }
    require(::rmdir(directory)==0);
    require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
