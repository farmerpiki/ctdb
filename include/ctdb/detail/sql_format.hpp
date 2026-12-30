#pragma once
#include <ctdb/detail/scalar_text.hpp>
#include <ctdb/detail/text_input.hpp>
#include <ctdb/detail/sql_quote_keywords.hpp>
#include <algorithm>
#include <array>
#include <limits>
#include <optional>
#include <string_view>

namespace ctdb::detail {
// Source spans and argument positions are independent of SQL ASTs and row types.
struct format_piece {
    std::size_t begin{},size{},argument{};
    std::optional<std::size_t> width_argument{};
    std::int32_t width{};
    char conversion{};
    bool left{};
};
constexpr auto format_digits(std::string_view text,std::size_t& at)->std::expected<std::optional<std::int32_t>,error> {
    auto const begin=at;
    while(at<text.size() && text[at]>='0' && text[at]<='9')++at;
    if(at==begin)return std::optional<std::int32_t>{};
    std::int32_t value{};
    auto const parsed=std::from_chars(text.data()+begin,text.data()+at,value);
    if(parsed.ec!=std::errc{})return std::unexpected(error::numeric_overflow);
    return std::optional(value);
}
// One parser for static models and runtime format strings. Consumers can stop
// on their own capacity/error conditions without allocating a token collection.
constexpr status visit_format(std::string_view pattern,auto&& consume) {
    std::size_t at{},next_argument{};
    while(at<pattern.size()) {
        auto const begin=at;
        while(at<pattern.size() && pattern[at]!='%')++at;
        if(at!=begin)if(auto result=consume(format_piece{.begin=begin,.size=at-begin});!result)return result;
        if(at==pattern.size())break;
        if(++at==pattern.size())return std::unexpected(error::invalid_parameter);
        if(pattern[at]=='%') {
            if(auto result=consume(format_piece{.begin=at++,.size=1});!result)return result;
            continue;
        }
        format_piece piece;
        auto number=format_digits(pattern,at);
        if(!number)return std::unexpected(number.error());
        std::optional<std::size_t> argument;
        if(*number && at<pattern.size() && pattern[at]=='$') {
            if(**number==0)return std::unexpected(error::invalid_parameter);
            argument=static_cast<std::size_t>(**number-1);++at;number=std::optional<std::int32_t>{};
        }
        // Digits before '-' or '*' without a position marker cannot be widths.
        if(!*number && at<pattern.size() && pattern[at]=='-'){piece.left=true;++at;}
        if(!*number && at<pattern.size() && pattern[at]=='*') {
            ++at;auto const position=format_digits(pattern,at);
            if(!position)return std::unexpected(position.error());
            if(*position) {
                if(**position==0 || at==pattern.size() || pattern[at]!='$')return std::unexpected(error::invalid_parameter);
                piece.width_argument=static_cast<std::size_t>(**position-1);++at;
            } else piece.width_argument=next_argument;
            next_argument=*piece.width_argument+1;
        } else {
            if(!*number)number=format_digits(pattern,at);
            if(!number)return std::unexpected(number.error());
            piece.width=number->value_or(0);
        }
        if(at==pattern.size())return std::unexpected(error::invalid_parameter);
        piece.conversion=pattern[at++];
        if(piece.conversion!='s' && piece.conversion!='I' && piece.conversion!='L')return std::unexpected(error::invalid_parameter);
        piece.argument=argument.value_or(next_argument);next_argument=piece.argument+1;
        if(auto result=consume(piece);!result)return result;
    }
    return {};
}
template<std::size_t Capacity>struct format_model {
    std::array<format_piece,Capacity> pieces{};
    std::size_t size{};
    std::optional<error> failure;
};
template<std::size_t Capacity>constexpr auto parse_sql_format(std::string_view pattern) {
    format_model<Capacity> model;
    auto const result=visit_format(pattern,[&](format_piece piece)->status {
        if(model.size==Capacity)return std::unexpected(error::workspace_exhausted);
        model.pieces[model.size++]=piece;return {};
    });
    if(!result)model.failure=result.error();
    return model;
}
constexpr bool unquoted_identifier(std::string_view text) {
    if(text.empty() || !((text.front()>='a' && text.front()<='z') || text.front()=='_'))return false;
    if(!std::ranges::all_of(text,[](char c){return (c>='a' && c<='z') || (c>='0' && c<='9') || c=='_';}))return false;
    return !std::ranges::binary_search(sql_quote_keywords,text);
}
template<std::size_t Capacity,bool Checked=true>constexpr status append_quoted(text_builder<Capacity>& output,std::optional<std::string_view> text,char conversion) {
    if(!text) {
        if(conversion=='I')return std::unexpected(error::null_value_not_allowed);
        if(conversion=='L' && !output.append("NULL"))return std::unexpected(error::text_too_long);
        return {};
    }
    if constexpr(Checked)if(!valid_utf8(*text))return std::unexpected(error::invalid_text_encoding);
    if(conversion=='s' || (conversion=='I' && unquoted_identifier(*text))) {
        if(!output.append(*text))return std::unexpected(error::text_too_long);
        return {};
    }
    char const delimiter=conversion=='I'?'"':'\'';
    bool const backslashes=conversion=='L' && text->contains('\\');
    if(backslashes && !output.append("E"))return std::unexpected(error::text_too_long);
    if(!output.append(std::string_view(&delimiter,1)))return std::unexpected(error::text_too_long);
    std::size_t begin{};
    for(std::size_t at=0;at<text->size();++at)if((*text)[at]==delimiter || (backslashes && (*text)[at]=='\\')) {
        if(!output.append(text->substr(begin,at-begin)) || !output.append(text->substr(at,1)))return std::unexpected(error::text_too_long);
        begin=at;
    }
    if(!output.append(text->substr(begin)) || !output.append(std::string_view(&delimiter,1)))return std::unexpected(error::text_too_long);
    return {};
}
template<std::size_t Capacity,bool Checked=true>constexpr status append_format_value(text_builder<Capacity>& output,std::optional<std::string_view> text,format_piece piece) {
    if(piece.width==std::numeric_limits<std::int32_t>::min())return std::unexpected(error::numeric_overflow);
    auto const begin=output.value.length;
    if(auto result=append_quoted<Capacity,Checked>(output,text,piece.conversion);!result)return result;
    auto const count=utf8_count(std::string_view(output.value).substr(begin));
    auto const width=static_cast<std::size_t>(piece.width<0?-piece.width:piece.width);
    if(width<=count)return {};
    auto const padding=width-count;
    if(padding>Capacity-output.value.length)return std::unexpected(error::text_too_long);
    auto const bytes=output.value.length-begin;
    output.value.length+=padding;
    auto target=std::span(output.value.bytes).subspan(begin,bytes+padding);
    if(piece.left || piece.width<0)std::ranges::fill(target.last(padding),' ');
    else {
        // Copy backward permits this overlap. Work scales with the value plus
        // one padding fill, without rotating the entire padded field.
        std::ranges::copy_backward(target.first(bytes),target.end());
        std::ranges::fill(target.first(padding),' ');
    }
    return {};
}
}
