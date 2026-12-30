// g++-16 -std=c++26 research/probes/audit_c_interfaces_charconv.cpp -o /tmp/audit-c-charconv
#include <array>
#include <bit>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <limits>
#include <print>
#include <string_view>
int main() {
    for (std::string_view text : {"garbage", "2trailing", "-1", "4294967296"}) {
        unsigned old = std::strtoul(text.data(), nullptr, 10), modern{};
        auto converted = std::from_chars(text.data(), text.data() + text.size(), modern);
        std::println("input={} strtoul->unsigned={} from_chars_valid={}", text, old,
            converted.ec == std::errc{} && converted.ptr == text.data() + text.size());
    }
    constexpr std::array values{0.1, -0.0, std::numeric_limits<double>::denorm_min(), std::numeric_limits<double>::max()};
    for (double v : values) {
        std::array<char, 64> bytes{};
        auto encoded = std::to_chars(bytes.data(), bytes.data() + bytes.size(), v);
        double decoded{};
        auto read = std::from_chars(bytes.data(), encoded.ptr, decoded);
        if (encoded.ec != std::errc{} || read.ec != std::errc{} || read.ptr != encoded.ptr ||
            std::bit_cast<std::uint64_t>(v) != std::bit_cast<std::uint64_t>(decoded)) return 1;
    }
    std::array<char, 8> path{};
    auto formatted = std::format_to_n(path.data(), path.size()-1, "{}/wal", "/tmp/example");
    std::println("format_to_n truncation detected={}; float sample roundtrips passed", formatted.size >= path.size());
}
