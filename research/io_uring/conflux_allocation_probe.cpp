#include <conflux/work/root/tasks.hxx>
#include <cstdio>
#include "../../tests/allocation_probe.hpp"
int main() {
    allocation_probe::scope tracked;
    auto [task, source] = conflux::work::root::make_task_source<int>(
        conflux::work::root::SubmitOptions{.enable_cancellation=false});
    if (!source.try_set_value(conflux::work::root::Success<int>{42})) return 1;
    std::printf("task source: %zu C++ allocations, %zu C allocations\n",
        allocation_probe::observed.cpp_allocations, allocation_probe::observed.c_allocations);
}
