#include <array>
#include <meta>
#include <string_view>
#include <type_traits>
#include <vector>

struct primary_key {};
struct Row {
    [[= primary_key{}]] int id;
    double amount;
};

consteval auto reflected_columns() {
    return std::meta::nonstatic_data_members_of(
        ^^Row, std::meta::access_context::current());
}
static_assert(reflected_columns().size() == 2);
static_assert(std::meta::identifier_of(reflected_columns()[0]) == "id");
static_assert(std::meta::type_of(reflected_columns()[1]) == ^^double);
constexpr auto annotations = std::define_static_array(
    std::meta::annotations_of(^^Row::id));
static_assert(annotations.size() == 1);
static_assert((std::meta::extract<primary_key>(annotations[0]), true));
static_assert(std::is_same_v<
    decltype(std::meta::extract<primary_key>(annotations[0])), primary_key>);

constexpr double sum(Row const& row) {
    double result = 0;
    template for (constexpr auto member : std::define_static_array(reflected_columns())) {
        result += row.[:member:];
    }
    return result;
}
static_assert(sum(Row{2, 3.5}) == 5.5);

struct Projection;
consteval {
    std::meta::define_aggregate(^^Projection, std::array{
        std::meta::data_member_spec(^^int, {.name = "id"}),
        std::meta::data_member_spec(^^double, {.name = "amount"})
    });
}
static_assert(Projection{7, 4.5}.id == 7);
static_assert(std::is_same_v<decltype(Projection::amount), double>);

constexpr auto ids = std::define_static_array(std::array{1, 2, 3});
static_assert(ids.size() == 3 && ids[1] == 2);
constexpr auto name = std::define_static_string("amount");
static_assert(std::string_view(name) == "amount");

int main() {
    Row row{2, 3.5};
    Projection projected{row.id, row.amount};
    return sum(row) == 5.5 && projected.id == 2 ? 0 : 1;
}
