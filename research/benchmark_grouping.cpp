#include <print>
// Query execution only; table/scratch construction and population are outside timing.
// Compare the generated plan with a handwritten implementation of the same heap-sort/reduce algorithm.
#include <ctdb/sql.hpp>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>
using Events=ctdb::sql::create_table<"CREATE TABLE events (id BIGINT PRIMARY KEY, bucket BIGINT NOT NULL, amount INTEGER NOT NULL)">;
using Schema=ctdb::sql::catalog<Events>;
using Group=ctdb::sql::query<"SELECT bucket,COUNT(*) AS n,SUM(amount) AS total FROM events GROUP BY bucket ORDER BY bucket",Schema>;
using Distinct=ctdb::sql::query<"SELECT DISTINCT bucket FROM events ORDER BY bucket",Schema>;
constexpr std::size_t capacity=65536;
static ctdb::table<Events::row_type,capacity> table;
volatile std::uint64_t sink;
template<class Row> void sort_rows(std::span<Row> rows) {
    auto less=[](auto const& a,auto const& b) { return a.bucket<b.bucket; };
    std::ranges::make_heap(rows,less); std::ranges::sort_heap(rows,less);
}
template<class Query> std::uint64_t generated(std::span<typename Query::result_type> scratch) {
    std::uint64_t checksum{};
    auto db=ctdb::sql::bind<Schema>(table);
    auto result=Query{}.execute(db,[&](auto const& row) {
        checksum+=static_cast<std::uint64_t>(row.bucket)*17+1;
        if constexpr (requires { row.n; }) checksum+=row.n+static_cast<std::uint64_t>(*row.total);
    },scratch);
    if (!result) std::abort();
    return checksum;
}
template<class Query> std::uint64_t handwritten(std::span<typename Query::result_type> scratch) {
    std::uint64_t checksum{};
    table.read_scope([&] {
        std::size_t count{};
        table.for_each([&](auto const& row) {
            auto& out=scratch[count++]; out={}; out.bucket=row.bucket;
            if constexpr (requires { out.n; }) { out.n=1; out.total=row.amount; }
        });
        auto rows=scratch.first(count);
        sort_rows(rows);
        std::size_t groups{};
        for (std::size_t i=0;i<rows.size();++i) {
            if (groups && rows[groups-1].bucket==rows[i].bucket) {
                if constexpr (requires { rows[i].n; }) {
                    if (rows[i].n>std::numeric_limits<std::int64_t>::max()-rows[groups-1].n) std::abort();
                    rows[groups-1].n+=rows[i].n;
                    if (!ctdb::sql::detail::checked_sum(rows[groups-1].total,*rows[i].total)) std::abort();
                }
            } else {
                if (groups!=i) rows[groups]=rows[i];
                ++groups;
            }
        }
        rows=rows.first(groups); sort_rows(rows);
        for (auto const& row:rows) {
            checksum+=static_cast<std::uint64_t>(row.bucket)*17+1;
            if constexpr (requires { row.n; }) checksum+=row.n+static_cast<std::uint64_t>(*row.total);
        }
    });
    return checksum;
}
template<class Function> double measure(Function&& f,std::uint64_t expected) {
    auto const start=std::chrono::steady_clock::now();
    for (int i=0;i<5;++i) {
        auto result=f(); if(result!=expected) std::abort(); sink=result;
    }
    return std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count()/5;
}
template<class Query> void run(char const* name,std::size_t groups) {
    std::vector<typename Query::result_type> scratch(capacity);
    std::span work(scratch);
    auto sql=[&] { return generated<Query>(work); };
    auto native=[&] { return handwritten<Query>(work); };
    auto expected=native();
    for (int i=0;i<3;++i) { if(sql()!=expected) std::abort(); sink=native(); }
    std::array<double,9> sql_times{},native_times{};
    for (std::size_t i=0;i<9;++i) {
        if(i%2) { sql_times[i]=measure(sql,expected); native_times[i]=measure(native,expected); }
        else { native_times[i]=measure(native,expected); sql_times[i]=measure(sql,expected); }
    }
    std::ranges::sort(sql_times); std::ranges::sort(native_times);
    std::print("{} rows={} groups={} scratch_bytes={} SQL_us={:.3f} handwritten_us={:.3f} ratio={:.3f} checksum={}\n", name,capacity,groups,scratch.size()*sizeof(scratch[0]),sql_times[4],native_times[4],sql_times[4]/native_times[4],static_cast<unsigned long long>(expected));
}
int main() {
    for(std::size_t groups:{64,4096}) {
        for(std::size_t i=0;i<capacity;++i) {
            Events::row_type row{static_cast<std::int64_t>(i),static_cast<std::int64_t>((i*7919)%groups),static_cast<std::int32_t>(i%101)-50};
            auto result=table.contains(i)?table.replace(i,row):table.insert(row);
            if(!result) std::abort();
        }
        run<Group>("GROUP_BY",groups); run<Distinct>("DISTINCT",groups);
    }
}
