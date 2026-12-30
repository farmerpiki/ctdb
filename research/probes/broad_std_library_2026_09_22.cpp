// Standalone C++26 capability/correctness probe; no database files or heap fallback.
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <functional>
#include <generator>
#include <latch>
#include <mdspan>
#include <memory_resource>
#include <numeric>
#include <print>
#include <ranges>
#include <simd>
#include <span>
#include <version>
#define CHECK(...) do {if(!(__VA_ARGS__))std::abort();}while(false)
using bytes=std::span<unsigned char const>;
[[gnu::noinline]] bool loop_zero(bytes data) {
    unsigned char result{};for(auto value:data)result|=value;return result==0;
}
[[gnu::noinline]] bool reduce_zero(bytes data) {
    return std::reduce(data.begin(),data.end(),static_cast<unsigned char>(0),std::bit_or<unsigned char>{})==0;
}
[[gnu::noinline]] bool simd_zero(bytes data) {
    using vector=std::simd::vec<unsigned char>;
    vector const zero(static_cast<unsigned char>(0));
    vector combined=zero;
    constexpr std::size_t lanes=vector::size();
    while(data.size()>=lanes) {
        combined|=std::simd::unchecked_load<vector>(data);
        data=data.subspan(lanes);
    }
    return std::simd::all_of(combined==zero) && loop_zero(data);
}
std::pmr::generator<int> values(std::allocator_arg_t,std::pmr::polymorphic_allocator<std::byte>,std::span<int const> input) {
    for(int value:input)co_yield value;
}
struct allocations final:std::pmr::memory_resource {
    std::pmr::memory_resource& upstream;
    std::size_t calls{},frees{},frame_bytes{};
    void* first{};bool reused=true;
    explicit allocations(std::pmr::memory_resource& value):upstream(value){}
    void* do_allocate(std::size_t size,std::size_t alignment) override {
        auto* pointer=upstream.allocate(size,alignment);
        if(calls++)reused &= pointer==first;else first=pointer;
        frame_bytes=std::max(frame_bytes,size);return pointer;
    }
    void do_deallocate(void* pointer,std::size_t size,std::size_t alignment) override {
        ++frees;upstream.deallocate(pointer,size,alignment);
    }
    bool do_is_equal(std::pmr::memory_resource const& other) const noexcept override {return this==&other;}
};
int main() {
    std::println("simd_lanes={} mdspan={} generator={} ranges_fold={} atomic_wait={}",
        std::simd::vec<unsigned char>::size(),__cpp_lib_mdspan,__cpp_lib_generator,__cpp_lib_ranges_fold,__cpp_lib_atomic_wait);
    std::array<unsigned char,16448> data{};
    for(std::size_t offset=0;offset<32;++offset)for(std::size_t size=0;size<128;++size) {
        auto const view=bytes(data).subspan(offset,size);
        CHECK(loop_zero(view) && reduce_zero(view) && simd_zero(view));
        for(std::size_t i=0;i<size;++i) {
            data[offset+i]=0x80;
            CHECK(!loop_zero(view) && !reduce_zero(view) && !simd_zero(view));
            data[offset+i]=0;
        }
    }
    std::array<int,6> matrix{1,2,3,4,5,6};
    std::mdspan<int,std::extents<std::size_t,2,3>> view(matrix.data());
    CHECK(view[1,2]==6 && view.stride(0)==3);
    CHECK(std::ranges::fold_left(matrix,0,std::plus{})==21);
    std::array<std::byte,4096> buffer{};
    std::pmr::monotonic_buffer_resource arena(buffer.data(),buffer.size(),std::pmr::null_memory_resource());
    allocations resource(arena);
    for(unsigned iteration=0;iteration<100;++iteration) {
        {auto generator=values(std::allocator_arg,std::pmr::polymorphic_allocator<std::byte>(&resource),matrix);
         CHECK(std::ranges::fold_left(generator,0,std::plus{})==21);}
        arena.release(); // Only after generator/frame destruction.
    }
    CHECK(resource.calls==100 && resource.frees==100 && resource.reused);
    std::println("generator: {} frame allocations/deallocations in caller buffer, max {} bytes, address reused={}",resource.calls,resource.frame_bytes,resource.reused);
    using kernel=bool(*)(bytes);
    constexpr std::array<kernel,3> kernels{loop_zero,reduce_zero,simd_zero};
    constexpr std::array names{"loop","reduce","simd"};
    for(auto size:{std::size_t{64},std::size_t{16384}})for(unsigned trial=0;trial<3;++trial) {
        for(unsigned order=0;order<3;++order) {
            auto const index=(order+trial)%3;
            constexpr unsigned iterations=100000;
            unsigned matches{};
            auto const start=std::chrono::steady_clock::now();
            for(unsigned i=0;i<iterations;++i) {
                // Alternate whole-zero and late corruption; prevent invariant hoisting.
                data[size-1]=i&1;matches+=kernels[index](bytes(data).first(size));
            }
            auto const elapsed=std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-start).count()/iterations;
            CHECK(matches==iterations/2);
            std::println("size={} trial={} {}={:.2f} ns/call",size,trial,names[index],elapsed);
        }
        data[size-1]=0;
    }
}
