#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#include "upstream/support.hpp"

using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,b BYTEA UNIQUE,n BYTEA)",64>;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
template<ctdb::sql::fixed_string SQL>using S=ctdb::sql::statement<SQL,C>;
static_assert(std::same_as<decltype(Q<"SELECT digest('abc','md5') AS v">::result_type::v),ctdb::bytea_view>);
using Text=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,b TEXT UNIQUE,n TEXT)",64>;
static_assert(ctdb::detail::disk::schema_id<C>()!=ctdb::detail::disk::schema_id<ctdb::sql::catalog<Text>>());
constexpr std::string_view binary("\0\xff\0\x80",4);
void seed(auto& db) {
    using Insert=S<R"sql(INSERT INTO t VALUES(1,'\x00ff0080'::bytea,NULL),(2,''::bytea,'\x80'::bytea),(3,NULL,NULL))sql">;
    if constexpr(requires {db.begin();}) {
        Insert::workspace<8> work;
        require(Insert{}.execute(db,{},work,[](auto){require(false);}));
    } else {
        require(db.template insert<"t">({1,ctdb::bytea_view(binary),{}}));
        require(db.template insert<"t">({2,ctdb::bytea_view(std::string_view{}),ctdb::bytea_view(std::string_view("\x80",1))}));
        require(db.template insert<"t">({3,{},{}}));
    }
}
void check(auto& db) {
    require(db.template get_table<"t">().with_key(1,[](auto row){require(row.b && row.b->raw()==binary && !row.n);}));
    require(db.template get_table<"t">().with_key(2,[](auto row){require(row.b && row.b->empty() && row.n->raw()==std::string_view("\x80",1));}));
    require(db.template get_table<"t">().with_key(3,[](auto row){require(!row.b && !row.n);}));
    using Sorted=Q<"SELECT DISTINCT COALESCE(b,'\\x00ff0080'::bytea) AS v FROM t ORDER BY v">;
    std::array<Sorted::workspace_type,8> work;
    unsigned count{};
    require(Sorted{}.execute(db.view(),{},[&](auto row){require(row.v.raw()==(count++?binary:std::string_view{}));},work));
    require(count==2);
    using Find=Q<"SELECT b FROM t WHERE b=$1">;
    count=0;require(Find{}.execute(db.view(),{.p1=ctdb::bytea_view(binary)},[&](auto row){require(row.b->raw()==binary);++count;}));require(count==1);
    using Values=Q<R"sql(VALUES ('\x00'::bytea), ('\x80'::bytea), (NULL::bytea) ORDER BY 1)sql">;
    std::array<Values::workspace_type,4> values;
    count=0;require(Values{}.execute(db.view(),{},[&](auto row){
        if(count==0)require(row.column1->raw()==std::string_view("\0",1));
        else if(count==1)require(row.column1->raw()==std::string_view("\x80",1));
        else require(!row.column1);
        ++count;
    },values));require(count==3);
}
int main(int argc,char** argv) {
    if(argc==2) {
        bool const script=std::string_view(argv[1])=="--postgres-script";
        ctdb::database<C,8> db;seed(db);
        if(script)std::println(R"sql(CREATE EXTENSION pgcrypto; {}; INSERT INTO t VALUES(1,'\x00ff0080'::bytea,NULL),(2,''::bytea,'\x80'::bytea),(3,NULL,NULL);)sql",T::sql_text);
        auto compare=[&]<ctdb::sql::fixed_string SQL>(char const* name) {
            std::println("{}CASE {}",script?"\\echo ":"",name);
            if(script)std::println("{};",SQL.view());
            else {
                using Query=Q<SQL>;std::array<typename Query::workspace_type,8> work;
                require(Query{}.execute(db.view(),{},[](auto const& row){
                    bool first=true;
                    template for(constexpr auto member:std::define_static_array(ctdb::detail::members<std::remove_cvref_t<decltype(row)>>())) {
                        if(!first)std::putchar('|');
                        first=false;
                        auto const& value=row.[:member:];
                        if(ctdb::detail::present(value)) {
                            auto const& v=ctdb::detail::unbox(value);
                            using V=std::remove_cvref_t<decltype(v)>;
                            if constexpr(std::same_as<V,ctdb::bytea_view>) {std::print("\\x");for(unsigned char byte:v.raw())std::print("{:02x}",byte);}
                            else if constexpr(std::same_as<V,bool>)std::print("{}",v?"t":"f");
                            else std::print("{}",v);
                        }
                    }
                    std::putchar('\n');
                },work));
            }
        };
        compare.template operator()<"SELECT id,b,n FROM t ORDER BY id">("ordered_columns");
        compare.template operator()<R"sql(SELECT digest('168','MD5'),digest(NULL,'md5'),digest('abc',NULL),md5(digest('abc','md5')))sql">("digests");
        compare.template operator()<R"sql(SELECT DISTINCT COALESCE(b,'\x00ff0080'::bytea) AS v FROM t ORDER BY v)sql">("ordered_distinct");
        compare.template operator()<R"sql(SELECT id FROM t WHERE b<'\x80'::bytea ORDER BY id)sql">("ordered_binary");
        compare.template operator()<R"sql(SELECT CASE WHEN true THEN '\x00'::bytea ELSE '\x80'::bytea END,NULLIF('\x00'::bytea,'\x00'::bytea))sql">("conditional");
        compare.template operator()<R"sql(VALUES ('\x00'::bytea),('\x80'::bytea),(NULL::bytea) ORDER BY 1)sql">("ordered_values");
        compare.template operator()<R"sql(SELECT digest('\x00ff0080'::bytea,'md5'),'\000\377\000\200'::bytea)sql">("binary_input");
        compare.template operator()<R"sql(SELECT CAST('abc' AS bytea), CAST(digest('abc','md5') AS bytea), md5('abc')::bytea, '\x00ff'::bytea::bytea)sql">("cast_names_and_bytes");
        compare.template operator()<R"sql(SELECT digest('abc','SHA512'), digest('\x00ff0080'::bytea,'sha256'), digest(NULL,'sha384'), digest('abc',NULL))sql">("sha_binary_null");
        compare.template operator()<R"sql(SELECT md5(digest('abc','sha256')), digest(digest('abc','sha512'),'sha224'), CASE WHEN true THEN digest('abc','sha384') ELSE digest('abc','sha1') END)sql">("sha_composition");
        compare.template operator()<R"sql(SELECT hmac('abc','key','md5'),hmac('abc','key','sha1'),hmac('abc','key','sha224'))sql">("hmac_small");
        compare.template operator()<R"sql(SELECT hmac('abc','key','SHA256'),hmac('abc','key','sha384'),hmac('abc','key','sha512'))sql">("hmac_large");
        compare.template operator()<R"sql(SELECT hmac('\x00ff','\x80'::bytea,'sha256'),hmac('\x00ff'::bytea,'\200','sha512'))sql">("hmac_unknown_binary");
        compare.template operator()<R"sql(SELECT hmac('\x00ff','key','sha256'),hmac('\x00ff'::text,'key'::text,'sha256'))sql">("hmac_text");
        compare.template operator()<R"sql(SELECT hmac(NULL,'key','sha256'),hmac('abc',NULL,'sha1'),hmac('abc','key',NULL),hmac(NULL::bytea,'key','sha512'))sql">("hmac_null");
        compare.template operator()<R"sql(SELECT md5(hmac('abc','key','sha256')),digest(hmac('abc','key','sha1'),'sha256'),hmac(digest('abc','sha512'),hmac('key','key','md5'),'sha224'))sql">("hmac_nested");
        compare.template operator()<R"sql(SELECT hmac(repeat('a',129),repeat('k',129),'sha512'),hmac(repeat('a',65),repeat('k',65),'md5'))sql">("hmac_long");
        compare.template operator()<R"sql(SELECT CAST(hmac('abc','key','sha256') AS bytea),CASE WHEN true THEN hmac('abc','key','sha512') ELSE digest('abc','sha1') END)sql">("hmac_cast_case");
        return 0;
    }
    allocation_probe::scope allocations;
    ctdb::database<C,8> db;seed(db);check(db);
    std::array<char,3> source{'\0',static_cast<char>(0x81),static_cast<char>(0x82)};
    require(db.insert<"t">({4,ctdb::bytea_view(std::string_view(source.data(),source.size())),{}}));
    source.fill('x');
    require(db.get_table<"t">().with_key(4,[](auto row){require(row.b->raw()==std::string_view("\0\x81\x82",3));}));
    require(db.erase<"t">(4));
    auto const duplicate=db.insert<"t">({4,ctdb::bytea_view(binary),{}});
    require(!duplicate && duplicate.error()==ctdb::error::duplicate_key);
    std::array<char,65> too_big{};
    auto const overflow=db.insert<"t">({4,ctdb::bytea_view(std::string_view(too_big.data(),too_big.size())),{}});
    require(!overflow && overflow.error()==ctdb::error::text_too_long);
    using Literals=Q<R"sql(SELECT digest('abc','MD5') AS v, digest(NULL,'md5') AS n, digest('abc',NULL) AS a,
        digest('\x00ff0080'::bytea,'md5') AS binary, md5(digest('abc','md5')) AS nested,
        CASE WHEN true THEN '\x00'::bytea ELSE '\x80'::bytea END AS selected,
        NULLIF('\x00'::bytea,'\x00'::bytea) AS nul,
        '\x7f'::bytea < '\x80'::bytea AS ordered)sql">;
    require(Literals{}.execute(db.view(),[](auto row){
        require(row.v.size()==16 && !row.n && !row.a && row.binary.size()==16);
        require(row.nested=="af5da9f45af7a300e3aded972f8ff687");
        require(row.selected.raw()==std::string_view("\0",1) && !row.nul && row.ordered);
    }));
    char directory[]="/dev/shm/ctdb-bytea-XXXXXX";require(::mkdtemp(directory));
    std::array<char,256> path;require(ctdb::detail::disk::c_string(path,{directory,"/data"}));
    {
        ctdb::persistent_database<C,8> snapshot;seed(snapshot);require(snapshot.checkpoint(path.data()));
        require(snapshot.erase<"t">(1));require(snapshot.restore(path.data()));check(snapshot);
    }
    require(::unlink(path.data())==0);
    for(auto const preallocate:{0ul,65536ul}) {
        ctdb::transactional_database<C,8192,8> wal(ctdb::wal_options{.preallocate_bytes=preallocate});
        require(wal.create(path.data()));seed(wal);check(wal);
        using Update=S<R"sql(UPDATE t SET b=hmac('abc','key','sha512') WHERE id=1 RETURNING b)sql">;
        Update::workspace<8> work;
        require(wal.begin());
        require(wal.replace<"t">(1,{1,ctdb::bytea_view(std::string_view("\0",1)),{}}));
        require(wal.rollback());check(wal);
        require(Update{}.execute(wal,{},work,[](auto row){require(row.b->size()==64);}));
        require(wal.begin());require(wal.replace<"t">(1,{1,ctdb::bytea_view(binary),{}}));require(wal.commit());check(wal);
        using Copy=S<"WITH removed AS(DELETE FROM t WHERE id=1 RETURNING id,b,n) INSERT INTO t SELECT id+10,b,n FROM removed RETURNING b">;
        Copy::workspace<8> copy;
        require(Copy{}.execute(wal,{},copy,[](auto row){require(row.b->raw()==binary);}));
        require(wal.begin());require(wal.erase<"t">(11));require(wal.insert<"t">({1,ctdb::bytea_view(binary),{}}));require(wal.commit());
        require(wal.compact());require(wal.close());require(wal.open(path.data()));check(wal);require(wal.close());
        require(::unlink(path.data())==0);
    }
    require(::rmdir(directory)==0);
    require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
