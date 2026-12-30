#include <ctdb/exact_integer.hpp>
int main() {
    ctdb::numeric_integer a{1}, b{2}, result;
    ctdb::numeric_integer::add(a, b, result);
    ctdb::numeric_integer::subtract(a, b, result);
    ctdb::numeric_integer::multiply(a, b, result);
}
