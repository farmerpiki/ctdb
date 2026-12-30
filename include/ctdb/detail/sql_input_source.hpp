#pragma once
namespace ctdb::sql::detail {
struct input_source {std::size_t begin{},end{};text replacement;};
constexpr input_source find_input_source(std::string_view sql) {
    return find_table_function(sql,"pg_input_error_info",[&](parser& p) {
        input_source result;result.begin=p.current.begin;p.advance();p.expect(token_kind::left_paren);
        auto literal=[&]()->std::optional<std::string> {
            if(p.take("null"))return {};
            if(p.current.kind!=token_kind::string)throw "ctdb SQL: pg_input_error_info requires literal arguments";
            auto value=decode_string(sql,p.current.begin,p.current.size);p.advance();return value;
        };
        auto const value=literal();p.expect(token_kind::comma);auto const target=literal();p.expect(token_kind::right_paren);
        auto alias=make_name("pg_input_error_info");
        if(auto const supplied=parse_source_alias_name(p);supplied.size)alias=supplied;
        std::optional<std::string> message;std::string_view code;
        if(value && target) {
            parser type_parser(*target);std::size_t width{};auto const type=parse_cast_type(type_parser,width);type_parser.finish();
            (void)input_type_name(type);
            auto const checked=validate_input(*value,type,width);
            if(!checked) {message=input_error_message(*value,type,checked.error(),width);code=checked.error()==ctdb::error::bit_length_mismatch?"22026":checked.error()==ctdb::error::numeric_overflow?"22003":checked.error()==ctdb::error::text_too_long?"22001":checked.error()==ctdb::error::invalid_datetime_format?"22007":checked.error()==ctdb::error::datetime_overflow?"22008":"22P02";}
        }
        auto& out=result.replacement;out.add("(SELECT ");
        if(message) {
            out.add("'");
            for(char c:*message) {if(c=='\'')out.add("'");out.add(std::string_view(&c,1));}
            out.add("'::TEXT");
        } else out.add("NULL::TEXT");
        out.add(" AS message,NULL::TEXT AS detail,NULL::TEXT AS hint,");
        if(message) {out.add("'");out.add(code);out.add("'::TEXT");}else out.add("NULL::TEXT");
        out.add(" AS sql_error_code) AS ");out.quoted(alias);out.add(" ");result.end=p.current.begin;return result;
    });
}
template<fixed_string SQL,auto Source=find_input_source(SQL.view())>consteval auto lower_input_source() {
    text result;result.add(SQL.view().substr(0,Source.begin));result.add(Source.replacement.view());result.add(SQL.view().substr(Source.end));return result;
}
}
