#include <conflux/work/uring_executor.hxx>
#include <conflux/file_io.hxx>
int main() {
    auto executor = conflux::work::try_make_uring_executor({});
    return executor ? 0 : 1;
}
