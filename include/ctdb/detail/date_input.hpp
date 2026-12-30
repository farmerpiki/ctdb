#pragma once
#include <ctdb/date.hpp>
#include <ctdb/detail/text_input.hpp>

namespace ctdb::detail {
constexpr std::optional<int> relative_date_offset(std::string_view input) {
    if(ascii_iequal(input,"now") || ascii_iequal(input,"today"))return 0;
    if(ascii_iequal(input,"yesterday"))return -1;
    if(ascii_iequal(input,"tomorrow"))return 1;
    return {};
}
constexpr std::expected<date_value,error> date_input(std::string_view input,date_order order=date_order::mdy) {
    input=trim_input(input);
    if(ascii_iequal(input,"epoch"))return date_value{static_cast<std::int32_t>(date_days(1970,1,1))};
    if(ascii_iequal(input,"infinity") || ascii_iequal(input,"+infinity"))return date_value::infinity();
    if(ascii_iequal(input,"-infinity"))return date_value::infinity(true);
    if(auto relative=relative_date_offset(input)) {
        if(std::is_constant_evaluated())return std::unexpected(error::invalid_datetime_format);
        return date_value{current_date_utc().days+*relative};
    }
    bool bc=false;
    if(input.size()>3 && (ascii_iequal(input.substr(input.size()-3)," bc") || ascii_iequal(input.substr(input.size()-3)," ad"))) {
        bc=ascii_fold(input.back())=='c';input=trim_input(input.substr(0,input.size()-3));
    }
    auto number=[](std::string_view token)->std::expected<std::int32_t,error> {
        std::int32_t value{};auto const parsed=std::from_chars(token.data(),token.data()+token.size(),value);
        if(parsed.ec==std::errc::result_out_of_range)return std::unexpected(error::datetime_overflow);
        if(parsed.ec!=std::errc{} || parsed.ptr!=token.data()+token.size())return std::unexpected(error::invalid_datetime_format);
        return value;
    };
    if(input.size()>1 && ascii_fold(input.front())=='j' && input[1]>='0' && input[1]<='9') {
        if(bc)return std::unexpected(error::invalid_datetime_format);
        auto const julian=number(input.substr(1));if(!julian)return std::unexpected(julian.error());
        auto const value=date_value{*julian-2451545};
        if(!valid_date(value))return std::unexpected(error::datetime_overflow);
        return value;
    }
    struct field {std::int32_t value{};std::size_t width{};bool month{};};
    std::array<field,3> fields{};std::size_t count{};
    auto rest=input;
    while(!rest.empty()) {
        while(!rest.empty() && (input_space(rest.front()) || rest.front()=='-' || rest.front()=='/' || rest.front()==',' || rest.front()=='.'))rest.remove_prefix(1);
        if(rest.empty())break;
        if(count==fields.size())return std::unexpected(error::invalid_datetime_format);
        auto const numeric=rest.front()>='0' && rest.front()<='9';
        auto const length=rest.find_first_not_of(numeric?"0123456789":"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ");
        auto const token=rest.substr(0,length);
        if(token.empty())return std::unexpected(error::invalid_datetime_format);
        auto& field=fields[count++];field.width=token.size();
        if(numeric) {auto const parsed=number(token);if(!parsed)return std::unexpected(parsed.error());field.value=*parsed;}
        else {
            constexpr std::array<std::string_view,12> months{"january","february","march","april","may","june","july","august","september","october","november","december"};
            auto const found=std::ranges::find_if(months,[&](auto name){return ascii_iequal(token,name) || (token.size()==3 && ascii_iequal(token,name.substr(0,3)));});
            if(found==months.end())return std::unexpected(error::invalid_datetime_format);
            field.month=true;field.value=static_cast<std::int32_t>(found-months.begin()+1);
        }
        rest.remove_prefix(token.size());
    }
    if(count==1 && !fields[0].month && (fields[0].width==6 || fields[0].width==8)) {
        fields={field{fields[0].value/10000,fields[0].width-4,false},field{fields[0].value/100%100,2,false},field{fields[0].value%100,2,false}};
        count=3;order=date_order::ymd;
    }
    if(count==2 && fields[0].width>=3 && fields[1].width==3 && input.find('.')!=input.npos) {
        auto const start=make_date(bc?-fields[0].value:fields[0].value,1,1);
        if(!start || fields[1].value<1 || fields[1].value>366)return std::unexpected(error::datetime_overflow);
        auto const value=date_value{start->days+fields[1].value-1};
        if(!valid_date(value) || date_civil(value.days).year!=date_civil(start->days).year)return std::unexpected(error::datetime_overflow);
        return value;
    }
    if(count!=3)return std::unexpected(error::invalid_datetime_format);
    int year=-1,month=-1,day=-1;
    for(int i=0;i<3;++i)if(fields[i].month) {if(month!=-1)return std::unexpected(error::invalid_datetime_format);month=i;}
    if(month!=-1) {
        // A delimited numeric date is lexed before a trailing word; a text
        // month can occur first or between numbers, never after YY-MM-.
        bool const delimited=input.find_first_of("-/")!=input.npos;
        if(month==2 && delimited)return std::unexpected(error::invalid_datetime_format);
        // Separate words are interpreted in sequence. A text month can replace
        // the initial MDY number only if it can become a day (1..31), and cannot
        // replace a numeric month once both month and day have been assigned.
        if(!delimited && fields[0].width<=2 &&
           ((month==2 && order!=date_order::ymd) ||
            (month==1 && order==date_order::mdy && fields[0].value>31)))
            return std::unexpected(error::invalid_datetime_format);
        std::array<int,2> numeric{};std::size_t n{};
        for(int i=0;i<3;++i)if(i!=month)numeric[n++]=i;
        year=fields[numeric[0]].width>=3?numeric[0]:fields[numeric[1]].width>=3?numeric[1]:order==date_order::ymd?numeric[0]:numeric[1];
        day=year==numeric[0]?numeric[1]:numeric[0];
    } else if(fields[0].width>=3 || order==date_order::ymd) {year=0;month=1;day=2;}
    else if(order==date_order::dmy) {year=2;month=1;day=0;}
    else {year=2;month=0;day=1;}
    auto y=fields[year].value;
    if(!bc && fields[year].width<=2)y+=y<70?2000:1900;
    auto const value=make_date(bc?-y:y,fields[month].value,fields[day].value);
    if(!value)return std::unexpected(error::datetime_overflow);
    return *value;
}
}
