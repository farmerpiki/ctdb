#pragma once
#include <array>
#include <algorithm>
#include <ranges>
#include <span>
#include <charconv>
#include <compare>
#include <concepts>
#include <cstdint>
#include <expected>
#include <limits>
#include <string_view>

namespace ctdb {
namespace detail {
template<std::size_t Capacity> struct decimal_division {
    std::array<char,Capacity+1> quotient{},remainder{};
    std::size_t quotient_size{},remainder_size{};
    constexpr std::string_view quotient_digits() const {return {quotient.data(),quotient_size};}
    constexpr std::string_view remainder_digits() const {return {remainder.data(),remainder_size};}
};

// Schoolbook decimal division with bounded inline storage. Both callers work
// with canonical unsigned coefficient digits; extra_zeroes shifts the dividend.
template<std::size_t Capacity>
constexpr std::expected<decimal_division<Capacity>,std::errc>
divide_digits(std::string_view numerator,std::string_view denominator,std::size_t extra_zeroes) {
    if(denominator.empty() || denominator=="0")return std::unexpected(std::errc::invalid_argument);
    decimal_division<Capacity> result;
    auto greater_equal=[&] {
        auto const current=result.remainder_digits();
        return current.size()>denominator.size() || (current.size()==denominator.size() && current>=denominator);
    };
    for(std::size_t i=0;i<numerator.size()+extra_zeroes;++i) {
        auto const digit=i<numerator.size()?numerator[i]:'0';
        if(result.remainder_size || digit!='0')result.remainder[result.remainder_size++]=digit;
        unsigned quotient_digit=0;
        while(greater_equal()) {
            if(quotient_digit==9)return std::unexpected(std::errc::result_out_of_range);
            int borrow=0;
            for(std::size_t j=0;j<denominator.size();++j) {
                auto const at=result.remainder_size-1-j;
                auto const difference=(result.remainder[at]-'0')-(denominator[denominator.size()-1-j]-'0')-borrow;
                borrow=difference<0;
                result.remainder[at]=static_cast<char>('0'+difference+10*borrow);
            }
            for(auto at=result.remainder_size-denominator.size();borrow && at>0;) {
                --at;
                borrow=result.remainder[at]=='0';
                result.remainder[at]=borrow?'9':static_cast<char>(result.remainder[at]-1);
            }
            auto const current=result.remainder_digits();
            auto const first=current.find_first_not_of('0');
            if(first==current.npos)result.remainder_size=0;
            else if(first) {
                std::shift_left(result.remainder.begin(),result.remainder.begin()+result.remainder_size,first);
                result.remainder_size-=first;
            }
            ++quotient_digit;
        }
        if(quotient_digit || result.quotient_size) {
            if(result.quotient_size==Capacity)return std::unexpected(std::errc::result_out_of_range);
            result.quotient[result.quotient_size++]=static_cast<char>('0'+quotient_digit);
        }
    }
    if(!result.quotient_size)result.quotient[result.quotient_size++]='0';
    return result;
}

template<std::size_t Capacity>
constexpr bool round_half_away(decimal_division<Capacity>& value,std::string_view denominator) {
    std::array<char,Capacity+2> doubled{};
    auto size=value.remainder_size;
    int carry=0;
    for(auto i=size;i-- > 0;) {
        auto const digit=2*(value.remainder[i]-'0')+carry;
        // One unsigned decimal digit always fits in this one-byte destination.
        std::to_chars(doubled.data()+i,doubled.data()+i+1,static_cast<unsigned>(digit)%10);
        carry=digit/10;
    }
    if(carry) {
        std::shift_right(doubled.begin(),doubled.begin()+size+1,1);
        doubled.front()=static_cast<char>('0'+carry);++size;
    }
    auto const twice=std::string_view(doubled.data(),size);
    if(twice.size()<denominator.size() || (twice.size()==denominator.size() && twice<denominator))return true;
    for(auto i=value.quotient_size;i-- > 0;) {
        if(value.quotient[i]!='9') {++value.quotient[i];return true;}
        value.quotient[i]='0';
        if(i==0) {
            if(value.quotient_size==Capacity)return false;
            std::shift_right(value.quotient.begin(),value.quotient.begin()+value.quotient_size+1,1);
            value.quotient.front()='1';++value.quotient_size;
        }
    }
    return true;
}
}

// Integer-valued NUMERIC: signed int128 normally, inline base-10^9 limbs on
// overflow. Capacity is a resource bound, not wraparound or saturation.
template<std::size_t Limbs = 16>
class exact_integer {
    static_assert(Limbs >= 5);
    static constexpr std::uint32_t base = 1'000'000'000;
    using magnitude = std::array<std::uint32_t, 2 * Limbs>;
    union storage {
        __int128_t small;
        std::array<std::uint32_t, Limbs> large;
        constexpr storage() : small{} {}
    } data_;
    std::uint16_t size_{}; // zero selects int128
    bool negative_{};
    static_assert(Limbs <= 32767);

    constexpr bool negative() const { return size_ ? negative_ : data_.small < 0; }
    constexpr magnitude digits() const {
        magnitude result{};
        if (size_) {
            std::ranges::copy(std::span(data_.large).first(size_),result.begin());
        } else {
            auto value=static_cast<__uint128_t>(data_.small);
            if (data_.small<0) value=0-value;
            for (std::size_t i=0;value;++i,value/=base) result[i]=value%base;
        }
        return result;
    }
    static constexpr std::size_t length(magnitude const& value) {
        auto const last=std::ranges::find_last_if(value,[](auto digit){return digit!=0;});
        return last.empty()?0:static_cast<std::size_t>(last.begin()-value.begin())+1;
    }
    static constexpr std::strong_ordering compare_magnitude(magnitude const& a,magnitude const& b) {
        auto left=a | std::views::reverse,right=b | std::views::reverse;
        return std::lexicographical_compare_three_way(left.begin(),left.end(),right.begin(),right.end());
    }
    static constexpr bool store(magnitude const& value,bool negative,exact_integer& out) {
        auto n=length(value);
        if(n>Limbs) return false;
        __uint128_t small{};
        auto const limit=(__uint128_t{1}<<127)-(negative?0:1);
        bool fits=true;
        for(auto i=n;i--;) {
            if(small>(limit-value[i])/base) {fits=false;break;}
            small=small*base+value[i];
        }
        exact_integer result;
        if(fits) {
            // Avoid conversion of an out-of-range unsigned value to signed.
            result.data_.small=negative && small ? -static_cast<__int128_t>(small-1)-1 : static_cast<__int128_t>(small);
        } else {
            result.data_.large={};
            std::ranges::copy(std::span(value).first(n),result.data_.large.begin());
            result.size_=n; result.negative_=negative;
        }
        out=result; return true;
    }
    static constexpr bool combine(exact_integer const& a,exact_integer const& b,bool subtract,exact_integer& out) {
        if(!a.size_ && !b.size_) {
            __int128_t value;
            bool overflow=subtract ? __builtin_sub_overflow(a.data_.small,b.data_.small,&value)
                                   : __builtin_add_overflow(a.data_.small,b.data_.small,&value);
            if(!overflow) {out=exact_integer(value);return true;}
        }
        auto left=a.digits(),right=b.digits(); magnitude result{};
        bool sign=a.negative(),other=b.negative()!=subtract;
        if(sign==other) {
            std::uint64_t carry{};
            for(std::size_t i=0;i<result.size();++i) {
                auto v=std::uint64_t(left[i])+right[i]+carry;
                result[i]=v%base;carry=v/base;
            }
        } else {
            if(compare_magnitude(left,right)<0) {std::ranges::swap(left,right);sign=other;}
            std::int64_t borrow{};
            for(std::size_t i=0;i<result.size();++i) {
                auto v=std::int64_t(left[i])-right[i]-borrow;
                borrow=v<0;result[i]=v+(borrow?base:0);
            }
        }
        return store(result,sign,out);
    }
public:
    static constexpr std::size_t decimal_capacity=9*Limbs;
    constexpr exact_integer() noexcept=default;
    // Copy the active representation only; common values do not copy limb storage.
    constexpr exact_integer(exact_integer const& other) noexcept { *this=other; }
    constexpr exact_integer& operator=(exact_integer const& other) noexcept {
        if(this==&other) return *this;
        if(other.size_) data_.large=other.data_.large;
        else data_.small=other.data_.small;
        size_=other.size_;negative_=other.negative_;return *this;
    }
    template<class T> requires (std::signed_integral<T> || std::same_as<T,__int128_t>)
    constexpr exact_integer(T value) noexcept {data_.small=static_cast<__int128_t>(value);}
    constexpr bool is_small() const {return size_==0;}
    [[nodiscard("check numeric capacity failure")]] static constexpr bool add(exact_integer const& a,exact_integer const& b,exact_integer& out) {return combine(a,b,false,out);}
    [[nodiscard("check numeric capacity failure")]] static constexpr bool subtract(exact_integer const& a,exact_integer const& b,exact_integer& out) {return combine(a,b,true,out);}
    [[nodiscard("check numeric capacity failure")]] static constexpr bool multiply(exact_integer const& a,exact_integer const& b,exact_integer& out) {
        if(!a.size_ && !b.size_) {
            __int128_t value;
            if(!__builtin_mul_overflow(a.data_.small,b.data_.small,&value)) {out=exact_integer(value);return true;}
        }
        auto const left=a.digits(),right=b.digits();magnitude result{};
        auto const n=length(left),m=length(right);
        for(std::size_t i=0;i<n;++i) {
            std::uint64_t carry{};
            for(std::size_t j=0;j<m;++j) {
                auto v=std::uint64_t(left[i])*right[j]+result[i+j]+carry;
                result[i+j]=v%base;carry=v/base;
            }
            result[i+m]=carry;
        }
        return store(result,a.negative()!=b.negative(),out);
    }
private:
    template<bool Quotient> static constexpr bool divide_part(exact_integer const& a,exact_integer const& b,exact_integer& out) {
        if(b==exact_integer{})return false;
        if(!a.size_ && !b.size_) {
            if constexpr(!Quotient) {
                out=b.data_.small==-1?exact_integer{}:exact_integer(a.data_.small%b.data_.small);return true;
            } else if(a.data_.small!=std::numeric_limits<__int128_t>::min() || b.data_.small!=-1) {
                out=exact_integer(a.data_.small/b.data_.small);return true;
            }
        }
        std::array<char,decimal_capacity+1> left_buffer{},right_buffer{};
        auto const left_end=a.to_chars(left_buffer.data(),left_buffer.data()+left_buffer.size()).ptr;
        auto const right_end=b.to_chars(right_buffer.data(),right_buffer.data()+right_buffer.size()).ptr;
        std::string_view left(left_buffer.data(),left_end),right(right_buffer.data(),right_end);
        if(left.front()=='-')left.remove_prefix(1);
        if(right.front()=='-')right.remove_prefix(1);
        auto digits=detail::divide_digits<decimal_capacity>(left,right,0);
        if(!digits)return false;
        auto parsed=parse(Quotient?digits->quotient_digits():digits->remainder_size?digits->remainder_digits():std::string_view("0"));
        if(!parsed)return false;
        if((Quotient?a.negative()!=b.negative():a.negative()) && *parsed!=exact_integer{}) {
            exact_integer signed_value;
            if(!subtract(exact_integer{},*parsed,signed_value))return false;
            out=signed_value;
        } else out=*parsed;
        return true;
    }
public:
    [[nodiscard]] static constexpr bool divide(exact_integer const& a,exact_integer const& b,exact_integer& out) {return divide_part<true>(a,b,out);}
    [[nodiscard]] static constexpr bool remainder(exact_integer const& a,exact_integer const& b,exact_integer& out) {return divide_part<false>(a,b,out);}
    constexpr std::strong_ordering operator<=>(exact_integer const& other) const {
        if(!size_ && !other.size_) return data_.small<=>other.data_.small;
        if(negative()!=other.negative()) return negative()?std::strong_ordering::less:std::strong_ordering::greater;
        // Normalization guarantees every large magnitude exceeds every small
        // magnitude of the same sign. Compare only live limbs for large values.
        auto order=[&] {
            if(!size_) return std::strong_ordering::less;
            if(!other.size_) return std::strong_ordering::greater;
            if(auto length_order=size_<=>other.size_;length_order!=0) return length_order;
            auto left=std::span(data_.large).first(size_) | std::views::reverse;
            auto right=std::span(other.data_.large).first(other.size_) | std::views::reverse;
            return std::lexicographical_compare_three_way(left.begin(),left.end(),right.begin(),right.end());
        }();
        return negative()?0<=>order:order;
    }
    constexpr bool operator==(exact_integer const& other) const {return (*this<=>other)==0;}
    [[nodiscard]] static constexpr std::expected<exact_integer,std::errc> parse(std::string_view text) {
        bool negative=false;
        if(!text.empty() && (text.front()=='-' || text.front()=='+')) {negative=text.front()=='-';text.remove_prefix(1);}
        if(text.empty()) return std::unexpected(std::errc::invalid_argument);
        auto const first=text.find_first_not_of('0');
        if(first==std::string_view::npos)return exact_integer{};
        text.remove_prefix(first);
        if(text.size()>decimal_capacity)return std::unexpected(std::errc::result_out_of_range);
        magnitude value{};
        // Parse at most nine digits per limb. The final store also selects the
        // int128 representation; no big-integer arithmetic is needed to parse.
        for(std::size_t i=0,end=text.size();end;++i) {
            auto const begin=end>9?end-9:0;
            auto const converted=std::from_chars(text.data()+begin,text.data()+end,value[i]);
            if(converted.ec!=std::errc{} || converted.ptr!=text.data()+end)
                return std::unexpected(std::errc::invalid_argument);
            end=begin;
        }
        exact_integer result;
        if(!store(value,negative,result))return std::unexpected(std::errc::result_out_of_range);
        return result;
    }
    [[nodiscard]] constexpr std::to_chars_result to_chars(char* first,char* last) const {
        // Stage to make an insufficient output buffer failure atomic as well.
        std::array<char,decimal_capacity+1> buffer{};
        auto cursor=buffer.data(); if(negative()) *cursor++='-';
        auto const value=digits(); auto n=length(value);
        if(!n) *cursor++='0';
        else {
            cursor=std::to_chars(cursor,buffer.data()+buffer.size(),value[--n]).ptr;
            while(n) {
                auto const end=cursor+9;
                auto const digits=std::to_chars(cursor,end,value[--n]).ptr-cursor;
                auto const padding=9-digits;
                std::shift_right(cursor,end,padding);
                std::fill_n(cursor,padding,'0');
                cursor=end;
            }
        }
        auto size=cursor-buffer.data();
        if(last-first<size) return {last,std::errc::value_too_large};
        std::ranges::copy(std::span(buffer.data(),static_cast<std::size_t>(size)),first);
        return {first+size,{}};
    }
};
namespace detail {
// Checked coefficient alignment shared by decimal arithmetic and moments.
template<class Target,class Source>
constexpr std::expected<Target,std::errc> scaled_integer(Source const& value,std::size_t zeroes) {
    if constexpr(std::same_as<Target,Source>)if(!zeroes)return value;
    std::array<char,Target::decimal_capacity+1> digits{};
    auto const written=value.to_chars(digits.data(),digits.data()+digits.size());
    if(written.ec!=std::errc{})return std::unexpected(written.ec);
    auto const size=static_cast<std::size_t>(written.ptr-digits.data());
    if(zeroes>digits.size()-size)return std::unexpected(std::errc::result_out_of_range);
    std::ranges::fill(std::span(digits).subspan(size,zeroes),'0');
    return Target::parse(std::string_view(digits.data(),size+zeroes));
}
// Decimal digit-pair extraction: floor(sqrt(digits * 10^zeroes)). The
// radicand is a view plus virtual zeroes; only root/remainder are stored.
// One coefficient digit is reserved for trial/remainder arithmetic.
template<class Integer>
constexpr std::expected<Integer,std::errc> integer_square_root(std::string_view digits,std::size_t zeroes) {
    if(digits.empty() || !std::ranges::all_of(digits,[](char c){return c>='0' && c<='9';}))
        return std::unexpected(std::errc::invalid_argument);
    if(zeroes>2*(Integer::decimal_capacity-1) || digits.size()>2*(Integer::decimal_capacity-1)-zeroes)
        return std::unexpected(std::errc::result_out_of_range);
    auto const size=digits.size()+zeroes;
    auto digit=[&](std::size_t i){return i<digits.size()?digits[i]-'0':0;};
    Integer root,remainder;
    for(std::size_t i=0;i<size;) {
        int pair=digit(i++);
        if(i!=1 || size%2==0)pair=10*pair+digit(i++);
        Integer base;
        if(!Integer::multiply(remainder,Integer(100),remainder) || !Integer::add(remainder,Integer(pair),remainder)
            || !Integer::multiply(root,Integer(20),base))return std::unexpected(std::errc::result_out_of_range);
        int next=9;Integer trial;
        for(;next>=0;--next) {
            if(!Integer::add(base,Integer(next),trial) || !Integer::multiply(trial,Integer(next),trial))
                return std::unexpected(std::errc::result_out_of_range);
            if(trial<=remainder)break;
        }
        if(!Integer::subtract(remainder,trial,remainder) || !Integer::multiply(root,Integer(10),root)
            || !Integer::add(root,Integer(next),root))return std::unexpected(std::errc::result_out_of_range);
    }
    return root;
}
}
using numeric_integer=exact_integer<>;
}
