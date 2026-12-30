#pragma once
#include <ctdb/exact_integer.hpp>
#include <ctdb/detail/utf8.hpp>
#include <ctdb/detail/floating_text.hpp>
#include <cmath>
#include <limits>
#include <utility>
#include <optional>

namespace ctdb {
namespace detail {
struct numeric_moments;
struct decimal_coefficient_view {std::string_view digits;std::size_t scale;};
constexpr std::pair<int,int> decimal_group(decimal_coefficient_view value) {
    if(value.digits=="0")return {0,0};
    auto const exponent=static_cast<int>(value.digits.size())-static_cast<int>(value.scale)-1;
    auto const weight=exponent>=0?exponent/4:-((3-exponent)/4);
    auto const width=exponent-4*weight+1;
    int first=0;
    for(int i=0;i<width;++i)first=first*10+(static_cast<std::size_t>(i)<value.digits.size()?value.digits[i]-'0':0);
    return {weight,first};
}
constexpr std::expected<numeric_integer,std::errc> rounded_square_root(decimal_coefficient_view input,std::size_t scale) {
    constexpr auto precision=numeric_integer::decimal_capacity;
    if(scale>precision || input.scale>2*(scale+1))return std::unexpected(std::errc::result_out_of_range);
    using scratch_integer=exact_integer<(precision+2+8)/9>;
    auto root=integer_square_root<scratch_integer>(input.digits,2*(scale+1)-input.scale);
    if(!root)return std::unexpected(root.error());
    scratch_integer guard,rounded;
    if(!scratch_integer::remainder(*root,scratch_integer(10),guard)
        || !scratch_integer::divide(*root,scratch_integer(10),rounded)
        || (guard>=scratch_integer(5) && !scratch_integer::add(rounded,scratch_integer(1),rounded)))
        return std::unexpected(std::errc::result_out_of_range);
    std::array<char,scratch_integer::decimal_capacity+1> output{};
    auto const end=rounded.to_chars(output.data(),output.data()+output.size());
    return numeric_integer::parse(std::string_view(output.data(),end.ptr));
}
// A missing edge result denotes an interior value; both numeric overloads share
// the same inclusive first bound, exclusive last bound and INTEGER overflow rule.
template<class Value>constexpr std::expected<std::optional<std::int32_t>,std::errc>
bucket_edges(Value const& operand,Value const& first,Value const& last,std::int32_t count) {
    if(count<=0 || first==last)return std::unexpected(std::errc::invalid_argument);
    bool const ascending=first<last;
    if(ascending?operand<first:operand>first)return std::optional<std::int32_t>(0);
    if(ascending?operand>=last:operand<=last) {
        if(count==std::numeric_limits<std::int32_t>::max())return std::unexpected(std::errc::result_out_of_range);
        return std::optional<std::int32_t>(count+1);
    }
    return std::optional<std::int32_t>{};
}
}
// Finite fractional expression values. The existing integer NUMERIC accumulator
// remains independent; neither representation allocates.
class decimal_value {
    friend struct detail::numeric_moments;
    numeric_integer coefficient_{};
    std::size_t scale_{};
    static constexpr bool rescale(numeric_integer const& coefficient,std::size_t places,numeric_integer& result) {
        auto const scaled=detail::scaled_integer<numeric_integer>(coefficient,places);
        if(!scaled)return false;
        result=*scaled;return true;
    }
    static constexpr bool combine(decimal_value const& a,decimal_value const& b,decimal_value& out,bool subtract) {
        if(a.is_nan() || b.is_nan()) {out=nan();return true;}
        if(a.is_infinite() || b.is_infinite()) {
            auto const right=subtract?b.negated():b;
            out=a.is_infinite() && right.is_infinite() && a.negative()!=right.negative()?nan():a.is_infinite()?a:right;
            return true;
        }
        auto const scale=std::max(a.scale_,b.scale_);
        numeric_integer left,right,coefficient;
        if(!rescale(a.coefficient_,scale-a.scale_,left) || !rescale(b.coefficient_,scale-b.scale_,right))return false;
        auto const valid=subtract?numeric_integer::subtract(left,right,coefficient):numeric_integer::add(left,right,coefficient);
        if(!valid)return false;
        decimal_value result;result.coefficient_=coefficient;result.scale_=scale;out=result;return true;
    }
public:
    static constexpr decimal_value nan() {decimal_value result;result.scale_=std::numeric_limits<std::size_t>::max();return result;}
    constexpr bool is_nan()const {return scale_==std::numeric_limits<std::size_t>::max();}
    static constexpr decimal_value infinity(bool negative=false) {
        decimal_value result;result.scale_=std::numeric_limits<std::size_t>::max()-(negative?2:1);return result;
    }
    constexpr bool is_infinite()const {return scale_==std::numeric_limits<std::size_t>::max()-1 || scale_==std::numeric_limits<std::size_t>::max()-2;}
    constexpr bool finite()const {return !is_nan() && !is_infinite();}
    constexpr bool negative()const {return is_infinite()?scale_==std::numeric_limits<std::size_t>::max()-2:coefficient_<numeric_integer{};}
    constexpr bool zero()const {return finite() && coefficient_==numeric_integer{};}
    static constexpr std::size_t precision=numeric_integer::decimal_capacity;
    static constexpr std::size_t text_capacity=precision+3;
    constexpr decimal_value()=default;
    template<std::signed_integral T>constexpr decimal_value(T value):coefficient_(value){}
    // Lossless widening between the two physical SQL NUMERIC representations.
    constexpr decimal_value(numeric_integer const& value):coefficient_(value){}
    static constexpr decimal_value from_scaled(std::int64_t coefficient,unsigned scale) {
        decimal_value result;result.coefficient_=numeric_integer(coefficient);result.scale_=scale;return result;
    }
    static constexpr decimal_value from_scaled(__int128_t coefficient,unsigned scale) {
        decimal_value result;result.coefficient_=numeric_integer(coefficient);result.scale_=scale;return result;
    }
    [[nodiscard]] static constexpr bool add(decimal_value const& a,decimal_value const& b,decimal_value& out) {
        return combine(a,b,out,false);
    }
    [[nodiscard]] static constexpr bool subtract(decimal_value const& a,decimal_value const& b,decimal_value& out) {
        return combine(a,b,out,true);
    }
    [[nodiscard]] static constexpr bool multiply(decimal_value const& a,decimal_value const& b,decimal_value& out) {
        if(a.is_nan() || b.is_nan()){out=nan();return true;}
        if(a.is_infinite() || b.is_infinite()) {out=a.zero() || b.zero()?nan():infinity(a.negative()!=b.negative());return true;}
        if(a.scale_+b.scale_>precision)return false;
        numeric_integer coefficient;
        if(!numeric_integer::multiply(a.coefficient_,b.coefficient_,coefficient))return false;
        decimal_value result;result.coefficient_=coefficient;result.scale_=a.scale_+b.scale_;out=result;return true;
    }
    [[nodiscard]] static constexpr bool modulo(decimal_value const& a,decimal_value const& b,decimal_value& out) {
        auto const result=division_part<false>(a,b);
        if(!result)return false;
        out=*result;return true;
    }
    [[nodiscard]] static constexpr std::expected<decimal_value,std::errc> integral_quotient(decimal_value const& a,decimal_value const& b) {
        return division_part<true>(a,b);
    }
private:
    template<bool Root=false>
    [[nodiscard]] static constexpr std::expected<decimal_value,std::errc> coefficient_ratio(detail::decimal_coefficient_view a,detail::decimal_coefficient_view b) {
        auto left=a.digits,right=b.digits;
        bool const negative=(left.front()=='-')!=(right.front()=='-');
        if(left.front()=='-')left.remove_prefix(1);
        if(right.front()=='-')right.remove_prefix(1);
        if(right=="0")return std::unexpected(std::errc::invalid_argument);
        auto const [left_weight,left_first]=detail::decimal_group({left,a.scale});
        auto const [right_weight,right_first]=detail::decimal_group({right,b.scale});
        auto const quotient_weight=left_weight-right_weight-(left_first<=right_first);
        auto const requested=std::max({16-4*quotient_weight,static_cast<int>(a.scale),static_cast<int>(b.scale),0});
        if(requested>static_cast<int>(precision))return std::unexpected(std::errc::result_out_of_range);
        auto const scale=static_cast<std::size_t>(requested);
        auto const extra=scale+b.scale-a.scale;
        auto digits=detail::divide_digits<Root?2*precision+2:precision>(left,right,extra);
        if(!digits)return std::unexpected(digits.error());
        if(!detail::round_half_away(*digits,right))return std::unexpected(std::errc::result_out_of_range);
        auto coefficient=[&] {
            if constexpr(Root)return detail::rounded_square_root({digits->quotient_digits(),scale},scale);
            else return numeric_integer::parse(digits->quotient_digits());
        }();
        if(!coefficient)return std::unexpected(coefficient.error());
        decimal_value result;result.coefficient_=*coefficient;result.scale_=scale;
        return negative?result.negated():result;
    }
public:
    [[nodiscard]] static constexpr std::expected<decimal_value,std::errc> divide(decimal_value const& a,decimal_value const& b) {
        std::array<char,precision+1> left{},right{};
        if(a.is_nan() || b.is_nan())return nan();
        if(b.zero())return std::unexpected(std::errc::invalid_argument);
        if(a.is_infinite())return b.is_infinite()?nan():infinity(a.negative()!=b.negative());
        if(b.is_infinite())return decimal_value::from_scaled(std::int64_t{0},a.scale_);
        auto const first=a.coefficient_.to_chars(left.data(),left.data()+left.size());
        auto const second=b.coefficient_.to_chars(right.data(),right.data()+right.size());
        return coefficient_ratio({{left.data(),first.ptr},a.scale_},{{right.data(),second.ptr},b.scale_});
    }
    [[nodiscard]] constexpr std::expected<decimal_value,std::errc> square_root() const {
        if(is_nan())return *this;
        if(is_infinite())return negative()?std::expected<decimal_value,std::errc>(std::unexpected(std::errc::invalid_argument)):std::expected<decimal_value,std::errc>(*this);
        if(scale_>precision)return std::unexpected(std::errc::result_out_of_range);
        if(coefficient_<numeric_integer{})return std::unexpected(std::errc::invalid_argument);
        std::array<char,precision+1> buffer{};
        auto const written=coefficient_.to_chars(buffer.data(),buffer.data()+buffer.size());
        std::string_view digits(buffer.data(),written.ptr);
        auto const weight=detail::decimal_group({digits,scale_}).first;
        auto const requested=std::max({15-2*weight,static_cast<int>(scale_),0});
        if(requested>static_cast<int>(precision))return std::unexpected(std::errc::result_out_of_range);
        auto const scale=static_cast<std::size_t>(requested);
        auto const coefficient=detail::rounded_square_root({digits,scale_},scale);
        if(!coefficient)return std::unexpected(coefficient.error());
        decimal_value result;result.coefficient_=*coefficient;result.scale_=scale;return result;
    }
    // Alignment may double the input coefficient width; reserve ten further
    // digits for multiplying by an INTEGER count and one for subtraction carry.
private:
    using aligned_integer=exact_integer<(2*precision+11+8)/9>;
    static constexpr std::expected<aligned_integer,std::errc> aligned_coefficient(decimal_value const& value,std::size_t scale) {
        return detail::scaled_integer<aligned_integer>(value.coefficient_,scale-value.scale_);
    }
    template<bool Quotient,class Integer> static constexpr std::expected<numeric_integer,std::errc> division_coefficient(Integer const& a,Integer const& b) {
        Integer part;
        bool const valid=Quotient?Integer::divide(a,b,part):Integer::remainder(a,b,part);
        if(!valid)return std::unexpected(std::errc::result_out_of_range);
        if constexpr(std::same_as<Integer,numeric_integer>)return part;
        else {
            std::array<char,Integer::decimal_capacity+1> digits;
            auto const written=part.to_chars(digits.data(),digits.data()+digits.size());
            if(written.ec!=std::errc{})return std::unexpected(written.ec);
            return numeric_integer::parse(std::string_view(digits.data(),written.ptr));
        }
    }
    // Quotients truncate toward zero; remainders retain the common input scale.
    // Keep ordinary coefficients on the int128/inline-limb fast path. Wider
    // alignment is scratch storage only; final NUMERIC precision is unchanged.
    template<bool Quotient> static constexpr std::expected<decimal_value,std::errc> division_part(decimal_value const& a,decimal_value const& b) {
        if(a.is_nan() || b.is_nan())return nan();
        if(b.zero())return std::unexpected(std::errc::invalid_argument);
        if(a.is_infinite()) {
            if constexpr(Quotient)return b.is_infinite()?nan():infinity(a.negative()!=b.negative());
            else return nan();
        }
        if(b.is_infinite()) {
            if constexpr(Quotient)return decimal_value{};
            else return a;
        }
        if(b.coefficient_==numeric_integer{})return std::unexpected(std::errc::invalid_argument);
        auto const scale=std::max(a.scale_,b.scale_);
        auto coefficient=[&]() -> std::expected<numeric_integer,std::errc> {
            numeric_integer left,right;
            if(rescale(a.coefficient_,scale-a.scale_,left) && rescale(b.coefficient_,scale-b.scale_,right))
                return division_coefficient<Quotient>(left,right);
            auto const wide_left=aligned_coefficient(a,scale),wide_right=aligned_coefficient(b,scale);
            if(!wide_left || !wide_right)return std::unexpected(std::errc::result_out_of_range);
            return division_coefficient<Quotient>(*wide_left,*wide_right);
        }();
        return coefficient.transform([&](numeric_integer const& value) {
            decimal_value result(value);result.scale_=Quotient?0:scale;return result;
        });
    }
public:
    static constexpr std::expected<std::int32_t,std::errc> width_bucket(decimal_value const& operand,decimal_value const& first,decimal_value const& last,std::int32_t count) {
        if(operand.is_nan() || !first.finite() || !last.finite())return std::unexpected(std::errc::invalid_argument);
        auto const edge=detail::bucket_edges(operand,first,last,count);
        if(!edge)return std::unexpected(edge.error());
        if(*edge)return **edge;
        auto const scale=std::max({operand.scale_,first.scale_,last.scale_});
        auto const value=aligned_coefficient(operand,scale),low=aligned_coefficient(first,scale),high=aligned_coefficient(last,scale);
        if(!value || !low || !high)return std::unexpected(std::errc::result_out_of_range);
        aligned_integer position,width,weighted,quotient;
        if(!aligned_integer::subtract(*value,*low,position) || !aligned_integer::subtract(*high,*low,width) ||
           !aligned_integer::multiply(position,aligned_integer(count),weighted) || !aligned_integer::divide(weighted,width,quotient))
            return std::unexpected(std::errc::result_out_of_range);
        std::array<char,aligned_integer::decimal_capacity+1> digits;
        auto const written=quotient.to_chars(digits.data(),digits.data()+digits.size());
        std::int32_t result{};auto const parsed=std::from_chars(digits.data(),written.ptr,result);
        if(parsed.ec!=std::errc{} || result>=count)return std::unexpected(std::errc::result_out_of_range);
        return result+1;
    }
    static constexpr std::expected<decimal_value,std::errc> from_average(numeric_integer const& sum,std::uint64_t count) {
        if(!count)return std::unexpected(std::errc::invalid_argument);
        std::array<char,precision+1> source{};
        auto const written=sum.to_chars(source.data(),source.data()+source.size());
        std::string_view digits(source.data(),written.ptr);
        bool const negative=digits.front()=='-';
        if(negative)digits.remove_prefix(1);
        std::array<char,text_capacity> quotient{};
        std::size_t size=0;
        __uint128_t remainder=0;
        for(char digit:digits) {
            auto const value=remainder*10+static_cast<unsigned>(digit-'0');
            quotient[size++]=static_cast<char>('0'+value/count);
            remainder=value%count;
        }
        auto const view=std::span(quotient).first(size);
        auto const first=std::ranges::find_if(view,[](char digit){return digit!='0';});
        auto leading=first==view.end()?size-1:static_cast<std::size_t>(first-view.begin());
        auto const integer_digits=std::max<std::size_t>(1,size-leading);
        auto const scale=std::min<std::size_t>(16,precision-integer_digits);
        for(std::size_t i=0;i<scale;++i) {
            auto const value=remainder*10;
            quotient[size++]=static_cast<char>('0'+value/count);
            remainder=value%count;
        }
        if(remainder*2>=count) {
            for(auto i=size;i-- > 0;) {
                if(quotient[i]!='9') {++quotient[i];leading=std::min(leading,i);break;}
                quotient[i]='0';
                if(i==0) {
                    if(size==precision)return std::unexpected(std::errc::result_out_of_range);
                    std::shift_right(quotient.begin(),quotient.begin()+size+1,1);
                    quotient.front()='1';++size;
                }
            }
        }
        auto coefficient=numeric_integer::parse(std::string_view(quotient.data()+leading,size-leading));
        if(!coefficient)return std::unexpected(coefficient.error());
        decimal_value result;
        result.coefficient_=negative?numeric_integer{}:*coefficient;
        if(negative && !numeric_integer::subtract(numeric_integer{},*coefficient,result.coefficient_))
            return std::unexpected(std::errc::result_out_of_range);
        result.scale_=scale;
        return result;
    }
    static constexpr std::expected<decimal_value,std::errc> parse(std::string_view input) {
        if(detail::ascii_iequal(input,"nan"))return nan();
        bool negative=false;
        if(!input.empty() && (input.front()=='-' || input.front()=='+')) {negative=input.front()=='-';input.remove_prefix(1);}
        if(detail::ascii_iequal(input,"infinity") || detail::ascii_iequal(input,"inf"))return infinity(negative);
        std::array<char,precision+1> digits{};std::size_t count=0,scale=0;bool dot=false,any=false,significant=false;
        std::size_t at=0;
        for(;at<input.size() && input[at]!='e' && input[at]!='E';++at) {
            char c=input[at];
            if(c=='.' && !dot) {dot=true;continue;}
            if(c<'0' || c>'9')return std::unexpected(std::errc::invalid_argument);
            any=true;if(dot)++scale;
            significant|=c!='0';
            if(significant) {if(count==precision)return std::unexpected(std::errc::result_out_of_range);digits[count++]=c;}
        }
        if(!any)return std::unexpected(std::errc::invalid_argument);
        int exponent=0;
        if(at<input.size()) {
            auto part=input.substr(at+1);
            if(!part.empty() && part.front()=='+') {
                part.remove_prefix(1);
                if(!part.empty() && part.front()=='-')return std::unexpected(std::errc::invalid_argument);
            }
            auto const parsed=std::from_chars(part.data(),part.data()+part.size(),exponent);
            if(parsed.ec!=std::errc{} || parsed.ptr!=part.data()+part.size())return std::unexpected(parsed.ec==std::errc::result_out_of_range?parsed.ec:std::errc::invalid_argument);
        }
        if(scale>precision || exponent>static_cast<int>(precision) || exponent < -static_cast<int>(precision))return std::unexpected(std::errc::result_out_of_range);
        auto const adjusted=static_cast<int>(scale)-exponent;
        if(adjusted>static_cast<int>(precision))return std::unexpected(std::errc::result_out_of_range);
        if(!count)digits[count++]='0';
        if(adjusted<0 && significant) {
            auto zeros=static_cast<std::size_t>(-adjusted);
            if(count+zeros>precision)return std::unexpected(std::errc::result_out_of_range);
            std::ranges::fill(std::span(digits).subspan(count,zeros),'0');count+=zeros;
        }
        auto value=numeric_integer::parse({digits.data(),count});if(!value)return std::unexpected(value.error());
        decimal_value result;result.coefficient_=*value;result.scale_=adjusted>0?adjusted:0;
        if(negative)result=result.negated();
        return result;
    }
    constexpr decimal_value negated() const {
        if(is_nan())return *this;
        if(is_infinite())return infinity(!negative());
        auto result=*this;
        if(!numeric_integer::subtract(numeric_integer{},coefficient_,result.coefficient_))throw "ctdb: decimal sign capacity invariant";
        return result;
    }
    template<bool Round> constexpr std::expected<decimal_value,std::errc> quantized(std::int32_t places) const {
        if(places>static_cast<std::int32_t>(precision))return std::unexpected(std::errc::result_out_of_range);
        if(!finite())return *this;
        if(places>=static_cast<std::int32_t>(scale_)) {
            numeric_integer coefficient;
            if(!rescale(coefficient_,static_cast<std::size_t>(places)-scale_,coefficient))return std::unexpected(std::errc::result_out_of_range);
            decimal_value result;result.coefficient_=coefficient;result.scale_=static_cast<std::size_t>(places);return result;
        }
        std::array<char,precision+1> buffer{};
        auto const converted=coefficient_.to_chars(buffer.data(),buffer.data()+buffer.size());
        std::string_view digits(buffer.data(),converted.ptr);
        auto const negative=digits.front()=='-';if(negative)digits.remove_prefix(1);
        auto const drop=static_cast<std::uint64_t>(scale_)-static_cast<std::int64_t>(places);
        auto const keep=drop<digits.size()?digits.size()-static_cast<std::size_t>(drop):0;
        auto coefficient=numeric_integer::parse(keep?digits.substr(0,keep):std::string_view("0"));
        if(!coefficient)return std::unexpected(coefficient.error());
        if(Round && drop<=digits.size() && digits[keep]>='5') {
            numeric_integer next;
            if(!numeric_integer::add(*coefficient,numeric_integer(1),next))return std::unexpected(std::errc::result_out_of_range);
            *coefficient=next;
        }
        if(places<0) {
            if(*coefficient==numeric_integer{})return decimal_value{};
            numeric_integer scaled;
            if(!rescale(*coefficient,static_cast<std::size_t>(-static_cast<std::int64_t>(places)),scaled))return std::unexpected(std::errc::result_out_of_range);
            *coefficient=scaled;
        }
        decimal_value result;result.coefficient_=*coefficient;result.scale_=places>0?static_cast<std::size_t>(places):0;
        return negative?result.negated():result;
    }
    constexpr std::to_chars_result to_chars(char* first,char* last) const {
        if(!finite()) {
            auto const spelling=is_nan()?std::string_view("NaN"):negative()?std::string_view("-Infinity"):std::string_view("Infinity");
            if(last-first<static_cast<std::ptrdiff_t>(spelling.size()))return {last,std::errc::value_too_large};
            return {std::ranges::copy(spelling,first).out,{}};
        }
        std::array<char,precision+1> digits{};auto const converted=coefficient_.to_chars(digits.data(),digits.data()+digits.size());
        std::string_view value(digits.data(),converted.ptr);bool const negative=value.front()=='-';if(negative)value.remove_prefix(1);
        auto const integer_digits=value.size()>scale_?value.size()-scale_:0;
        auto const size=std::size_t(negative)+(integer_digits?integer_digits:1)+(scale_?scale_+1:0);
        if(static_cast<std::size_t>(last-first)<size)return {last,std::errc::value_too_large};
        auto out=first;if(negative)*out++='-';
        if(integer_digits)out=std::ranges::copy(value.substr(0,integer_digits),out).out;else *out++='0';
        if(scale_) {
            *out++='.';
            auto const zeros=scale_>value.size()?scale_-value.size():0;
            std::ranges::fill(std::span(out,zeros),'0');out+=zeros;
            out=std::ranges::copy(value.substr(integer_digits),out).out;
        }
        return {out,{}};
    }
    constexpr std::expected<decimal_value,std::errc> rounded(std::int32_t places) const {return quantized<true>(places);}
    constexpr std::expected<decimal_value,std::errc> truncated(std::int32_t places=0) const {return quantized<false>(places);}
    template<std::signed_integral T>constexpr std::expected<T,std::errc> scaled_integer(std::int32_t places)const {
        if(!finite())return std::unexpected(std::errc::result_out_of_range);
        auto const value=rounded(places);if(!value)return std::unexpected(value.error());
        std::array<char,text_capacity> buffer;auto const written=value->coefficient_.to_chars(buffer.data(),buffer.data()+buffer.size());
        if(written.ec!=std::errc{})return std::unexpected(written.ec);
        T result{};auto const parsed=std::from_chars(buffer.data(),written.ptr,result);
        if(parsed.ec!=std::errc{})return std::unexpected(parsed.ec);
        return result;
    }
    constexpr std::expected<decimal_value,std::errc> rounded_zero() const {return rounded(0);}
    static constexpr decimal_value from_integer(numeric_integer const& value) {
        return decimal_value(value);
    }
    template<std::signed_integral T>constexpr std::expected<T,std::errc> rounded() const {
        if(!finite())return std::unexpected(std::errc::result_out_of_range);
        auto const integer=rounded_zero();if(!integer)return std::unexpected(integer.error());
        std::array<char,text_capacity> buffer;
        auto const result=integer->to_chars(buffer.data(),buffer.data()+buffer.size());T output;
        auto const parsed=std::from_chars(buffer.data(),result.ptr,output);
        if(parsed.ec!=std::errc{})return std::unexpected(parsed.ec);
        return output;
    }
    constexpr std::strong_ordering operator<=>(decimal_value const& other) const {
        if(is_nan())return other.is_nan()?std::strong_ordering::equal:std::strong_ordering::greater;
        if(other.is_nan())return std::strong_ordering::less;
        if(is_infinite())return other.is_infinite() && negative()==other.negative()?std::strong_ordering::equal:negative()?std::strong_ordering::less:std::strong_ordering::greater;
        if(other.is_infinite())return other.negative()?std::strong_ordering::greater:std::strong_ordering::less;
        if(scale_==other.scale_)return coefficient_<=>other.coefficient_;
        std::array<char,text_capacity> left{},right{};auto a=to_chars(left.data(),left.data()+left.size()),b=other.to_chars(right.data(),right.data()+right.size());
        std::string_view x(left.data(),a.ptr),y(right.data(),b.ptr);
        bool const xn=x.front()=='-',yn=y.front()=='-';if(xn!=yn)return xn?std::strong_ordering::less:std::strong_ordering::greater;
        if(xn)x.remove_prefix(1);
        if(yn)y.remove_prefix(1);
        auto width=[](auto s){auto const dot=s.find('.');return dot==s.npos?s.size():dot;};
        auto order=width(x)<=>width(y);
        if(order==0)for(std::size_t i=0;i<std::max(x.size(),y.size());++i) {auto digit=[&](auto v){auto const at=i+(i>=width(v) && v.size()>width(v)?1:0);return at<v.size()?v[at]:'0';};auto const l=digit(x),r=digit(y);if(l!=r){order=l<=>r;break;}}
        return xn?0<=>order:order;
    }
    constexpr bool operator==(decimal_value const& other)const{return (*this<=>other)==0;}
};
namespace detail {
template<std::floating_point Float> std::expected<Float,std::errc> parse_floating(std::string_view input) {
    auto whitespace=[](char c){return c==' ' || c=='\t' || c=='\n' || c=='\r' || c=='\f' || c=='\v';};
    while(!input.empty() && whitespace(input.front()))input.remove_prefix(1);
    while(!input.empty() && whitespace(input.back()))input.remove_suffix(1);
    if(!input.empty() && input.front()=='+') {
        input.remove_prefix(1);
        if(!input.empty() && input.front()=='-')return std::unexpected(std::errc::invalid_argument);
    }
    auto token=input;if(!token.empty() && token.front()=='-')token.remove_prefix(1);
    if(!token.empty() && ((token.front()>='A' && token.front()<='Z') || (token.front()>='a' && token.front()<='z'))) {
        if(!ascii_iequal(token,"nan") && !ascii_iequal(token,"inf") && !ascii_iequal(token,"infinity"))return std::unexpected(std::errc::invalid_argument);
    }
    Float value{};auto const parsed=std::from_chars(input.data(),input.data()+input.size(),value);
    if(parsed.ec!=std::errc{} || parsed.ptr!=input.data()+input.size())
        return std::unexpected(parsed.ec==std::errc{}?std::errc::invalid_argument:parsed.ec);
    return value;
}
template<std::floating_point Float> std::strong_ordering compare_floating(Float left,Float right) {
    if(std::isnan(left))return std::isnan(right)?std::strong_ordering::equal:std::strong_ordering::greater;
    if(std::isnan(right))return std::strong_ordering::less;
    return left<right?std::strong_ordering::less:left>right?std::strong_ordering::greater:std::strong_ordering::equal;
}
}
struct floating_value {
    double value{};
    constexpr floating_value()=default;
    constexpr explicit floating_value(double input):value(input){}
    template<std::signed_integral T>constexpr floating_value(T input):value(static_cast<double>(input)){}
    static std::expected<floating_value,std::errc> parse(std::string_view input) {
        return detail::parse_floating<double>(input).transform([](double value){return floating_value(value);});
    }
    constexpr floating_value negated()const{return floating_value(-value);}
    constexpr floating_value rounded_zero()const {
        if(!std::isfinite(value) || std::abs(value)>=4'503'599'627'370'496.0)return *this;
        auto rounded=std::floor(value);
        auto const fraction=value-rounded;
        if(fraction>0.5 || (fraction==0.5 && std::fmod(rounded,2.0)!=0))++rounded;
        if(rounded==0)rounded=std::copysign(0.0,value);
        return floating_value(rounded);
    }
    template<std::signed_integral T>std::expected<T,std::errc> rounded()const {
        static_assert(std::numeric_limits<long double>::digits>=std::numeric_limits<T>::digits);
        if(!std::isfinite(value))return std::unexpected(std::errc::result_out_of_range);
        long double rounded=std::floor(static_cast<long double>(value));auto const fraction=static_cast<long double>(value)-rounded;
        if(fraction>0.5L || (fraction==0.5L && std::fmod(rounded,2.0L)!=0))++rounded;
        if(rounded<std::numeric_limits<T>::min() || rounded>std::numeric_limits<T>::max())return std::unexpected(std::errc::result_out_of_range);
        return static_cast<T>(rounded);
    }
    std::to_chars_result to_chars(char* first,char* last)const {return detail::format_floating(value,first,last);}
    std::strong_ordering operator<=>(floating_value other)const {return detail::compare_floating(value,other.value);}
    bool operator==(floating_value other)const{return (*this<=>other)==0;}
};
struct real_value {
    float value{};
    constexpr real_value()=default;
    constexpr explicit real_value(float input):value(input){}
    constexpr explicit real_value(floating_value input):value(static_cast<float>(input.value)){}
    template<std::signed_integral T>constexpr real_value(T input):value(static_cast<float>(input)){}
    constexpr explicit operator floating_value() const {return floating_value(static_cast<double>(value));}
    static std::expected<real_value,std::errc> parse(std::string_view input) {
        return detail::parse_floating<float>(input).transform([](float value){return real_value(value);});
    }
    constexpr real_value negated()const{return real_value(-value);}
    constexpr real_value rounded_zero()const {return real_value(static_cast<float>(floating_value(value).rounded_zero().value));}
    template<std::signed_integral T>std::expected<T,std::errc> rounded()const {return floating_value(value).template rounded<T>();}
    std::to_chars_result to_chars(char* first,char* last)const {return detail::format_floating(value,first,last);}
    std::strong_ordering operator<=>(real_value other)const {return detail::compare_floating(value,other.value);}
    bool operator==(real_value other)const{return (*this<=>other)==0;}
};
// Scale overflowing ranges by two, matching PostgreSQL's FLOAT8 bucket
// arithmetic. Clamp an interior quotient rounded to one before INTEGER casting.
inline constexpr std::expected<std::int32_t,std::errc> width_bucket(floating_value operand,floating_value first,floating_value last,std::int32_t count) {
    double value=operand.value,low=first.value,high=last.value;
    if(std::isnan(value) || !std::isfinite(low) || !std::isfinite(high))return std::unexpected(std::errc::invalid_argument);
    auto const edge=detail::bucket_edges(value,low,high,count);
    if(!edge)return std::unexpected(edge.error());
    if(*edge)return **edge;
    if(std::isinf(high-low)) {value/=2;low/=2;high/=2;}
    auto const bucket=count*((value-low)/(high-low));
    if(bucket>=count)return count;
    return static_cast<std::int32_t>(bucket)+1;
}
inline constexpr std::expected<std::int32_t,std::errc> width_bucket(decimal_value const& operand,decimal_value const& first,decimal_value const& last,std::int32_t count) {
    return decimal_value::width_bucket(operand,first,last,count);
}
enum class numeric_operation {round, truncate, floor, ceiling, sign, square_root, cube_root};
namespace detail {
template<class Target,class Source>constexpr std::expected<Target,std::errc> fractional_cast(Source const& value);
// GCC's constant-folded CBRT can differ by an ulp from the runtime libm
// implementation used by PostgreSQL. Keep this shared call on that path.
[[gnu::noinline,gnu::noclone]] inline double floating_cube_root(double value) {return std::cbrt(value);}
// Shared, allocation-free numeric function kernels; independent of reflected plans.
template<numeric_operation Operation,class Target,class Source>
constexpr std::expected<Target,std::errc> numeric_function_value(Source const& value,std::int32_t places=0) {
    if constexpr(Operation==numeric_operation::cube_root) {
        auto const number=fractional_cast<floating_value>(value);
        if(!number)return std::unexpected(number.error());
        return floating_value(floating_cube_root(number->value));
    } else if constexpr(std::same_as<Target,floating_value>) {
        auto const converted=fractional_cast<floating_value>(value);
        if(!converted)return std::unexpected(converted.error());
        auto const number=converted->value;
        if(std::isnan(number)) {
            if constexpr(Operation==numeric_operation::sign)return floating_value(0);
            else return floating_value(number);
        }
        if constexpr(Operation==numeric_operation::square_root) {
            if(number<0)return std::unexpected(std::errc::invalid_argument);
            return floating_value(std::sqrt(number));
        }
        if constexpr(Operation==numeric_operation::round)return floating_value(number).rounded_zero();
        if constexpr(Operation==numeric_operation::truncate)return floating_value(std::trunc(number));
        if constexpr(Operation==numeric_operation::floor)return floating_value(std::floor(number));
        if constexpr(Operation==numeric_operation::ceiling)return floating_value(std::ceil(number));
        if constexpr(Operation==numeric_operation::sign)return floating_value(number>0?1:number<0?-1:0);
    } else if constexpr(std::same_as<Target,numeric_integer>) {
        if constexpr(Operation==numeric_operation::sign)return numeric_integer(value>numeric_integer{}?1:value<numeric_integer{}?-1:0);
        else return value;
    } else {
        auto const number=[&] {
            if constexpr(std::same_as<Source,numeric_integer>)return decimal_value::from_integer(value);
            else return decimal_value(value);
        }();
        if(number.is_nan())return decimal_value::nan();
        if constexpr(Operation==numeric_operation::square_root)return number.square_root();
        if constexpr(Operation==numeric_operation::round)return number.rounded(places);
        if constexpr(Operation==numeric_operation::truncate)return number.truncated(places);
        if constexpr(Operation==numeric_operation::sign)return decimal_value(number>decimal_value{}?1:number<decimal_value{}?-1:0);
        if constexpr(Operation==numeric_operation::floor || Operation==numeric_operation::ceiling) {
            auto integer=number.truncated();if(!integer)return integer;
            if(*integer==number)return integer;
            decimal_value adjusted;
            if constexpr(Operation==numeric_operation::floor) {
                if(number<decimal_value{} && !decimal_value::subtract(*integer,decimal_value(1),adjusted))return std::unexpected(std::errc::result_out_of_range);
                if(number<decimal_value{})return adjusted;
            } else {
                if(number>decimal_value{} && !decimal_value::add(*integer,decimal_value(1),adjusted))return std::unexpected(std::errc::result_out_of_range);
                if(number>decimal_value{})return adjusted;
            }
            return integer;
        }
    }
}
// Independent of a query's reflected plan: all numeric conversion call sites
// share these instantiated kernels.
template<class Target,class Source>constexpr std::expected<Target,std::errc> fractional_cast(Source const& value) {
    if constexpr(std::same_as<Target,Source>)return value;
    else if constexpr(std::same_as<Target,decimal_value> && std::same_as<Source,numeric_integer>)return decimal_value::from_integer(value);
    else if constexpr(std::same_as<Target,floating_value> && std::same_as<Source,real_value>)return floating_value(static_cast<double>(value.value));
    else if constexpr(std::same_as<Target,real_value> && std::same_as<Source,floating_value>) {
        auto const narrowed=static_cast<float>(value.value);
        if(std::isfinite(value.value) && (!std::isfinite(narrowed) || (narrowed==0 && value.value!=0)))
            return std::unexpected(std::errc::result_out_of_range);
        return real_value(narrowed);
    }
    else if constexpr(std::same_as<Target,decimal_value> && (std::same_as<Source,floating_value> || std::same_as<Source,real_value>)) {
        if(std::isnan(value.value))return decimal_value::nan();
        if(!std::isfinite(value.value)) {
            if constexpr(std::same_as<Target,decimal_value>)return std::isnan(value.value)?decimal_value::nan():decimal_value::infinity(std::signbit(value.value));
            else return std::unexpected(std::errc::result_out_of_range);
        }
        // PostgreSQL FLOAT4/FLOAT8 casts use FLT_DIG/DBL_DIG significant
        // digits rather than shortest-round-trip type-output formatting.
        std::array<char,decimal_value::text_capacity> buffer;
        constexpr auto digits=std::numeric_limits<decltype(value.value)>::digits10;
        auto const written=std::to_chars(buffer.data(),buffer.data()+buffer.size(),value.value,std::chars_format::general,digits);
        if(written.ec!=std::errc{})return std::unexpected(written.ec);
        return decimal_value::parse(std::string_view(buffer.data(),written.ptr));
    }
    else if constexpr(std::signed_integral<Target>)return value.template rounded<Target>();
    else if constexpr(std::signed_integral<Source>)return Target(value);
    else if constexpr(std::convertible_to<Source,std::string_view>)return Target::parse(std::string_view(value));
    else {
        std::array<char,decimal_value::text_capacity> buffer;
        auto const written=value.to_chars(buffer.data(),buffer.data()+buffer.size());
        if(written.ec!=std::errc{})return std::unexpected(written.ec);
        return Target::parse(std::string_view(buffer.data(),written.ptr));
    }
}
}

}
