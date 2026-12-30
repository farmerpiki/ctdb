#include <fcntl.h>
#ifndef CTDB_USE_MODULES
#include <print>
#include <random>
#include <cstdio>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#ifdef CTDB_USE_MODULES
import ctdb.uring;
#else
#include <ctdb/uring_batch.hpp>
#endif
// Independent review's randomized serial oracle, retained as a regression test.
#define CHECK(...) do { if (!(__VA_ARGS__)) { std::print(stderr, "line {}: {}\n", __LINE__,#__VA_ARGS__); std::abort(); } } while(false)
template<std::size_t Depth> void check_order() {
    ctdb::uring_batch_io<Depth,127> io; CHECK(io.initialize()==0);
    char path[]="/dev/shm/ctdb-ring-order-XXXXXX"; int fd=::mkstemp(path); CHECK(fd>=0); CHECK(::unlink(path)==0);
    CHECK(::ftruncate(fd,8192)==0);
    std::array<unsigned char,8192> expected{},actual{};
    std::array<unsigned char,300> bytes{};
    std::mt19937 rng(1934+Depth);
    for(unsigned batch=0;batch<50;++batch) {
        io.begin_batch();
        for(unsigned i=0;i<200;++i) {
            std::size_t size=1+rng()%300,offset=rng()%(8192-size);
            bytes.fill(1+rng()%254);
            std::size_t written{};
            while(written<size) {
                auto count=io.write_at(fd,bytes.data()+written,size-written,offset+written);
                CHECK(count>0); written+=static_cast<std::size_t>(count);
            }
            std::copy_n(bytes.begin(),size,expected.begin()+offset);
        }
        CHECK(io.end_batch()==0);
        CHECK(::pread(fd,actual.data(),actual.size(),0)==static_cast<ssize_t>(actual.size()));
        CHECK(actual==expected);
    }
    std::print("depth={} links={} reordered={} waits={}\n", Depth,io.linked_dependencies(),io.reordered_links(),io.dependency_waits());
    CHECK(::close(fd)==0);
}
int main(){check_order<1>();check_order<2>();check_order<3>();check_order<4>();check_order<8>();check_order<32>();}
