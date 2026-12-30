// g++-16 -std=c++26 -freflection -Iinclude research/probes/audit_c_interfaces_resources.cpp -o /tmp/audit-c-resources
#include <ctdb/persistence.hpp>
#include <print>
#include <type_traits>
int main() {
    using ctdb::detail::disk::descriptor;
    static_assert(std::is_copy_assignable_v<descriptor>);
    int original = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
    int shared = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
    if (original < 0 || shared < 0) return 2;
    {
        descriptor a(original), b(shared);
        a = b;
    }
    bool leaked = ::fcntl(original, F_GETFD) >= 0;
    bool closed = ::fcntl(shared, F_GETFD) < 0;
    if (leaked) ::close(original);
    ctdb::detail::disk::path_parts parts;
    if (!parts.assign("/tmp/long-name") || !parts.assign("/x/a")) return 3;
    std::println("copy assignment leaked original={}, shared closed={}", leaked, closed);
    std::println("reassigned directory='{}', filename='{}'", parts.directory.data(), parts.filename.data());
    return leaked && closed && std::string_view(parts.directory.data()) == "/xmp"
        && std::string_view(parts.filename.data()) == "aong-name" ? 0 : 1;
}
