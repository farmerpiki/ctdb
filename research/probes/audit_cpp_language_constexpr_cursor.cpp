#include <ctdb/transactions.hpp>
// Define EXPECT_CONSTEXPR_CURSOR to demonstrate the current missing boundary.
#ifdef EXPECT_CONSTEXPR_CURSOR
static_assert([] {
    std::array<unsigned char,8> bytes{};
    ctdb::detail::disk::byte_writer output{bytes};
    output.number(0x0102030405060708ULL);
    return output.good && bytes[0]==8 && bytes[7]==1;
}());
#endif
// C++26/GCC16 supports the operations used by byte_cursor itself.
static_assert([] {
    std::array<unsigned char,8> bytes{};
    auto view=std::span(bytes);
    std::uint64_t value=0x0102030405060708ULL;
    for(unsigned i=0;i<8;++i)view[i]=static_cast<unsigned char>(value>>(8*i));
    return bytes[0]==8 && bytes[7]==1;
}());
int main() {}
