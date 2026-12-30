// Compile: g++-16 -std=c++26 -O2 -Wall -Wextra -Wpedantic this_file.cpp
#include <algorithm>
#include <array>
#include <charconv>
#include <compare>
#include <inplace_vector>
#include <numeric>
#include <ranges>
#include <span>
#include <string_view>

constexpr bool parameter_formatting() {
    for (unsigned local=0;local<32;++local) {
        char old[2]{static_cast<char>('0'+(local+1)/10),static_cast<char>('0'+(local+1)%10)};
        char modern[2]{};
        auto converted=std::to_chars(modern,modern+2,local+1);
        if(converted.ec!=std::errc{} || std::string_view(modern,converted.ptr)!=std::string_view(old+(local<9),local<9?1:2))return false;
    }
    return true;
}
static_assert(parameter_formatting());

constexpr bool algorithms() {
    std::array<unsigned,8> links{};
    auto const initialized=std::ranges::iota(links,1u);
    if(initialized.value!=9 || links.back()!=8)return false;
    struct entry { unsigned id; bool occupied; };
    std::array records{entry{1,false},entry{2,true},entry{3,false}};
    if(std::ranges::find(records,true,&entry::occupied)->id!=2)return false;
    if(!std::ranges::contains(records,3u,&entry::id))return false;
    std::array left{1u,2u,3u},right{2u,1u,3u};
    auto a=left|std::views::reverse,b=right|std::views::reverse;
    if(std::lexicographical_compare_three_way(a.begin(),a.end(),b.begin(),b.end())<=0)return false;
    std::ranges::swap(left,right);
    std::array<unsigned,3> copied{};
    std::ranges::copy(left,copied.begin());
    return copied==left;
}
static_assert(algorithms());
int main() {
    std::inplace_vector<int,1> values;
    if(!values.try_emplace_back(42) || values.try_emplace_back(7))return 1;
    // The prior size check in rowset::push also permits unchecked_emplace_back.
    values.clear(); values.unchecked_emplace_back(42);
    return values.front()!=42;
}
