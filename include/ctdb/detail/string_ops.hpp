#pragma once
#include <limits>
#include <ctdb/ctdb.hpp>
#include <algorithm>
#include <cstdint>

namespace ctdb::detail {
enum class string_function { get_bit, set_bit, bit_count, none, lower, upper, ascii, starts_with, length, octet_length, bit_length, strpos, ltrim, rtrim, btrim, left, right, substring, split_part, overlay, replace, translate, reverse, repeat, lpad, rpad, pattern_substring, substring_dispatch };
constexpr bool string_padding(string_function f) {return f==string_function::lpad || f==string_function::rpad;}
constexpr bool string_edit(string_function f) {
    return f==string_function::overlay || f==string_function::replace || f==string_function::translate ||
        f==string_function::reverse || f==string_function::repeat || string_padding(f);
}
constexpr bool string_owns(string_function f) {return f==string_function::lower || f==string_function::upper || string_edit(f);}
constexpr bool string_predicate(string_function f) {return f==string_function::starts_with;}
constexpr bool string_count(string_function f) {
    return f==string_function::get_bit || f==string_function::bit_count || f==string_function::ascii || f==string_function::length || f==string_function::octet_length || f==string_function::bit_length || f==string_function::strpos;
}
constexpr bool string_slice(string_function f) {return f==string_function::left || f==string_function::right || f==string_function::substring;}
// Argument roles are shared by binding and parameter inference.
constexpr bool string_integer_argument(string_function f,std::size_t index) {
    if(index==1)return f==string_function::get_bit || f==string_function::set_bit || string_slice(f) || string_padding(f) || f==string_function::repeat;
    return index==3 || (index==2 && (f==string_function::set_bit)) || (index==2 && (f==string_function::substring || f==string_function::split_part || f==string_function::overlay));
}
constexpr bool string_trim(string_function f) {return f==string_function::ltrim || f==string_function::rtrim || f==string_function::btrim;}
constexpr string_function string_function_named(std::string_view name) {
    if(name=="lower")return string_function::lower;
    if(name=="upper")return string_function::upper;
    if(name=="ascii")return string_function::ascii;
    if(name=="starts_with")return string_function::starts_with;
    if(name=="length" || name=="char_length" || name=="character_length")return string_function::length;
    if(name=="octet_length")return string_function::octet_length;
    if(name=="bit_length")return string_function::bit_length;
    if(name=="strpos" || name=="position")return string_function::strpos;
    if(name=="ltrim")return string_function::ltrim;
    if(name=="rtrim")return string_function::rtrim;
    if(name=="btrim" || name=="trim")return string_function::btrim;
    if(name=="substring" || name=="substr")return string_function::substring;
    if(name=="split_part")return string_function::split_part;
    if(name=="left")return string_function::left;
    if(name=="right")return string_function::right;
    if(name=="overlay")return string_function::overlay;
    if(name=="replace")return string_function::replace;
    if(name=="translate")return string_function::translate;
    if(name=="reverse")return string_function::reverse;
    if(name=="repeat")return string_function::repeat;
    if(name=="lpad")return string_function::lpad;
    if(name=="rpad")return string_function::rpad;
    return string_function::none;
}
// Operates on validated UTF-8; the checked entry validates before publication.
// Returned slices refer to the original input, including empty slices.
constexpr std::size_t utf8_count(std::string_view value) {
    return static_cast<std::size_t>(std::ranges::count_if(value,[](unsigned char byte){
        return (byte & 0xc0)!=0x80;
    }));
}
constexpr std::size_t utf8_offset(std::string_view value,std::size_t count) {
    std::size_t at{};
    while(count-- && at<value.size())at=read_utf8(value,at).next;
    return at;
}
// Fill by doubling complete prefixes. Every copy is disjoint and the final
// prefix may be partial. Both constant REPEAT and runtime editing reuse this.
constexpr void repeat_bytes(std::string_view pattern,std::span<char> output) {
    if(output.empty())return;
    auto filled=std::min(pattern.size(),output.size());
    if(!filled)return;
    std::ranges::copy(pattern.substr(0,filled),output.begin());
    while(filled<output.size()) {
        auto const count=std::min(filled,output.size()-filled);
        std::ranges::copy(output.first(count),output.begin()+static_cast<std::ptrdiff_t>(filled));
        filled+=count;
    }
}
struct string_edit_arguments {
    std::string_view value{},other{},replacement{};
    std::int32_t count{};
    std::optional<std::int32_t> extent{};
};
template<std::size_t Capacity>struct text_builder {
    text_value<Capacity> value;
    constexpr bool append(std::string_view part) {
        if(part.size()>Capacity-value.length)return false;
        std::ranges::copy(part,value.bytes.begin()+static_cast<std::ptrdiff_t>(value.length));
        value.length+=part.size();return true;
    }
};
template<string_function Function,std::size_t Capacity,bool Checked=true>
constexpr auto edit_string(string_edit_arguments const& args)->std::expected<text_value<Capacity>,error> {
    static_assert(string_owns(Function));
    auto const [value,other,replacement,count,extent]=args;
    if constexpr(Checked) {
        if(!valid_utf8(value))return std::unexpected(error::invalid_text_encoding);
        if constexpr(Function==string_function::overlay || Function==string_function::replace || Function==string_function::translate || string_padding(Function))
            if(!valid_utf8(other))return std::unexpected(error::invalid_text_encoding);
        if constexpr(Function==string_function::replace || Function==string_function::translate)
            if(!valid_utf8(replacement))return std::unexpected(error::invalid_text_encoding);
    }
    text_builder<Capacity> out;
    if constexpr(Function==string_function::lower || Function==string_function::upper) {
        if(value.size()>Capacity)return std::unexpected(error::text_too_long);
        out.value.length=value.size();
        std::ranges::transform(value,out.value.bytes.begin(),[](char c) {
            if constexpr(Function==string_function::lower)return c>='A' && c<='Z'?static_cast<char>(c+('a'-'A')):c;
            else return c>='a' && c<='z'?static_cast<char>(c-('a'-'A')):c;
        });
    } else if constexpr(Function==string_function::repeat) {
        auto const copies=count<=0?std::size_t{}:static_cast<std::size_t>(count);
        if(!value.empty() && copies>Capacity/value.size())return std::unexpected(error::text_too_long);
        out.value.length=value.size()*copies;
        repeat_bytes(value,std::span(out.value.bytes).first(out.value.length));
    } else if constexpr(Function==string_function::overlay) {
        if(count<=0)return std::unexpected(error::substring_error);
        auto const length=extent?std::int64_t(*extent):static_cast<std::int64_t>(utf8_count(other));
        auto const suffix=std::int64_t(count)+length;
        if(suffix>std::numeric_limits<std::int32_t>::max() || suffix<std::numeric_limits<std::int32_t>::min())
            return std::unexpected(error::numeric_overflow);
        auto const first=value.substr(0,utf8_offset(value,static_cast<std::size_t>(count-1)));
        auto const last=value.substr(utf8_offset(value,static_cast<std::size_t>(std::max(suffix,std::int64_t{1})-1)));
        if(!out.append(first) || !out.append(other) || !out.append(last))return std::unexpected(error::text_too_long);
    } else if constexpr(Function==string_function::replace) {
        std::size_t begin{};
        if(!other.empty())for(auto at=value.find(other);at!=value.npos;at=value.find(other,begin)) {
            if(!out.append(value.substr(begin,at-begin)) || !out.append(replacement))return std::unexpected(error::text_too_long);
            begin=at+other.size();
        }
        if(!out.append(value.substr(begin)))return std::unexpected(error::text_too_long);
    } else if constexpr(Function==string_function::reverse) {
        if(value.size()>Capacity)return std::unexpected(error::text_too_long);
        out.value.length=value.size();
        for(std::size_t at=0,remaining=value.size();at<value.size();) {
            auto const next=read_utf8(value,at).next;remaining-=next-at;
            std::ranges::copy(value.substr(at,next-at),out.value.bytes.begin()+static_cast<std::ptrdiff_t>(remaining));
            at=next;
        }
    } else if constexpr(Function==string_function::translate) {
        for(std::size_t at=0;at<value.size();) {
            auto const next=read_utf8(value,at).next;
            auto const character=value.substr(at,next-at);
            auto const match=other.find(character);
            if(match==other.npos) {if(!out.append(character))return std::unexpected(error::text_too_long);}
            else {
                auto const position=utf8_count(other.substr(0,match));
                auto const target=utf8_offset(replacement,position);
                if(target<replacement.size() && !out.append(replacement.substr(target,read_utf8(replacement,target).next-target)))
                    return std::unexpected(error::text_too_long);
            }
            at=next;
        }
    } else {
        static_assert(string_padding(Function));
        auto const target=count<=0?std::size_t{}:static_cast<std::size_t>(count);
        auto const prefix=value.substr(0,utf8_offset(value,target));
        auto const missing=target-utf8_count(prefix);
        auto const width=utf8_count(other);
        auto const tail=width?utf8_offset(other,missing%width):0;
        auto const copies=width?missing/width:0;
        if(prefix.size()>Capacity || tail>Capacity-prefix.size() || (!other.empty() && copies>(Capacity-prefix.size()-tail)/other.size()))
            return std::unexpected(error::text_too_long);
        auto const padding=copies*other.size()+tail;
        out.value.length=prefix.size()+padding;
        auto bytes=std::span(out.value.bytes).first(out.value.length);
        if constexpr(Function==string_function::lpad) {
            repeat_bytes(other,bytes.first(padding));
            std::ranges::copy(prefix,bytes.begin()+static_cast<std::ptrdiff_t>(padding));
        } else {
            std::ranges::copy(prefix,bytes.begin());repeat_bytes(other,bytes.subspan(prefix.size()));
        }
    }
    return out.value;
}
template<string_function Function,bool Checked=true>
constexpr auto string_value(std::string_view value,std::string_view other=" ",std::int32_t count=0,std::optional<std::int32_t> extent={})
    -> std::expected<std::conditional_t<string_predicate(Function),bool,std::conditional_t<string_count(Function),std::int32_t,std::string_view>>,error> {
    constexpr bool bytes=Function==string_function::octet_length || Function==string_function::bit_length;
    if constexpr(Checked && !bytes) {
        if(!valid_utf8(value))return std::unexpected(error::invalid_text_encoding);
        if constexpr(Function==string_function::strpos || Function==string_function::split_part || string_trim(Function) || string_predicate(Function))
            if(!valid_utf8(other))return std::unexpected(error::invalid_text_encoding);
    }
    if constexpr(string_predicate(Function))return value.starts_with(other);
    else if constexpr(Function==string_function::ascii)return value.empty()?std::int32_t{0}:static_cast<std::int32_t>(read_utf8(value,0).value);
    else if constexpr(string_count(Function)) {
        std::size_t result{};
        if constexpr(bytes) {
            constexpr std::size_t scale=Function==string_function::bit_length?8:1;
            if constexpr(Checked)if(value.size()>std::size_t(std::numeric_limits<std::int32_t>::max())/scale)return std::unexpected(error::numeric_overflow);
            result=value.size()*scale;
        } else if constexpr(Function==string_function::length)result=utf8_count(value);
        else {
            auto const at=value.find(other);
            result=at==value.npos?0:utf8_count(value.substr(0,at))+1;
        }
        if constexpr(Checked)if(result>std::size_t(std::numeric_limits<std::int32_t>::max()))return std::unexpected(error::numeric_overflow);
        return static_cast<std::int32_t>(result);
    } else if constexpr(Function==string_function::substring) {
        if constexpr(Checked)if(extent && *extent<0)return std::unexpected(error::substring_error);
        // Widen before adding: PostgreSQL permits an endpoint past std::numeric_limits<std::int32_t>::max().
        auto const start=std::max(std::int64_t(count),std::int64_t{1});
        auto const begin=utf8_offset(value,static_cast<std::size_t>(start-1));
        if(!extent)return value.substr(begin);
        auto const end=std::max(std::int64_t(count)+*extent,std::int64_t{1});
        auto const finish=begin+utf8_offset(value.substr(begin),static_cast<std::size_t>(std::max(end-start,std::int64_t{0})));
        return value.substr(begin,finish-begin);
    } else if constexpr(Function==string_function::split_part) {
        if constexpr(Checked)if(!count)return std::unexpected(error::invalid_parameter);
        if(other.empty())return count==1 || count==-1?value:value.substr(value.size());
        std::size_t target{};
        if(count>0)target=static_cast<std::size_t>(count);
        else {
            // Count forward, even for negative indexes: reverse searching would
            // split overlapping delimiters differently (e.g. 'aaa' on 'aa').
            std::size_t fields=1;
            for(auto at=value.find(other);at!=value.npos;at=value.find(other,at+other.size()))++fields;
            auto const back=static_cast<std::size_t>(-std::int64_t(count));
            if(back>fields)return value.substr(value.size());
            target=fields-back+1;
        }
        std::size_t begin{};
        for(std::size_t field=1;;++field) {
            auto const end=value.find(other,begin);
            if(field==target)return value.substr(begin,end==value.npos?value.size()-begin:end-begin);
            if(end==value.npos)return value.substr(value.size());
            begin=end+other.size();
        }
    } else if constexpr(string_slice(Function)) {
        if constexpr(Function==string_function::left) {
            if(count>=0)return value.substr(0,utf8_offset(value,static_cast<std::size_t>(count)));
        } else {
            if(count<0)return value.substr(utf8_offset(value,static_cast<std::size_t>(-std::int64_t(count))));
        }
        auto const length=static_cast<std::int64_t>(utf8_count(value));
        auto const keep=std::clamp(count<0?length+count:std::int64_t(count),std::int64_t{0},length);
        if constexpr(Function==string_function::left)return value.substr(0,utf8_offset(value,keep));
        else return value.substr(utf8_offset(value,length-keep));
    } else {
        static_assert(string_trim(Function));
        if constexpr(Function==string_function::ltrim) {
            std::size_t first{};
            while(first<value.size()) {
                auto const next=read_utf8(value,first).next;
                if(other.find(value.substr(first,next-first))==other.npos)break;
                first=next;
            }
            return value.substr(first);
        } else {
            std::size_t first=value.size(),last{};
            for(std::size_t at=0;at<value.size();) {
                auto const next=read_utf8(value,at).next;
                if(other.find(value.substr(at,next-at))==other.npos) {
                    first=std::min(first,at);last=next;
                }
                at=next;
            }
            if constexpr(Function==string_function::rtrim)return value.substr(0,last);
            else return first==value.size()?value.substr(value.size()):value.substr(first,last-first);
        }
    }
}
}
