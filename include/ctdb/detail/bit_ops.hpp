#pragma once
#include <ctdb/detail/integer_ops.hpp>
#include <ctdb/detail/string_ops.hpp>

namespace ctdb::detail {
constexpr error bit_failure(bit_error failure) {return failure==bit_error::length?error::bit_length_mismatch:error::invalid_text_representation;}
template<packed_bits T>constexpr std::expected<T,error> bit_input_value(std::string_view text,bool cast=false) {
    return T::parse(text,T::capacity,cast,!T::varying).transform_error([](auto failure){return failure==bit_error::length && T::varying?error::text_too_long:bit_failure(failure);});
}
template<packed_bits T>constexpr std::expected<T,error> bit_cast_value(bit_span value,bool cast=false) {
    if(!cast && (value.size>T::capacity || (!T::varying && value.size!=T::capacity)))return std::unexpected(T::varying?error::text_too_long:error::bit_length_mismatch);
    auto const count=std::min(value.size,T::capacity);
    T result(value.slice(0,count));
    if(cast && !T::varying)result.length=T::capacity;
    return result;
}
template<packed_bits T>constexpr bool append_bits(T& target,bit_span part) {
    if(part.size>T::capacity-target.size())return false;
    auto const offset=target.size();
    for(std::size_t i=0;i<part.size;++i)target.set(offset+i,part[i]);
    target.length=static_cast<typename T::size_type>(offset+part.size);return true;
}
template<packed_bits T>constexpr std::expected<T,error> concat_bits(bit_span first,bit_span second) {
    T result;result.length=0;
    if(!append_bits(result,first) || !append_bits(result,second))return std::unexpected(error::bit_length_mismatch);
    return result;
}
template<integer_operation Op,packed_bits T,class U>
constexpr std::expected<T,error> bit_operator(T const& first,U const& second) {
    if(first.size()>T::capacity)return std::unexpected(error::bit_length_mismatch);
    T result;result.length=first.length;
    auto const input=std::span(first.bytes).first(std::min((first.size()+7)/8,first.bytes.size()));
    auto const output=std::span(result.bytes).first(input.size());
    if constexpr(integer_shift(Op)) {
        auto const count=static_cast<std::int64_t>(second);
        bool const left=(Op==integer_operation::shift_left) != (count<0);
        auto const magnitude=count<0?static_cast<std::uint64_t>(-(count+1))+1:static_cast<std::uint64_t>(count);
        if(magnitude>=first.size())return result;
        auto const whole=static_cast<std::size_t>(magnitude/8);
        auto const partial=static_cast<unsigned>(magnitude%8);
        auto const positions=std::views::iota(std::size_t{0},output.size());
        if(left)std::ranges::transform(positions,output.begin(),[&](auto i) {
            auto const at=i+whole;
            unsigned const high=at<input.size()?input[at]:0;
            unsigned const low=at+1<input.size()?input[at+1]:0;
            return static_cast<unsigned char>((high<<partial) | (low>>(8-partial)));
        });
        else std::ranges::transform(positions,output.begin(),[&](auto i) {
            unsigned const low=i>=whole?input[i-whole]:0;
            unsigned const high=i>whole?input[i-whole-1]:0;
            return static_cast<unsigned char>((low>>partial) | (high<<(8-partial)));
        });
    } else if constexpr(integer_unary(Op)) {
        std::ranges::transform(first.bytes,result.bytes.begin(),[](auto a){return static_cast<unsigned char>(~a);});
        std::ranges::fill(std::span(result.bytes).subspan(input.size()),static_cast<unsigned char>(0));
    } else {
        if(first.size()!=second.size())return std::unexpected(error::bit_length_mismatch);
        std::ranges::transform(input,second.view().bytes,output.begin(),[](auto a,auto b) {
            if constexpr(Op==integer_operation::bit_and)return static_cast<unsigned char>(a&b);
            else if constexpr(Op==integer_operation::bit_or)return static_cast<unsigned char>(a|b);
            else return static_cast<unsigned char>(a^b);
        });
    }
    if(result.size()%8)output.back()&=static_cast<unsigned char>(0xffu<<(8-result.size()%8));
    return result;
}
struct bit_slice_counts {std::int64_t start{};std::optional<std::int32_t> extent;};
constexpr std::expected<bit_span,error> substring_bits(bit_span value,bit_slice_counts counts) {
    if(counts.extent && *counts.extent<0)return std::unexpected(error::substring_error);
    auto const start=std::max(counts.start,std::int64_t{1});
    auto const begin=static_cast<std::size_t>(std::min(start-1,static_cast<std::int64_t>(value.size)));
    auto const end=counts.extent?std::clamp(counts.start+*counts.extent-1,std::int64_t{0},static_cast<std::int64_t>(value.size)):static_cast<std::int64_t>(value.size);
    return value.slice(begin,static_cast<std::size_t>(std::max(end-static_cast<std::int64_t>(begin),std::int64_t{0})));
}
constexpr std::int32_t position_bits(bit_span value,bit_span pattern) {
    if(!value.size || pattern.size>value.size)return 0;
    for(std::size_t i=0;i<=value.size-pattern.size;++i)if(value.slice(i,pattern.size).compare(pattern)==0)return static_cast<std::int32_t>(i+1);
    return 0;
}
template<string_function Function,class Result>
constexpr std::expected<Result,error> bit_string_value(bit_span value,bit_span other,bit_slice_counts counts,std::int32_t replacement=0) {
    if constexpr(Function==string_function::bit_count) {
        std::int64_t count{};
        // Popcount complete bytes and mask the final byte; offset slices retain
        // their parent storage and need a boundary walk.
        if(!value.offset) {
            auto const complete=value.size/8;
            for(auto byte:value.bytes.first(complete))count+=std::popcount(byte);
            if(value.size%8)count+=std::popcount(static_cast<unsigned char>(value.bytes[complete] & (0xffu<<(8-value.size%8))));
        }
        else for(std::size_t i=0;i<value.size;++i)count+=value[i];
        return count;
    } else if constexpr(Function==string_function::length || Function==string_function::bit_length)return static_cast<Result>(value.size);
    else if constexpr(Function==string_function::octet_length)return static_cast<Result>((value.size+7)/8);
    else if constexpr(Function==string_function::strpos)return position_bits(value,other);
    else if constexpr(Function==string_function::substring)return substring_bits(value,counts).transform([](auto part){return Result(part);});
    else if constexpr(Function==string_function::get_bit || Function==string_function::set_bit) {
        if(counts.start<0 || static_cast<std::uint64_t>(counts.start)>=value.size)return std::unexpected(error::invalid_bit_index);
        if constexpr(Function==string_function::get_bit)return static_cast<Result>(value[static_cast<std::size_t>(counts.start)]);
        else {
            if(replacement!=0 && replacement!=1)return std::unexpected(error::invalid_parameter);
            Result result(value);result.set(static_cast<std::size_t>(counts.start),replacement);return result;
        }
    } else if constexpr(Function==string_function::overlay) {
        if(counts.start<=0)return std::unexpected(error::substring_error);
        auto const extent=counts.extent?static_cast<std::int64_t>(*counts.extent):static_cast<std::int64_t>(other.size);
        auto const end=counts.start+extent;
        if(!std::in_range<std::int32_t>(end))return std::unexpected(error::numeric_overflow);
        auto const first=static_cast<std::size_t>(std::min(counts.start-1,static_cast<std::int64_t>(value.size)));
        auto const last=static_cast<std::size_t>(std::clamp(end-1,std::int64_t{0},static_cast<std::int64_t>(value.size)));
        Result result;result.length=0;
        if(!append_bits(result,value.slice(0,first)) || !append_bits(result,other) || !append_bits(result,value.slice(last,value.size-last)))return std::unexpected(error::bit_length_mismatch);
        return result;
    } else static_assert(false,"ctdb: unsupported bit string operation");
}
constexpr bool bit_string_function(string_function f) {
    return f==string_function::length || f==string_function::bit_length || f==string_function::octet_length || f==string_function::strpos || f==string_function::substring || f==string_function::overlay || f==string_function::bit_count || f==string_function::get_bit || f==string_function::set_bit;
}
}
