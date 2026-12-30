#pragma once
#include <ctdb/detail/sql_text.hpp>
namespace ctdb::sql::detail {
// The embedded COPY text protocol is lowered once, before query binding. Its
// rows use the ordinary INSERT conversion and atomic transaction machinery.
constexpr std::string decode_copy_field(std::string_view field) {
    std::string result;
    for(std::size_t i=0;i<field.size();++i) {
        char c=field[i];
        if(c=='\\') {
            if(++i==field.size())throw "ctdb SQL: incomplete COPY escape";
            c=field[i];
            if(c=='b')c='\b';else if(c=='f')c='\f';else if(c=='n')c='\n';else if(c=='r')c='\r';else if(c=='t')c='\t';else if(c=='v')c='\v';
            else if((c>='0' && c<='7') || c=='x') {
                bool const hex=c=='x';unsigned value{},digits{};
                if(hex)++i;
                while(i<field.size() && digits<(hex?2u:3u)) {
                    unsigned const digit=hex?ctdb::bit_digit(field[i],true):field[i]>='0' && field[i]<='7'?static_cast<unsigned>(field[i]-'0'):8;
                    if(digit>=(hex?16u:8u))break;
                    value=value*(hex?16u:8u)+digit;++i;++digits;
                }
                if(!digits) {c='x';--i;}
                else {c=static_cast<char>(value);--i;}
            }
        }
        if(!c)throw "ctdb SQL: COPY text cannot contain NUL";
        result+=c;
    }
    return result;
}
template<fixed_string SQL>consteval auto lower_copy() {
    parser p(SQL.view());p.expect("copy");auto const table=p.identifier();
    text result;result.add("INSERT INTO ");result.quoted(table);
    if(p.take(token_kind::left_paren)) {
        result.add("(");bool first=true;
        do {if(!first)result.add(",");first=false;result.quoted(p.identifier());}while(p.take(token_kind::comma));
        p.expect(token_kind::right_paren);result.add(")");
    }
    p.expect("from");p.expect("stdin");
    if(p.current.kind!=token_kind::semicolon)throw "ctdb SQL: COPY requires text FROM stdin";
    auto source=SQL.view().substr(p.current.begin+1);
    while(!source.empty() && (source.front()==' ' || source.front()=='\t'))source.remove_prefix(1);
    if(source.starts_with("\r\n"))source.remove_prefix(2);
    else if(source.starts_with('\n') || source.starts_with('\r'))source.remove_prefix(1);
    else throw "ctdb SQL: COPY data must start on a new line";
    result.add(" VALUES ");bool first_row=true,terminated=false;
    while(!source.empty()) {
        auto const end=source.find_first_of("\r\n");
        auto const line=source.substr(0,end);
        if(end==source.npos)source={};
        else {auto const width=source.substr(end).starts_with("\r\n")?2:1;source.remove_prefix(end+width);}
        if(line=="\\."){terminated=true;break;}
        if(!first_row)result.add(",");
        first_row=false;result.add("(");
        std::size_t begin{};
        while(true) {
            auto const tab=line.find('\t',begin);auto const field=line.substr(begin,tab==line.npos?line.size()-begin:tab-begin);
            if(field=="\\N")result.add("NULL");
            else {
                result.add("'");for(char c:decode_copy_field(field)){if(c=='\'')result.add("'");result.add(std::string_view(&c,1));}result.add("'");
            }
            if(tab==line.npos)break;
            begin=tab+1;result.add(",");
        }
        result.add(")");
    }
    if(!terminated || first_row)throw "ctdb SQL: COPY requires rows and a terminating \\. line";
    parser tail(source);tail.finish();result.add(";");return result;
}
}
