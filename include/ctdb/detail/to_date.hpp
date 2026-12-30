#pragma once
#include <ctdb/date.hpp>
#include <ctdb/ctdb.hpp>
#include <array>
#include <algorithm>
#include <ranges>
#include <span>
#include <charconv>
#include <string_view>

namespace ctdb::detail {
struct date_template_piece {char field{};std::size_t offset{},width{};};
struct date_template {std::array<date_template_piece,3> pieces{};std::size_t size{};std::string_view pattern;};
// Numeric Gregorian templates only. Reject unsupported template syntax at
// binding time rather than silently treating it as literal punctuation.
constexpr std::optional<date_template> numeric_date_template(std::string_view pattern) {
    date_template result{.pattern=pattern};unsigned fields{};
    auto matches=[&](std::size_t offset,std::string_view keyword) {
        if(keyword.size()>pattern.size()-offset)return false;
        auto const token=pattern.substr(offset,keyword.size());
        return token==keyword || std::ranges::equal(token,keyword,[](char a,char b){return a==char(b-'A'+'a');});
    };
    for(std::size_t i=0;i<pattern.size();) {
        char field{};std::size_t width{};unsigned mask{};
        if(matches(i,"YYYY")){field='Y';width=4;mask=1;}
        else if(matches(i,"MM")){field='M';width=2;mask=2;}
        else if(matches(i,"DD")){field='D';width=2;mask=4;}
        else if(pattern[i]=='-' || pattern[i]=='/' || pattern[i]=='.' || pattern[i]==' '){++i;continue;}
        else return {};
        if(fields&mask || result.size==result.pieces.size())return {};
        fields|=mask;result.pieces[result.size++]={field,i,width};i+=width;
    }
    if(fields!=7)return {};
    return result;
}
constexpr bool date_space(char c) {return std::string_view(" \t\r\n\v\f").contains(c);}
constexpr bool date_separator(char c) {
    return c>32 && c<127 && !(c>='a' && c<='z') && !(c>='A' && c<='Z') && !(c>='0' && c<='9');
}
constexpr std::expected<date_value,error> parse_numeric_date(std::string_view input,date_template const& model) {
    std::int32_t year{},month{},day{};std::size_t at{},pattern_at{};
    for(std::size_t index=0;index<model.size;++index) {
        auto const piece=model.pieces[index];
        for(;pattern_at<piece.offset;++pattern_at)if(at<input.size() && (date_space(input[at]) || date_separator(input[at])))++at;
        while(at<input.size() && date_space(input[at]))++at;
        if(at==input.size())break;
        bool const fixed=index+1<model.size && piece.offset+piece.width==model.pieces[index+1].offset;
        if(fixed && input.size()-at<piece.width)return std::unexpected(error::invalid_datetime_format);
        auto text=input.substr(at,fixed?piece.width:input.size()-at);
        auto const begin=text.data();
        // from_chars deliberately does not accept '+', so consume it explicitly.
        bool const plus=text.starts_with('+');if(plus)text.remove_prefix(1);
        if(text.empty() || (plus && (text.front()=='-' || text.front()=='+')))return std::unexpected(error::invalid_datetime_format);
        std::int32_t value{};auto const parsed=std::from_chars(text.data(),text.data()+text.size(),value);
        if(parsed.ec==std::errc::result_out_of_range)return std::unexpected(error::datetime_overflow);
        if(parsed.ec!=std::errc{} || (fixed && parsed.ptr!=begin+piece.width))return std::unexpected(error::invalid_datetime_format);
        at+=static_cast<std::size_t>(parsed.ptr-begin);
        if(piece.field=='Y')year=value;else if(piece.field=='M')month=value;else day=value;
        pattern_at=piece.offset+piece.width;
    }
    if(!year)year=-1;
    if(!month)month=1;
    if(!day)day=1;
    auto const result=make_date(year,month,day);
    if(!result)return std::unexpected(error::datetime_overflow);
    return *result;
}
}
