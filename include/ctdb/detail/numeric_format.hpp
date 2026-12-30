#pragma once
#include <ctdb/character.hpp>
#include <charconv>
#include <limits>
#include <cstdint>
#include <span>
#include <ranges>

namespace ctdb::detail {
enum class number_token {nine,zero,group,point,literal,sign,minus,plus,signed_digit,bracket,ordinal,currency,roman,exponent,scale};
struct number_format_token {number_token kind;char literal{};};
template<std::size_t Capacity> struct number_format {
    std::array<number_format_token,Capacity> tokens{};
    std::size_t size{},integer_digits{},fraction_digits{},mandatory_fraction{},shift{},first_zero=Capacity;
    bool fill{},sign_after{},sign{},minus{},signed_digit{},bracket{},roman{},exponent{};
};
// Tokenization happens once for literal SQL formats. The renderer sees a typed
// descriptor and writes directly into its compile-time-bounded result value.
template<std::size_t Capacity> constexpr auto parse_number_format(std::string_view pattern) {
    number_format<Capacity> result;bool fraction=false,shift=false;
    auto match=[&](std::size_t at,std::string_view token) {
        if(at+token.size()>pattern.size())return false;
        for(std::size_t j=0;j<token.size();++j) {
            char const c=pattern[at+j];if((c>='a' && c<='z'?c-'a'+'A':c)!=token[j])return false;
        }
        return true;
    };
    auto add=[&](number_token kind,char c=0) {
        if(result.size==Capacity)throw "ctdb SQL: numeric format capacity exceeded";
        result.tokens[result.size++]={kind,c};
    };
    for(std::size_t i=0;i<pattern.size();++i) {
        char const c=pattern[i];
        if(c=='"') {
            while(++i<pattern.size() && pattern[i]!='"') {
                if(pattern[i]=='\\' && i+1<pattern.size())++i;
                add(number_token::literal,pattern[i]);
            }
        } else if(c=='B' || c=='b' || match(i,"SP"))throw "ctdb SQL: unsupported numeric format modifier";
        else if(match(i,"FM")){result.fill=true;++i;}
        else if(match(i,"EEEE")){result.exponent=true;add(number_token::exponent);i+=3;}
        else if(match(i,"RN")){result.roman=true;add(number_token::roman,c);++i;}
        else if(match(i,"TH")){add(number_token::ordinal,c);++i;}
        else if(match(i,"MI")){result.minus=true;add(number_token::minus);++i;}
        else if(match(i,"PL")){add(number_token::plus);++i;}
        else if(match(i,"SG")){result.signed_digit=true;add(number_token::signed_digit);++i;}
        else if(match(i,"PR")){result.bracket=true;add(number_token::bracket);++i;}
        else if(c=='9' || c=='0') {
            if(fraction){++result.fraction_digits;if(c=='0')result.mandatory_fraction=result.fraction_digits;}
            else {if(c=='0' && result.first_zero==Capacity)result.first_zero=result.integer_digits;++result.integer_digits;if(shift)++result.shift;}
            add(c=='9'?number_token::nine:number_token::zero);
        } else if(c=='.' || c=='D' || c=='d'){if(fraction || shift)throw "ctdb SQL: invalid numeric format";fraction=true;add(number_token::point);}
        else if(c==',' || c=='G' || c=='g')add(number_token::group);
        else if(c=='S' || c=='s'){result.sign=true;result.sign_after=result.integer_digits!=0;add(number_token::sign);}
        else if(c=='L' || c=='l')add(number_token::currency);
        else if(c=='V' || c=='v'){if(fraction || shift)throw "ctdb SQL: invalid numeric format";shift=true;add(number_token::scale);}
        else add(number_token::literal,c);
    }
    auto const tokens=std::span(result.tokens).first(result.size);
    if(result.roman && (result.size!=1 || tokens.front().kind!=number_token::roman))throw "ctdb SQL: unsupported Roman format combination";
    if(result.exponent && (result.fill || result.roman || result.sign || result.minus || result.bracket || result.shift || result.integer_digits!=1 || tokens.back().kind!=number_token::exponent ||
        std::ranges::count(tokens,number_token::exponent,&number_format_token::kind)!=1 ||
        std::ranges::any_of(tokens,[](auto token){return token.kind!=number_token::nine && token.kind!=number_token::zero && token.kind!=number_token::point && token.kind!=number_token::exponent;})))
        throw "ctdb SQL: unsupported scientific format combination";
    return result;
}
template<std::size_t Capacity,class Model> constexpr text_value<Capacity> format_integer(std::int64_t value,Model const& model) {
    text_value<Capacity> result;
    auto add=[&](char c){if(result.length==Capacity)throw "ctdb: numeric format capacity exceeded";result.bytes[result.length++]=c;};
    auto append=[&](std::string_view s){for(char c:s)add(c);};
    bool const negative=value<0;
    auto const magnitude=negative?std::uint64_t{0}-static_cast<std::uint64_t>(value):static_cast<std::uint64_t>(value);
    std::array<char,20> digits{};auto const converted=std::to_chars(digits.data(),digits.data()+digits.size(),magnitude);
    auto const digit_count=static_cast<std::size_t>(converted.ptr-digits.data());
    if(model.roman) {
        if(negative || magnitude==0 || magnitude>3999){for(unsigned i=0;i<15;++i)add('#');return result;}
        constexpr std::pair<unsigned,std::string_view> roman[]{{1000,"M"},{900,"CM"},{500,"D"},{400,"CD"},{100,"C"},{90,"XC"},{50,"L"},{40,"XL"},{10,"X"},{9,"IX"},{5,"V"},{4,"IV"},{1,"I"}};
        auto remaining=magnitude;
        for(auto [n,s]:roman)while(remaining>=n){append(s);remaining-=n;}
        if(!model.fill) {auto const length=result.length;std::ranges::move_backward(std::span(result.bytes).first(length),result.bytes.begin()+15);std::ranges::fill(std::span(result.bytes).first(15-length),' ');result.length=15;}
        for(auto token:std::span(model.tokens).first(model.size))if(token.kind==number_token::roman && token.literal=='r')for(char& c:std::span(result.bytes).first(result.length))if(c>='A' && c<='Z')c=static_cast<char>(c-'A'+'a');
        return result;
    }
    if(model.exponent) {
        // Decimal digit rounding avoids a lossy bigint -> double conversion.
        auto const fraction=model.fraction_digits;
        std::array<char,20> rounded=digits;std::size_t exponent=digit_count-1;
        if(fraction+1<digit_count && rounded[fraction+1]>='5') {
            auto n=fraction+1;
            while(n && rounded[n-1]=='9')rounded[--n]='0';
            if(n)++rounded[n-1];else {rounded[0]='1';++exponent;}
        }
        add(negative?'-':' ');add(rounded[0]);
        if(fraction){add('.');for(std::size_t i=0;i<fraction;++i)add(i+1<digit_count?rounded[i+1]:'0');}
        append("e+");if(exponent<10)add('0');
        std::array<char,20> text{};auto const end=std::to_chars(text.data(),text.data()+text.size(),exponent).ptr;append({text.data(),end});return result;
    }
    auto const total_digits=digit_count+model.shift;
    bool const overflow=total_digits>model.integer_digits;
    std::size_t position{},fraction_position{};bool fraction=false,started=false,sign_written=false;
    bool const auto_sign=!model.sign && !model.minus && !model.signed_digit && !model.bracket;
    auto leading_sign=[&] {
        if(sign_written)return;
        if(auto_sign || model.bracket || (model.sign && !model.sign_after)) {
            if(negative)add(model.bracket?'<':'-');
            else if(model.sign)add('+');
            else if(!model.fill)add(' ');
        }
        sign_written=true;
    };
    for(auto token:std::span(model.tokens).first(model.size)) {
        using enum number_token;
        switch(token.kind) {
        case nine:case zero: {
            if(!fraction) {
                bool const visible=overflow || position+total_digits>=model.integer_digits || position>=model.first_zero;
                if(visible){leading_sign();started=true;}
                if(overflow)add('#');
                else if(position+total_digits<model.integer_digits){if(visible)add('0');else if(!model.fill)add(' ');}
                else {auto const i=position+total_digits-model.integer_digits;add(i<digit_count?digits[i]:'0');}
                ++position;
            } else {if(fraction_position<model.mandatory_fraction || !model.fill)add(overflow?'#':'0');++fraction_position;}
            break;
        }
        case group:if(started || fraction)add(',');else if(!model.fill)add(' ');break;
        case point:leading_sign();add('.');fraction=true;break;
        case literal:add(token.literal);break;
        case currency:add(' ');break; // C/POSIX locale has an empty currency symbol.
        case sign:if(model.sign_after)add(negative?'-':'+');break;
        case minus:if(negative)add('-');else if(!model.fill)add(' ');break;
        case plus:if(!negative)add('+');else if(!model.fill)add(' ');break;
        case signed_digit:add(negative?'-':'+');break;
        case bracket:if(negative)add('>');else if(!model.fill)add(' ');break;
        case ordinal:if(!negative && !overflow && !fraction) {
            auto const last=magnitude%100;
            auto suffix=last>=11 && last<=13?"th":last%10==1?"st":last%10==2?"nd":last%10==3?"rd":"th";
            for(char c:std::string_view(suffix))add(token.literal=='T'?static_cast<char>(c-'a'+'A'):c);
        }break;
        default:break;
        }
    }
    return result;
}
}
