#include <ctdb/api.hpp>
struct Sample {
    [[= ctdb::primary_key{}]] unsigned sequence;
    double temperature;
};
inline constexpr ctdb::select_ge<Sample, ^^Sample::temperature, ^^Sample::sequence> warm;
int main() {
    ctdb::table<Sample, 4> samples;
    if (!samples.insert({1, 18.5}) || !samples.insert({2, 27.0})) return 1;
    unsigned sum = 0;
    warm.for_each(samples, 25.0, [&](auto const& row) { sum += row.sequence; });
    return sum == 2 ? 0 : 2;
}
