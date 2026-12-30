#pragma once
#ifndef CTDB_USE_MODULES
#include <string_view>
#endif
#include <ctdb/query_api.hpp>
constexpr bool matches(auto const& bytes,std::string_view hex) {
    constexpr std::string_view digits="0123456789abcdef";
    if(hex.size()!=bytes.size()*2)return false;
    for(std::size_t i=0;i<bytes.size();++i) {
        auto const byte=static_cast<unsigned char>(bytes[i]);
        if(hex[2*i]!=digits[byte>>4] || hex[2*i+1]!=digits[byte&15])return false;
    }
    return true;
}
