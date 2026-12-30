// POSIX aligned allocation must be declared before importing the standard module.
#include <cstdlib>
#ifndef CTDB_USE_MODULES
#include <new>
#endif
#include "allocation_probe.hpp"

namespace allocation_probe {
bool enabled = false;
counts observed{};
}
namespace {
void cpp_allocation() noexcept { if (allocation_probe::enabled) ++allocation_probe::observed.cpp_allocations; }
void c_allocation() noexcept { if (allocation_probe::enabled) ++allocation_probe::observed.c_allocations; }
void deallocation() noexcept { if (allocation_probe::enabled) ++allocation_probe::observed.deallocations; }
}
extern "C" {
void* __real_malloc(std::size_t);
void* __real_calloc(std::size_t, std::size_t);
void* __real_realloc(void*, std::size_t);
void __real_free(void*);
void* __real_aligned_alloc(std::size_t, std::size_t);
int __real_posix_memalign(void**, std::size_t, std::size_t);
void* __wrap_malloc(std::size_t n) { c_allocation(); return __real_malloc(n); }
void* __wrap_calloc(std::size_t n, std::size_t size) { c_allocation(); return __real_calloc(n, size); }
void* __wrap_realloc(void* p, std::size_t n) { c_allocation(); return __real_realloc(p, n); }
void __wrap_free(void* p) { deallocation(); __real_free(p); }
void* __wrap_aligned_alloc(std::size_t a, std::size_t n) { c_allocation(); return __real_aligned_alloc(a, n); }
int __wrap_posix_memalign(void** p, std::size_t a, std::size_t n) { c_allocation(); return __real_posix_memalign(p, a, n); }
}
void* operator new(std::size_t n) {
    cpp_allocation();
    if (auto p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc{};
}
void* operator new[](std::size_t n) { return ::operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { ::operator delete(p); }
void operator delete(void* p, std::size_t) noexcept { ::operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { ::operator delete(p); }
void* operator new(std::size_t n, std::align_val_t a) {
    cpp_allocation();
    void* p = nullptr;
    if (posix_memalign(&p, static_cast<std::size_t>(a), n ? n : 1) == 0) return p;
    throw std::bad_alloc{};
}
void* operator new[](std::size_t n, std::align_val_t a) { return ::operator new(n, a); }
void operator delete(void* p, std::align_val_t) noexcept { std::free(p); }
void operator delete[](void* p, std::align_val_t a) noexcept { ::operator delete(p, a); }
void operator delete(void* p, std::size_t, std::align_val_t a) noexcept { ::operator delete(p, a); }
void operator delete[](void* p, std::size_t, std::align_val_t a) noexcept { ::operator delete(p, a); }
void* operator new(std::size_t n, std::nothrow_t const&) noexcept { try { return ::operator new(n); } catch (...) { return nullptr; } }
void* operator new[](std::size_t n, std::nothrow_t const& t) noexcept { return ::operator new(n, t); }
void operator delete(void* p, std::nothrow_t const&) noexcept { ::operator delete(p); }
void operator delete[](void* p, std::nothrow_t const&) noexcept { ::operator delete(p); }
void* operator new(std::size_t n, std::align_val_t a, std::nothrow_t const&) noexcept { try { return ::operator new(n, a); } catch (...) { return nullptr; } }
void* operator new[](std::size_t n, std::align_val_t a, std::nothrow_t const& t) noexcept { return ::operator new(n, a, t); }
void operator delete(void* p, std::align_val_t a, std::nothrow_t const&) noexcept { ::operator delete(p, a); }
void operator delete[](void* p, std::align_val_t a, std::nothrow_t const&) noexcept { ::operator delete(p, a); }
