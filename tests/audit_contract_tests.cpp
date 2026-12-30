#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdlib>
#include <iterator>
#endif
#include <ctdb/api.hpp>
#define CHECK(...) do {if(!(__VA_ARGS__)){std::println(stderr, "audit contract line {}: {}",__LINE__,#__VA_ARGS__);std::abort();}}while(false)
using ctdb::detail::disk::descriptor;
// A sized single-pass range may report a smaller size after consumption.
struct consuming_bytes {
    std::string_view text;
    mutable std::size_t position{};
    struct iterator {
        using value_type=char;
        using difference_type=std::ptrdiff_t;
        using iterator_concept=std::input_iterator_tag;
        consuming_bytes const* owner{};
        char operator*() const {return owner->text[owner->position];}
        iterator& operator++(){++owner->position;return *this;}
        void operator++(int){++*this;}
        bool operator==(std::default_sentinel_t) const {return owner->position==owner->text.size();}
    };
    iterator begin() const {return {this};}
    auto end() const {return std::default_sentinel;}
    std::size_t size() const {return text.size()-position;}
};
static_assert(ctdb::detail::byte_input_range<consuming_bytes>);
static_assert(!std::ranges::forward_range<consuming_bytes const>);
static_assert(!ctdb::detail::byte_input_range<std::array<std::string_view,1>>);
struct mutable_only_bytes {
    char* begin();
    char* end();
    std::size_t size() const;
};
static_assert(std::ranges::sized_range<mutable_only_bytes>);
static_assert(!ctdb::detail::byte_input_range<mutable_only_bytes>);
static_assert(ctdb::detail::byte_input_range<decltype(std::views::concat(
    std::string_view{"ab"},std::string_view{"c"}))>);
static_assert(ctdb::detail::utf8_count("a\u00e9\u20ac\U0001f600")==4);
static_assert(!std::is_copy_constructible_v<descriptor> && !std::is_copy_assignable_v<descriptor>);
static_assert([] {
    std::array<unsigned char,8> bytes{};
    ctdb::detail::disk::byte_writer out{bytes};
    if(out.number(0x0102030405060708ULL)!=0x0102030405060708ULL || !out.good)return false;
    if(bytes!=std::array<unsigned char,8>{8,7,6,5,4,3,2,1})return false;
    auto const encoded=bytes;
    ctdb::detail::disk::byte_reader in{encoded};
    if(in.number()!=0x0102030405060708ULL)return false;
    auto const before=bytes;
    if(out.number(1)!=0 || out.good || bytes!=before)return false;
    ctdb::detail::disk::byte_writer invalid{bytes};
    if(invalid.number(1,9)!=0 || invalid.good || invalid.position!=0 || bytes!=before)return false;
    auto hash=ctdb::detail::disk::basis;
    for(auto b:bytes)ctdb::detail::disk::hash_byte(hash,b);
    return ctdb::detail::disk::word_hash({0x0102030405060708ULL})==hash;
}());
static_assert([] {
    using namespace ctdb::sql::mutation_detail;
    auto result=normalize("$32,$31,$30,$29,$28,$27,$26,$25,$24,$23,$22,$21,$20,$19,$18,$17,$16,$15,$14,$13,$12,$11,$10,$9,$8,$7,$6,$5,$4,$3,$2,$1,$32");
    if(result.count!=32 || result.sql.view()!="$1,$2,$3,$4,$5,$6,$7,$8,$9,$10,$11,$12,$13,$14,$15,$16,$17,$18,$19,$20,$21,$22,$23,$24,$25,$26,$27,$28,$29,$30,$31,$32,$1")return false;
    for(std::size_t i=0;i<32;++i)if(result.originals[i]!=31-i)return false;
    return true;
}());
static_assert([] {
    std::array<char,4> buffer{'o','l','d','\0'};
    if(ctdb::detail::disk::c_string(buffer,{"long"}) || buffer!=std::array{'o','l','d','\0'})return false;
    if(ctdb::detail::disk::c_string(buffer,{std::string_view("a\0b",3)}))return false;
    return ctdb::detail::disk::c_string(buffer,{"a","bc"}) && std::string_view(buffer.data())=="abc";
}());
static_assert([] {
    struct item {int value; int untouched;};
    std::array rows{item{3,7},item{1,8},item{2,9}};
    auto projected=ctdb::sql::detail::workspace_member(rows,&item::value);
    auto const prefix=projected.first(2);
    std::ranges::sort(prefix);
    return *projected.first(2).begin()==1 && prefix.size()==2 && *prefix.begin()==1 && rows[0].value==1 &&
        rows[1].value==3 && rows[2].value==2 && rows[0].untouched==7;
}());
static_assert([] {
    struct row {int value;};
    constexpr auto step=[] {ctdb::sql::detail::cte_step s; s.column_count=1;
        s.columns[0]=ctdb::sql::detail::make_name("renamed"); return s;}();
    using columns=ctdb::sql::detail::cte_columns<row,step>;
    auto const result=columns::rename(row{42});
    return result.renamed==42;
}());
static_assert([] {
    using query=ctdb::sql::query<"SELECT CAST($1 AS INTEGER)",ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">>>;
    constexpr auto normalized=ctdb::sql::detail::normalize("SELECT $2");
    struct parameters {int first; int second;};
    return ctdb::sql::get<0>(ctdb::sql::detail::source_parameters<query,normalized>(parameters{1,42}))==42;
}());
int main() {
    for(auto text:{std::string_view{},std::string_view{"abc"},std::string_view{"a\u00e9\u20ac\U0001f600"}}) {
        CHECK(ctdb::detail::md5_range(consuming_bytes{text})==ctdb::detail::md5_bytes(text));
        CHECK(ctdb::detail::sha1_range(consuming_bytes{text})==ctdb::detail::sha1_bytes(text));
        CHECK(ctdb::detail::sha2_range<224>(consuming_bytes{text})==ctdb::detail::sha2_bytes<224>(text));
        CHECK(ctdb::detail::sha2_range<256>(consuming_bytes{text})==ctdb::detail::sha2_bytes<256>(text));
        CHECK(ctdb::detail::sha2_range<384>(consuming_bytes{text})==ctdb::detail::sha2_bytes<384>(text));
        CHECK(ctdb::detail::sha2_range<512>(consuming_bytes{text})==ctdb::detail::sha2_bytes<512>(text));
    }
    ctdb::detail::disk::stream invalid{-1,true};
    CHECK(invalid.number(1,9)==0 && !invalid.good && invalid.position==0 && invalid.transferred==0);
    ctdb::detail::disk::stream raw{-1,true};
    ctdb::detail::disk::nonzero_stream nonzero{raw,true};
    CHECK(nonzero.number(1,9)==0 && !nonzero.good && raw.good && raw.position==0);
    int fd=::open("/dev/null",O_RDONLY|O_CLOEXEC);CHECK(fd>=0);
    {descriptor owned(fd);CHECK(owned.release()==fd && owned.value==-1);}
    CHECK(::fcntl(fd,F_GETFD)>=0);
    {descriptor owned(fd);}
    CHECK(::fcntl(fd,F_GETFD)<0 && errno==EBADF);
    int const first=::open("/dev/null",O_RDONLY|O_CLOEXEC);
    int const second=::open("/dev/null",O_RDONLY|O_CLOEXEC);
    CHECK(first>=0 && second>=0);
    {
        descriptor owned(first);
        owned.reset(first); CHECK(::fcntl(first,F_GETFD)>=0);
        owned.reset(second);
        CHECK(::fcntl(first,F_GETFD)<0 && errno==EBADF);
        CHECK(::fcntl(second,F_GETFD)>=0);
        owned.reset(); owned.reset();
        CHECK(owned.value==-1 && ::fcntl(second,F_GETFD)<0 && errno==EBADF);
    }
    ctdb::detail::disk::path_parts paths;
    CHECK(paths.assign("/dev/shm/long-name"));CHECK(paths.assign("/x/a"));
    CHECK(std::string_view(paths.directory.data())=="/x" && std::string_view(paths.filename.data())=="a");
    CHECK(paths.assign("relative"));CHECK(std::string_view(paths.directory.data())==".");
    CHECK(paths.assign("/z"));CHECK(std::string_view(paths.directory.data())=="/" && std::string_view(paths.filename.data())=="z");
    CHECK(!paths.assign(std::string_view("a\0b",3)) && !paths.assign("/bad/.."));
    CHECK(std::string_view(paths.directory.data())=="/" && std::string_view(paths.filename.data())=="z");
}
