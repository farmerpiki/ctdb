#pragma once

#include <ctdb/decimal.hpp>
#include <ctdb/detail/date_input.hpp>
#include <ctdb/sql_schema.hpp>
#include <ctdb/detail/sql_scalar_components.hpp>
#include <ctdb/detail/grouping_sets.hpp>
#include <ctdb/detail/string_ops.hpp>
#include <ctdb/detail/integer_ops.hpp>
#include <ctdb/detail/numeric_format.hpp>
#include <ctdb/detail/float_math.hpp>
#include <array>
#include <algorithm>
#include <optional>
#include <vector>
#include <charconv>
#include <span>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <iterator>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>

namespace ctdb::sql {
namespace detail {
constexpr std::size_t max_predicates = 32, max_parameters = 32, max_relations = 8;
constexpr bool letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
constexpr bool digit(char c) { return c >= '0' && c <= '9'; }
constexpr char lower(char c) { return static_cast<char>(ctdb::detail::ascii_fold(static_cast<unsigned char>(c))); }
constexpr bool space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }
constexpr name indexed_name(std::string_view prefix,std::size_t index) {
    std::array<char,std::numeric_limits<std::size_t>::digits10+1> digits{};
    auto const [end,error]=std::to_chars(digits.data(),digits.data()+digits.size(),index);
    if(error!=std::errc{})throw "ctdb SQL: generated identifier index overflow";
    std::string result(prefix);result.append(digits.data(),static_cast<std::size_t>(end-digits.data()));
    return make_name(result);
}
constexpr bool valid_cpp_name(name const& n) {
    auto s = n.view();
    if (s.empty() || !letter(s.front())) return false;
    for (char c : s) if (!letter(c) && !digit(c))
        return false;
    if (s.find("__") != s.npos || (s.size() > 1 && s[0] == '_' && s[1] >= 'A' && s[1] <= 'Z'))
        return false;
    constexpr std::string_view keywords =
        " alignas alignof and and_eq asm atomic_cancel atomic_commit atomic_noexcept auto bitand bitor bool break "
        "case catch char char8_t char16_t char32_t class compl concept const consteval constexpr constinit const_cast "
        "continue contract_assert co_await co_return co_yield decltype default delete do double dynamic_cast else "
        "enum explicit export extern false float for friend goto if inline int long mutable namespace new noexcept "
        "not not_eq nullptr operator or or_eq private protected public reflexpr register reinterpret_cast requires "
        "return short signed sizeof static static_assert static_cast struct switch synchronized template this "
        "thread_local throw true try typedef typeid typename union unsigned using virtual void volatile wchar_t "
        "while xor xor_eq ";
    std::string needle = " "; needle += s; needle += ' ';
    if (keywords.find(needle) != keywords.npos) return false;
    return true;
}
// Reserve every naturally valid name before creating escaped member names.
constexpr auto cpp_names(std::span<name const> sql_names) {
    std::vector<name> result;
    auto usable=[](name const& n) {
        return valid_cpp_name(n) && n.view()!="row_type" && n.view()!="result_type" && n.view()!="internal_result";
    };
    for(auto const& original:sql_names) {
        auto candidate=original;
        if(!usable(candidate) || std::ranges::contains(result,candidate)) {
            std::string stem="r_";
            for(char c:original.view()) {
                if(letter(c) || digit(c)) {
                    if(c!='_' || stem.back()!='_')stem+=c;
                } else if(stem.back()!='_')stem+='_';
            }
            while(stem.size()>2 && stem.back()=='_')stem.pop_back();
            if(stem.size()==2)stem+="column";
            stem.resize(std::min(stem.size(),std::size_t{48}));
            while(stem.size()>2 && stem.back()=='_')stem.pop_back();
            candidate=make_name(stem);
            for(std::size_t suffix=2; !usable(candidate) || std::ranges::contains(sql_names,candidate) || std::ranges::contains(result,candidate);++suffix)
                candidate=indexed_name(stem+"_",suffix);
        }
        result.push_back(candidate);
    }
    return result;
}

enum class token_kind { end, identifier, quoted_identifier, number, decimal, string, parameter, comma, dot, star,
    left_paren, right_paren, left_bracket, right_bracket, semicolon, equal, not_equal, less, less_equal, greater, greater_equal, minus, plus, slash, percent, cast_operator, bit_and, bit_or, square_root, cube_root, bit_xor, bit_not, concatenate, shift_left, shift_right, power, absolute, starts_with, like, ilike, not_like, not_ilike, not_regular };
constexpr bool pattern_operator(token_kind kind) {
    return kind==token_kind::bit_not || kind==token_kind::not_regular || kind==token_kind::like || kind==token_kind::ilike || kind==token_kind::not_like || kind==token_kind::not_ilike;
}
struct token {
    token_kind kind{};
    name identifier{};
    std::size_t begin{}, size{};
};
constexpr unsigned literal_digit(char c) {
    if(digit(c))return static_cast<unsigned>(c-'0');
    if(lower(c)>='a' && lower(c)<='f')return static_cast<unsigned>(lower(c)-'a'+10);
    return 16;
}
constexpr unsigned literal_base(std::string_view text) {
    if(text.size()>1 && text.front()=='0') {
        switch(lower(text[1])) {case 'b':return 2;case 'o':return 8;case 'x':return 16;}
    }
    return 10;
}
class lexer {
    std::string_view source_;
    std::size_t position_{};
    constexpr std::size_t scan_digits(unsigned base,bool preceding=false) {
        std::size_t count{};
        while(position_<source_.size()) {
            if(literal_digit(source_[position_])<base){++position_;++count;preceding=true;}
            else if(source_[position_]=='_') {
                if(!preceding || position_+1==source_.size() || literal_digit(source_[position_+1])>=base)
                    throw "ctdb SQL: invalid numeric digit separator";
                ++position_;preceding=false;
            } else break;
        }
        return count;
    }
public:
    constexpr explicit lexer(std::string_view source) : source_(source) {}
    constexpr token next() {
        for (;;) {
            while (position_ < source_.size() && space(source_[position_])) ++position_;
            if (source_.substr(position_, 2) == "--") {
                position_=std::min(source_.find_first_of("\r\n",position_+2),source_.size());
            } else if (source_.substr(position_, 2) == "/*") {
                position_ += 2;
                unsigned depth = 1;
                while (depth && position_ < source_.size()) {
                    if (source_.substr(position_, 2) == "/*") { ++depth; position_ += 2; }
                    else if (source_.substr(position_, 2) == "*/") { --depth; position_ += 2; }
                    else ++position_;
                }
                if (depth) throw "ctdb SQL: unterminated block comment";
            } else break;
        }
        token result; result.begin = position_;
        if (position_ == source_.size()) return result;
        char c = source_[position_++];
        bool const escaped=(c=='e' || c=='E') && position_<source_.size() && source_[position_]=='\'';
        if(escaped)c=source_[position_++];
        if (letter(c)) {
            std::string word(1, lower(c));
            while (position_ < source_.size() &&
                (letter(source_[position_]) || digit(source_[position_]) || source_[position_] == '$'))
                word += lower(source_[position_++]);
            result.kind = token_kind::identifier; result.identifier = make_name(word);
        } else if (c == '"' || c == '\'') {
            std::string decoded;
            bool closed = false;
            while (position_ < source_.size()) {
                char current = source_[position_++];
                if(escaped && current=='\\') {
                    if(position_==source_.size())throw "ctdb SQL: unterminated escape string";
                    decoded+=current;decoded+=source_[position_++];continue;
                }
                if (current == c) {
                    if (position_ < source_.size() && source_[position_] == c) { ++position_; decoded += c; }
                    else { closed = true; break; }
                } else {
                    if (current == 0) throw "ctdb SQL: NUL in SQL string";
                    decoded += current;
                }
            }
            if (!closed) throw "ctdb SQL: unterminated quoted token";
            result.kind = c == '"' ? token_kind::quoted_identifier : token_kind::string;
            if (c == '"') result.identifier = make_name(decoded);
        } else if (digit(c) || c == '$' || (c=='.' && position_<source_.size() && digit(source_[position_]))) {
            result.kind = c == '$' ? token_kind::parameter : token_kind::number;
            if (c == '$' && (position_ == source_.size() || !digit(source_[position_])))
                throw "ctdb SQL: parameter must be $1..$32; dollar-quoted strings are unsupported";
            if(c=='$') {
                while(position_<source_.size() && digit(source_[position_]))++position_;
            } else {
                auto const base=literal_base(source_.substr(result.begin));
                bool fractional=c=='.';
                if(base!=10) {
                    ++position_; // Base prefix; PostgreSQL permits one following separator.
                    if(position_<source_.size() && source_[position_]=='_')++position_;
                    if(!scan_digits(base))throw "ctdb SQL: numeric base prefix requires digits";
                } else {
                    scan_digits(10,!fractional);
                    if(!fractional && position_<source_.size() && source_[position_]=='.') {
                        fractional=true;++position_;scan_digits(10);
                    }
                    if(position_<source_.size() && (source_[position_]=='e' || source_[position_]=='E')) {
                        fractional=true;++position_;
                        if(position_<source_.size() && (source_[position_]=='+' || source_[position_]=='-'))++position_;
                        if(!scan_digits(10))throw "ctdb SQL: decimal exponent requires digits";
                    }
                }
                if(fractional)result.kind=token_kind::decimal;
            }
            if(position_<source_.size() && (letter(source_[position_]) || digit(source_[position_])))
                throw "ctdb SQL: trailing junk after numeric literal";
        } else {
            switch (c) {
            case ':':
                if(position_==source_.size() || source_[position_++]!=':')throw "ctdb SQL: unsupported token or operator";
                result.kind=token_kind::cast_operator;break;
            case '[': result.kind=token_kind::left_bracket;break;
            case ']': result.kind=token_kind::right_bracket;break;
            case ',': result.kind = token_kind::comma; break;
            case '.': result.kind = token_kind::dot; break;
            case '*': result.kind = token_kind::star; break;
            case '/': result.kind = token_kind::slash; break;
            case '%':
                // PostgreSQL treats %- and %+ as user-defined operator names.
                // A -- comment terminates an operator token instead.
                if(position_<source_.size() && (source_[position_]=='+' || source_[position_]=='-')
                    && source_.substr(position_,2)!="--")throw "ctdb SQL: unsupported operator";
                result.kind = token_kind::percent; break;
            case '&':result.kind=token_kind::bit_and;break;
            case '|':
                result.kind=token_kind::bit_or;
                if(position_<source_.size() && source_[position_]=='|') {++position_;result.kind=token_kind::concatenate;}
                if(position_<source_.size() && source_[position_]=='/') {++position_;result.kind=result.kind==token_kind::concatenate?token_kind::cube_root:token_kind::square_root;}
                break;
            case '^':
                result.kind=token_kind::power;
                if(position_<source_.size() && source_[position_]=='@'){++position_;result.kind=token_kind::starts_with;}
                break;
            case '#':result.kind=token_kind::bit_xor;break;
            case '@':result.kind=token_kind::absolute;break;
            case '~':
                result.kind=token_kind::bit_not;
                if(position_<source_.size() && source_[position_]=='~') {
                    ++position_;result.kind=token_kind::like;
                    if(position_<source_.size() && source_[position_]=='*') {++position_;result.kind=token_kind::ilike;}
                }
                break;
            case '(': result.kind = token_kind::left_paren; break;
            case ')': result.kind = token_kind::right_paren; break;
            case ';': result.kind = token_kind::semicolon; break;
            case '=': result.kind = token_kind::equal; break;
            case '-': result.kind = token_kind::minus; break;
            case '+': result.kind = token_kind::plus; break;
            case '<':
                result.kind = token_kind::less;
                if (position_ < source_.size() && source_[position_] == '=') { ++position_; result.kind = token_kind::less_equal; }
                else if (position_ < source_.size() && source_[position_] == '>') { ++position_; result.kind = token_kind::not_equal; }
                else if (position_ < source_.size() && source_[position_] == '<') { ++position_; result.kind = token_kind::shift_left; }
                break;
            case '>':
                result.kind = token_kind::greater;
                if (position_ < source_.size() && source_[position_] == '=') { ++position_; result.kind = token_kind::greater_equal; }
                else if (position_ < source_.size() && source_[position_] == '>') { ++position_; result.kind = token_kind::shift_right; }
                break;
            case '!':
                if(position_<source_.size() && source_[position_]=='~' && source_.substr(position_,2)!="~~") {++position_;result.kind=token_kind::not_regular;}
                else if(source_.substr(position_,2)=="~~") {
                    position_+=2;result.kind=token_kind::not_like;
                    if(position_<source_.size() && source_[position_]=='*') {++position_;result.kind=token_kind::not_ilike;}
                } else {
                    if (position_ == source_.size() || source_[position_++] != '=') throw "ctdb SQL: unsupported operator";
                    result.kind = token_kind::not_equal;
                }
                break;
            default: throw "ctdb SQL: unsupported token or operator";
            }
        }
        bool const ordinary_operator=result.kind==token_kind::plus || result.kind==token_kind::minus ||
            result.kind==token_kind::star || result.kind==token_kind::slash || result.kind==token_kind::percent ||
            result.kind==token_kind::equal || result.kind==token_kind::not_equal || result.kind==token_kind::less ||
            result.kind==token_kind::less_equal || result.kind==token_kind::greater || result.kind==token_kind::greater_equal;
        if(ordinary_operator && position_<source_.size() && std::string_view("~!@#%^&|`?").contains(source_[position_]))
            throw "ctdb SQL: unsupported operator";
        bool const special=result.kind==token_kind::bit_and || result.kind==token_kind::bit_or || result.kind==token_kind::concatenate ||
            result.kind==token_kind::bit_xor || result.kind==token_kind::bit_not || result.kind==token_kind::starts_with ||
            pattern_operator(result.kind);
        bool const shift=result.kind==token_kind::shift_left || result.kind==token_kind::shift_right;
        if((special || shift) && position_<source_.size()) {
            auto const suffix=source_.substr(position_,2);
            auto const operators=special?std::string_view("~!@#%^&|`?+-*/<>="):std::string_view("~!@#%^&|`?*/<>=");
            if(operators.contains(source_[position_]) && suffix!="--" && suffix!="/*")throw "ctdb SQL: unsupported operator";
        }
        result.size = position_ - result.begin;
        return result;
    }
};

// SQL separators and radix prefixes belong to the source language. Text casts
// remain strict PostgreSQL input conversions and never use this normalizer.
constexpr std::string literal_digits(std::string_view text) {
    std::string result;std::ranges::copy(text | std::views::filter([](char c){return c!='_';}),std::back_inserter(result));return result;
}
constexpr std::uint64_t unsigned_number(std::string_view text) {
    auto const cleaned=literal_digits(text);auto digits=std::string_view(cleaned);
    auto const base=literal_base(digits);if(base!=10)digits.remove_prefix(2);
    std::uint64_t value{};auto const converted=std::from_chars(digits.data(),digits.data()+digits.size(),value,base);
    if(converted.ec!=std::errc{} || converted.ptr!=digits.data()+digits.size())throw "ctdb SQL: integer literal out of range";
    return value;
}
constexpr std::optional<std::int64_t> literal_integer(std::string_view text,bool negative=false) {
    auto const cleaned=literal_digits(text);auto digits=std::string_view(cleaned);
    auto const base=literal_base(digits);if(base!=10)digits.remove_prefix(2);
    std::uint64_t magnitude{};auto const parsed=std::from_chars(digits.data(),digits.data()+digits.size(),magnitude,base);
    constexpr auto maximum=static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
    if(parsed.ec!=std::errc{} || parsed.ptr!=digits.data()+digits.size() || magnitude>maximum+negative)return {};
    if(negative && magnitude==maximum+1)return std::numeric_limits<std::int64_t>::min();
    auto const value=static_cast<std::int64_t>(magnitude);return negative?-value:value;
}
constexpr std::string literal_number_text(std::string_view text) {
    lexer tokens(text);auto token=tokens.next();bool const negative=token.kind==token_kind::minus;
    if(negative)token=tokens.next();
    if(token.kind!=token_kind::number && token.kind!=token_kind::decimal)throw "ctdb SQL: expected numeric literal";
    auto result=literal_digits(text.substr(token.begin,token.size));
    if(tokens.next().kind!=token_kind::end)throw "ctdb SQL: trailing junk after numeric literal";
    auto const base=literal_base(result);
    if(base!=10) {
        ctdb::numeric_integer value;
        for(char c:std::string_view(result).substr(2)) {
            if(!ctdb::numeric_integer::multiply(value,ctdb::numeric_integer(static_cast<int>(base)),value)
                || !ctdb::numeric_integer::add(value,ctdb::numeric_integer(static_cast<int>(literal_digit(c))),value))
                throw "ctdb SQL: numeric literal exceeds physical precision";
        }
        std::array<char,ctdb::decimal_value::text_capacity> output{};
        auto const end=value.to_chars(output.data(),output.data()+output.size());
        if(end.ec!=std::errc{})throw "ctdb SQL: numeric literal exceeds physical precision";
        result.assign(output.data(),end.ptr);
    }
    if(negative)result.insert(result.begin(),'-');
    return result;
}
class parser {
    lexer lexer_;
public:
    std::string_view source;
    token current;
    constexpr explicit parser(std::string_view text) : lexer_(text), source(text), current(lexer_.next()) {}
    constexpr void advance() { current = lexer_.next(); }
    constexpr bool keyword(std::string_view word) const {
        return current.kind == token_kind::identifier && current.identifier.view() == word;
    }
    constexpr bool take(std::string_view word) { if (!keyword(word)) return false; advance(); return true; }
    constexpr bool take(token_kind kind) { if (current.kind != kind) return false; advance(); return true; }
    constexpr void expect(std::string_view word) { if (!take(word)) throw "ctdb SQL: expected keyword (unsupported or malformed SQL)"; }
    constexpr void expect(token_kind kind) { if (!take(kind)) throw "ctdb SQL: expected punctuation (unsupported or malformed SQL)"; }
    constexpr name identifier(bool output_label=false) {
        if (!output_label && current.kind == token_kind::identifier) {
            constexpr std::string_view reserved =
                " all analyse analyze and any array as asc asymmetric authorization binary both case cast check "
                "collate collation column concurrently constraint create cross current_catalog current_date "
                "current_role current_schema current_time current_timestamp current_user default deferrable "
                "desc distinct do else end except false fetch for foreign freeze from full grant group having "
                "ilike in initially inner intersect into is isnull join lateral leading left like limit localtime "
                "localtimestamp natural not notnull null offset on only or order outer overlaps placing primary "
                "references returning right select session_user similar some symmetric table tablesample then "
                "to trailing true union unique user using variadic verbose when where window with ";
            std::string needle = " "; needle += current.identifier.view(); needle += ' ';
            if (reserved.find(needle) != reserved.npos)
                throw "ctdb SQL: reserved keyword used as identifier; double-quote it";
        }
        if (current.kind != token_kind::identifier && current.kind != token_kind::quoted_identifier)
            throw "ctdb SQL: expected identifier";
        auto result = current.identifier; advance(); return result;
    }
    constexpr std::int64_t integer() {
        bool negative = take(token_kind::minus);
        if (current.kind != token_kind::number) throw "ctdb SQL: expected integer literal";
        auto number = unsigned_number(source.substr(current.begin, current.size)); advance();
        constexpr auto max = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
        if (number > max + negative) throw "ctdb SQL: integer literal out of range";
        if (negative && number == max + 1) return std::numeric_limits<std::int64_t>::min();
        return negative ? -static_cast<std::int64_t>(number) : static_cast<std::int64_t>(number);
    }
    constexpr void finish() {
        take(token_kind::semicolon);
        if (current.kind != token_kind::end) throw "ctdb SQL: unsupported syntax or multiple statements";
    }
};

enum class data_type { smallint, integer, bigint, boolean, text, character, varchar, bytea, internal_char, decimal, floating, real, int2vector, time, date, timestamp, oid, oidvector, name_type, money, macaddr, macaddr8, bit, varbit, pg_lsn };
constexpr data_type parse_float_precision(parser& p) {
    if(!p.take(token_kind::left_paren))return data_type::floating;
    auto const bits=p.integer();
    if(bits<1 || bits>53)throw "ctdb SQL: FLOAT precision must be 1..53";
    p.expect(token_kind::right_paren);
    return bits<=24?data_type::real:data_type::floating;
}
constexpr bool bit_data_type(data_type type) {return type==data_type::bit || type==data_type::varbit;}
constexpr data_type parse_bit_type(parser& p,std::size_t& width) {
    bool const varying=p.take("varbit") || (p.take("bit") && p.take("varying"));
    width=varying?0:1;
    if(p.take(token_kind::left_paren)) {
        auto const value=p.integer();p.expect(token_kind::right_paren);
        if(value<=0 || value>1048576)throw "ctdb SQL: BIT length must be 1..1048576";
        width=static_cast<std::size_t>(value);
    }
    return varying?data_type::varbit:data_type::bit;
}
constexpr bool integer_type(data_type type) {
    return type==data_type::smallint || type==data_type::integer || type==data_type::bigint;
}
constexpr std::size_t parse_character_width(parser& p,data_type type,std::size_t fallback) {
    if(!p.take(token_kind::left_paren))return fallback;
    auto const width=p.integer();
    if(width<=0 || width>10485760)
        throw type==data_type::varchar?"ctdb SQL: VARCHAR length must be 1..10485760":"ctdb SQL: CHAR length must be 1..10485760";
    p.expect(token_kind::right_paren);
    return static_cast<std::size_t>(width);
}
struct default_definition {
    default_kind kind{};
    std::int64_t integer{};
    std::size_t begin{}, size{};
};
struct column_definition {
    name identifier; data_type type{}; std::size_t character_width{}; bool not_null{}, primary{}, explicit_null{};
    identity_options identity{};
    default_definition literal{};
};
struct check_definition {name identifier;std::size_t begin{},size{};bool enforced=true;};
struct unique_definition {
    name identifier;std::array<std::size_t,max_columns> columns{};std::size_t size{};bool nulls_not_distinct{},column_constraint{};
};
struct foreign_definition {
    name identifier{},target_table{};
    std::array<std::size_t,max_columns> columns{},targets{};
    std::size_t size{},target_size{};
    bool column_constraint{},match_full{};
};
struct table_definition {
    name identifier;std::array<column_definition,max_columns> columns{};std::size_t size{};
    std::array<check_definition,32> checks{};std::size_t check_count{};
    std::array<unique_definition,32> uniques{};std::size_t unique_count{};
    std::array<foreign_definition,32> foreign_keys{};std::size_t foreign_count{};
    bool temporary=false;
};
constexpr void parse_check(parser& p,table_definition& table,name identifier={}) {
    if(table.check_count==table.checks.size())throw "ctdb SQL: too many CHECK constraints (limit 32)";
    if(identifier.size)for(auto const& existing:std::span(table.checks).first(table.check_count))
        if(existing.identifier==identifier)throw "ctdb SQL: duplicate CHECK constraint name";
    p.expect("check");p.expect(token_kind::left_paren);
    auto const begin=p.current.begin;
    std::size_t depth=1;
    while(depth) {
        if(p.current.kind==token_kind::end)throw "ctdb SQL: unterminated CHECK constraint";
        if(p.current.kind==token_kind::left_paren)++depth;
        else if(p.current.kind==token_kind::right_paren)--depth;
        if(depth)p.advance();
    }
    check_definition check{identifier,begin,p.current.begin-begin};p.advance();
    if(p.take("enforced"))check.enforced=true;
    else if(p.keyword("not")) {
        auto next=p;next.advance();
        if(next.take("enforced")) {p=next;check.enforced=false;}
    }
    table.checks[table.check_count++]=check;
}
constexpr void parse_unique(parser& p,table_definition& table,name identifier={},bool column=false) {
    if(table.unique_count==table.uniques.size())throw "ctdb SQL: too many UNIQUE constraints (limit 32)";
    unique_definition constraint{.identifier=identifier,.column_constraint=column};
    p.expect("unique");
    if(p.take("nulls")) {constraint.nulls_not_distinct=p.take("not");p.expect("distinct");}
    if(column)constraint.columns[constraint.size++]=table.size;
    else {
        p.expect(token_kind::left_paren);
        do {
            if(constraint.size==max_columns)throw "ctdb SQL: too many UNIQUE columns";
            // Retain source offsets until all columns (including forward references)
            // are known; the final definition stores only resolved member indexes.
            auto const offset=p.current.begin;
            p.identifier();
            constraint.columns[constraint.size++]=offset;
        } while(p.take(token_kind::comma));
        p.expect(token_kind::right_paren);
    }
    table.uniques[table.unique_count++]=constraint;
}
constexpr void parse_foreign(parser& p,table_definition& table,name identifier={},bool column=false) {
    if(table.foreign_count==table.foreign_keys.size())throw "ctdb SQL: too many foreign keys (limit 32)";
    foreign_definition constraint{.identifier=identifier,.column_constraint=column};
    auto names=[&](auto& fields,std::size_t& size) {
        p.expect(token_kind::left_paren);
        do {
            if(size==max_columns)throw "ctdb SQL: too many foreign key columns";
            fields[size++]=p.current.begin;p.identifier();
        } while(p.take(token_kind::comma));
        p.expect(token_kind::right_paren);
    };
    if(column)constraint.columns[constraint.size++]=table.size;
    else {p.expect("foreign");p.expect("key");names(constraint.columns,constraint.size);}
    p.expect("references");constraint.target_table=p.identifier();
    if(p.current.kind==token_kind::left_paren)names(constraint.targets,constraint.target_size);
    if(constraint.target_size && constraint.target_size!=constraint.size)throw "ctdb SQL: foreign key column count mismatch";
    if(p.take("match")) {
        if(p.take("full"))constraint.match_full=true;
        else p.expect("simple");
    }
    bool on_delete{},on_update{};
    while(p.take("on")) {
        bool& seen=p.take("delete")?on_delete:(p.expect("update"),on_update);
        if(std::exchange(seen,true))throw "ctdb SQL: repeated foreign key action";
        if(!p.take("restrict")) {p.expect("no");p.expect("action");}
    }
    table.foreign_keys[table.foreign_count++]=constraint;
}
constexpr std::size_t parse_temporal_precision(parser& p,data_type type) {
    if(!p.take(token_kind::left_paren))return 7;
    auto const precision=p.integer();
    if(precision<0 || precision>6)
        throw type==data_type::timestamp?"ctdb SQL: TIMESTAMP precision must be 0..6":"ctdb SQL: TIME precision must be 0..6";
    p.expect(token_kind::right_paren);
    return static_cast<std::size_t>(precision)+1;
}
constexpr void parse_column_type(parser& p,column_definition& column) {
    if(p.take("smallint") || p.take("int2"))column.type=data_type::smallint;
    else if(p.take("integer") || p.take("int") || p.take("int4"))column.type=data_type::integer;
    else if(p.take("bigint") || p.take("int8"))column.type=data_type::bigint;
    else if(p.take("float8"))column.type=data_type::floating;
    else if(p.take("float4") || p.take("real"))column.type=data_type::real;
    else if(p.take("float"))column.type=parse_float_precision(p);
    else if(p.take("double")){p.expect("precision");column.type=data_type::floating;}
    else if(p.take("numeric") || p.take("decimal"))column.type=data_type::decimal;
    else if(p.take("boolean") || p.take("bool"))column.type=data_type::boolean;
    else if(p.take("text"))column.type=data_type::text;
    else if(p.keyword("bit") || p.keyword("varbit"))column.type=parse_bit_type(p,column.character_width);
    else if(p.take("oid"))column.type=data_type::oid;
    else if(p.take("name"))column.type=data_type::name_type;
    else if(p.take("money"))column.type=data_type::money;
    else if(p.take("macaddr"))column.type=data_type::macaddr;
    else if(p.take("macaddr8"))column.type=data_type::macaddr8;
    else if(p.take("pg_lsn"))column.type=data_type::pg_lsn;
    else if(p.take("date"))column.type=data_type::date;
    else if(p.take("timestamp")) {
        column.type=data_type::timestamp;
        column.character_width=parse_temporal_precision(p,column.type);
        if(p.take("without")){p.expect("time");p.expect("zone");}
        else if(p.keyword("with"))throw "ctdb SQL: TIMESTAMP WITH TIME ZONE is unsupported";
    } else if(p.take("time")) {
        column.type=data_type::time;
        column.character_width=parse_temporal_precision(p,column.type);
    } else if(p.take("bytea"))column.type=data_type::bytea;
    else if(p.keyword("varchar") || p.keyword("char") || p.keyword("character")) {
        bool varying=p.take("varchar");
        if(!varying){p.advance();varying=p.take("varying");}
        column.type=varying?data_type::varchar:data_type::character;
        column.character_width=parse_character_width(p,column.type,varying?0:1);
    } else if(p.take("smallserial") || p.take("serial2")){column.type=data_type::smallint;column.identity.mode=identity_mode::serial;}
    else if(p.take("serial") || p.take("serial4")){column.type=data_type::integer;column.identity.mode=identity_mode::serial;}
    else if(p.take("bigserial") || p.take("serial8")){column.type=data_type::bigint;column.identity.mode=identity_mode::serial;}
    else throw "ctdb SQL: unsupported column type; use SMALLINT, INTEGER, BIGINT, BOOLEAN or TEXT";
}
constexpr void parse_default_literal(parser& p,default_definition& value) {
    if(value.kind!=default_kind::none)throw "ctdb SQL: repeated DEFAULT";
    if(p.take("null"))value.kind=default_kind::null_value;
    else if(p.keyword("b") || p.keyword("x")) {
        auto const begin=p.current.begin;p.advance();
        if(p.current.kind!=token_kind::string || p.current.begin!=begin+1)throw "ctdb SQL: invalid bit default";
        value.kind=default_kind::text;value.begin=begin;value.size=p.current.begin+p.current.size-begin;p.advance();
    }
    else if(p.current.kind==token_kind::string) {
        value.kind=default_kind::text;value.begin=p.current.begin;value.size=p.current.size;p.advance();
    } else if(p.keyword("true") || p.keyword("false")) {
        value.kind=default_kind::boolean;value.integer=p.keyword("true");p.advance();
    } else if(p.current.kind==token_kind::number || p.current.kind==token_kind::minus || p.current.kind==token_kind::plus) {
        if(p.take(token_kind::plus) && p.current.kind!=token_kind::number)throw "ctdb SQL: expected integer after plus";
        value.kind=default_kind::integer;value.integer=p.integer();
    } else throw "ctdb SQL: DEFAULT requires an integer, boolean or string literal";
}
constexpr void parse_identity_declaration(parser& p,identity_options& identity) {
    if(identity.mode!=identity_mode::none)throw "ctdb SQL: repeated identity declaration";
    if(p.take("always"))identity.mode=identity_mode::always;
    else {p.expect("by");p.expect("default");identity.mode=identity_mode::by_default;}
    p.expect("as");p.expect("identity");
    if(!p.take(token_kind::left_paren))return;
    bool start{},increment{},cache{};
    while(!p.take(token_kind::right_paren)) {
        auto option=[&]() -> std::uint64_t {
            auto const value=p.integer();
            if(value<=0)throw "ctdb SQL: sequences require positive START, INCREMENT and CACHE";
            return static_cast<std::uint64_t>(value);
        };
        if(p.take("start")){if(std::exchange(start,true))throw "ctdb SQL: repeated sequence option";p.take("with");identity.start=option();}
        else if(p.take("increment")){if(std::exchange(increment,true))throw "ctdb SQL: repeated sequence option";p.take("by");identity.increment=option();}
        else if(p.take("cache")){if(std::exchange(cache,true))throw "ctdb SQL: repeated sequence option";identity.cache=option();}
        else throw "ctdb SQL: unsupported sequence option";
    }
}
constexpr void parse_column_options(parser& p,table_definition& table,column_definition& column) {
    for(;;) {
        if(p.take("not")){p.expect("null");if(column.not_null)throw "ctdb SQL: repeated NOT NULL";column.not_null=true;}
        else if(p.take("null")){if(column.explicit_null)throw "ctdb SQL: repeated NULL";column.explicit_null=true;}
        else if(p.take("primary")){p.expect("key");if(column.primary)throw "ctdb SQL: duplicate primary key constraint";column.primary=true;}
        else if(p.take("default"))parse_default_literal(p,column.literal);
        else if(p.take("generated"))parse_identity_declaration(p,column.identity);
        else if(p.keyword("check") || p.keyword("unique") || p.keyword("references") || p.keyword("constraint")) {
            name identifier;if(p.take("constraint"))identifier=p.identifier();
            if(p.keyword("references"))parse_foreign(p,table,identifier,true);
            else if(p.keyword("unique"))parse_unique(p,table,identifier,true);
            else parse_check(p,table,identifier);
        } else break;
    }
}
constexpr void parse_column(parser& p,table_definition& table) {
    if(table.size==max_columns)throw "ctdb SQL: too many columns (limit 64)";
    column_definition column;column.identifier=p.identifier();
    for(std::size_t i=0;i<table.size;++i)
        if(table.columns[i].identifier==column.identifier)throw "ctdb SQL: duplicate column";
    parse_column_type(p,column);
    parse_column_options(p,table,column);
    table.columns[table.size++]=column;
}
constexpr std::size_t resolved_column(table_definition const& table,std::string_view sql,std::size_t offset,char const* error) {
    parser field_parser(sql.substr(offset));
    auto const field=field_parser.identifier();
    auto const columns=std::span(table.columns).first(table.size);
    auto const found=std::ranges::find(columns,field,&column_definition::identifier);
    if(found==columns.end())throw error;
    return static_cast<std::size_t>(found-columns.begin());
}
constexpr void resolve_unique_constraints(table_definition& table,std::string_view sql) {
    for(std::size_t i=0;i<table.unique_count;++i) {
        auto& constraint=table.uniques[i];
        if(!constraint.column_constraint)for(std::size_t j=0;j<constraint.size;++j) {
            auto const index=resolved_column(table,sql,constraint.columns[j],"ctdb SQL: UNIQUE references unknown column");
            if(std::ranges::contains(std::span(constraint.columns).first(j),index))throw "ctdb SQL: repeated UNIQUE column";
            constraint.columns[j]=index;
        }
        if(constraint.identifier.size) {
            for(std::size_t j=0;j<i;++j)if(table.uniques[j].identifier==constraint.identifier)
                throw "ctdb SQL: duplicate constraint name";
            for(auto const& check:std::span(table.checks).first(table.check_count))if(check.identifier==constraint.identifier)
                throw "ctdb SQL: duplicate constraint name";
        }
    }
}
constexpr void resolve_foreign_constraints(table_definition& table,std::string_view sql) {
    for(std::size_t i=0;i<table.foreign_count;++i) {
        auto& constraint=table.foreign_keys[i];
        for(std::size_t j=0;j<constraint.size;++j) {
            if(!constraint.column_constraint)
                constraint.columns[j]=resolved_column(table,sql,constraint.columns[j],"ctdb SQL: foreign key references unknown source column");
            if(std::ranges::contains(std::span(constraint.columns).first(j),constraint.columns[j]))
                throw "ctdb SQL: repeated foreign key column";
            if(constraint.target_size) {
                parser target(sql.substr(constraint.targets[j]));auto const name=target.identifier();
                for(std::size_t k=0;k<j;++k) {
                    parser previous(sql.substr(constraint.targets[k]));
                    if(previous.identifier()==name)throw "ctdb SQL: repeated foreign key target column";
                }
            }
        }
        if(constraint.identifier.size) {
            for(std::size_t j=0;j<i;++j)if(table.foreign_keys[j].identifier==constraint.identifier)
                throw "ctdb SQL: duplicate constraint name";
            for(auto const& unique:std::span(table.uniques).first(table.unique_count))if(unique.identifier==constraint.identifier)
                throw "ctdb SQL: duplicate constraint name";
            for(auto const& check:std::span(table.checks).first(table.check_count))if(check.identifier==constraint.identifier)
                throw "ctdb SQL: duplicate constraint name";
        }
    }
}
constexpr void validate_identity_column(column_definition& column) {
    if(column.identity.mode==identity_mode::none)return;
    if(!integer_type(column.type))throw "ctdb SQL: identity requires an integer column";
    auto const maximum=column.type==data_type::smallint?std::uint64_t(std::numeric_limits<std::int16_t>::max()):
        column.type==data_type::integer?std::uint64_t(std::numeric_limits<std::int32_t>::max()):
        std::uint64_t(std::numeric_limits<std::int64_t>::max());
    if(column.identity.start>maximum || column.identity.increment>maximum)throw "ctdb SQL: sequence option exceeds column range";
    column.not_null=true;
}
constexpr void validate_default_column(column_definition const& column) {
    if(column.literal.kind==default_kind::none)return;
    if(column.type==data_type::bytea && column.literal.kind!=default_kind::null_value)
        throw "ctdb SQL: BYTEA defaults currently require NULL";
    if(column.identity.mode!=identity_mode::none)throw "ctdb SQL: DEFAULT conflicts with identity or SERIAL";
    auto const expected=(bit_data_type(column.type) || column.type==data_type::name_type || column.type==data_type::text || column.type==data_type::character || column.type==data_type::varchar)?default_kind::text:
        column.type==data_type::boolean?default_kind::boolean:default_kind::integer;
    if(column.literal.kind==default_kind::null_value && column.not_null)throw "ctdb SQL: NULL default requires a nullable column";
    if(column.literal.kind!=default_kind::null_value && column.literal.kind!=expected)throw "ctdb SQL: DEFAULT literal type mismatch";
    auto const value=column.literal.integer;
    if((column.type==data_type::smallint && (value<std::numeric_limits<std::int16_t>::min() || value>std::numeric_limits<std::int16_t>::max())) ||
       (column.type==data_type::integer && (value<std::numeric_limits<std::int32_t>::min() || value>std::numeric_limits<std::int32_t>::max())))
        throw "ctdb SQL: DEFAULT integer exceeds column range";
}
constexpr void validate_table_columns(table_definition& table,name table_key) {
    unsigned keys=0;bool found_table_key=false;
    for(std::size_t i=0;i<table.size;++i) {
        auto& column=table.columns[i];
        if(table_key.size && column.identifier==table_key) {
            if(column.primary)throw "ctdb SQL: duplicate primary key constraint";
            column.primary=true;found_table_key=true;
        }
        if(column.primary) {
            ++keys;column.not_null=true;
            if(!integer_type(column.type))throw "ctdb SQL: primary key must be SMALLINT, INTEGER or BIGINT";
        }
        validate_identity_column(column);
        if(column.explicit_null && column.not_null)throw "ctdb SQL: conflicting NULL and NOT NULL constraints";
        validate_default_column(column);
    }
    if(table_key.size && !found_table_key)throw "ctdb SQL: primary key references unknown column";
    if(keys>1)throw "ctdb SQL: at most one single-column primary key is supported";
}
constexpr table_definition parse_table(std::string_view sql) {
    parser p(sql);
    p.expect("create");
    table_definition result;result.temporary=p.take("temp") || p.take("temporary");p.expect("table");
    result.identifier = p.identifier(); p.expect(token_kind::left_paren);
    name table_key;
    for (;;) {
        if(p.keyword("check") || p.keyword("unique") || p.keyword("foreign") || p.keyword("constraint")) {
            name identifier;if(p.take("constraint"))identifier=p.identifier();
            if(p.keyword("foreign"))parse_foreign(p,result,identifier);
            else if(p.keyword("unique"))parse_unique(p,result,identifier);
            else parse_check(p,result,identifier);
        } else if (p.take("primary")) {
            if (table_key.size) throw "ctdb SQL: duplicate primary key constraint";
            p.expect("key"); p.expect(token_kind::left_paren); table_key = p.identifier(); p.expect(token_kind::right_paren);
        } else parse_column(p,result);
        if (!p.take(token_kind::comma)) break;
    }
    p.expect(token_kind::right_paren); p.finish();
    resolve_unique_constraints(result,sql);
    resolve_foreign_constraints(result,sql);
    validate_table_columns(result,table_key);
    return result;
}

enum class aggregate { none, array_agg, string_agg, count, any_value, sum, average, variance_population, variance_sample, stddev_population, stddev_sample, minimum, maximum, boolean_and, boolean_or, bitwise_and, bitwise_or, bitwise_xor };
constexpr bool collection_aggregate(aggregate function) {return function==aggregate::array_agg || function==aggregate::string_agg;}
constexpr bool statistical_aggregate(aggregate function) {
    return function==aggregate::variance_population || function==aggregate::variance_sample ||
        function==aggregate::stddev_population || function==aggregate::stddev_sample;
}
constexpr bool moment_aggregate(aggregate function) {return function==aggregate::average || statistical_aggregate(function) || collection_aggregate(function);}
struct column_ref {
    name qualifier{}, identifier{};
    aggregate function{};
    bool aggregate_star{},aggregate_distinct{};
    std::size_t filter_root = max_boolean_nodes;
    std::size_t expression = max_scalar_nodes;
    std::size_t scope_begin{},scope_end=max_relations;
    std::size_t member_ordinal=max_columns; // Internal star expansion; SQL names may repeat.
    bool join_scope{},unavailable{},ambiguous{}; // Deferred name errors in unused parser nodes.
};
constexpr aggregate aggregate_function(parser const& p) {
    struct entry { std::string_view name; aggregate function; };
    constexpr entry functions[] {
        {"array_agg",aggregate::array_agg},{"string_agg",aggregate::string_agg},
        {"count", aggregate::count}, {"sum", aggregate::sum}, {"avg", aggregate::average},
        {"var_pop", aggregate::variance_population}, {"var_samp", aggregate::variance_sample},
        {"variance", aggregate::variance_sample},
        {"stddev_pop", aggregate::stddev_population}, {"stddev_samp", aggregate::stddev_sample},
        {"stddev", aggregate::stddev_sample},
        {"min", aggregate::minimum}, {"max", aggregate::maximum},
        {"any_value", aggregate::any_value},
        {"bool_and", aggregate::boolean_and}, {"every", aggregate::boolean_and},
        {"bool_or", aggregate::boolean_or},
        {"bit_and", aggregate::bitwise_and}, {"bit_or", aggregate::bitwise_or},
        {"bit_xor", aggregate::bitwise_xor},
    };
    for (auto const& [name, function] : functions)
        if (p.keyword(name)) return function;
    return aggregate::none;
}
struct selection {
    std::size_t expression=max_scalar_nodes;
    column_ref column; name alias{}; bool star{};
    aggregate function{}; bool aggregate_star{};
    std::size_t filter_root = max_boolean_nodes;
};
struct relation_ref { name table{}, alias{}; bool explicit_alias{}; };
enum class comparison { equal, not_equal, less, less_equal, greater, greater_equal, is_null, is_true, is_false, is_unknown, is_distinct, like, ilike, similar, regular };
enum class operand_kind { column, parameter, integer, decimal, boolean, string, default_value, null_value, expression, bits };
struct operand {
    operand_kind kind{};
    column_ref column{};
    std::size_t parameter{}, begin{}, size{};
    std::int64_t integer{};
};
struct inferred_name {name identifier{}; unsigned strength{};};
struct scalar_node {
    scalar_kind kind{};
    operand value{};
    ctdb::detail::float_operation float_op{};
    data_type cast_type=data_type::integer;
    std::size_t cast_width{}; // CAST/input typmod only.
    truncation_field truncation{};
    extraction_field extraction{};
    quote_style quoting{};
    ctdb::detail::string_function function{};
    ctdb::detail::integer_operation operation{};
    std::size_t first=max_scalar_nodes,second=max_scalar_nodes,condition=max_boolean_nodes,third=max_scalar_nodes,fourth=max_scalar_nodes;
    inferred_name label{};
    bool pagination{},variadic{},array_cast{},array_null{};
    constexpr auto children() const {return std::array{first,second,third,fourth};}
};
struct predicate { column_ref left; comparison op{}; operand right; bool having{}, scalar_condition{}, c_collation{}, has_escape{}; operand escape{}; bool pagination{}; };
constexpr bool dynamic_escape(predicate const& p) {return p.has_escape && p.escape.kind==operand_kind::expression;}
enum class boolean_kind { comparison, conjunction, disjunction, negation, constant, scalar };
struct boolean_node { boolean_kind kind{}; std::size_t left{}, right{}; bool having{}, scalar_condition{}; };
struct ordering { column_ref column; std::size_t ordinal{}; bool descending{}, nulls_first{}, c_collation{}; };
struct row_count {
    bool specified{}, parameter{}, all{};
    std::size_t parameter_index{};
    std::int64_t value{};
    std::size_t expression=max_scalar_nodes;
    constexpr bool dynamic() const {return parameter || expression!=max_scalar_nodes;}
};
enum class join_kind { inner, left, right, full };
struct source_alias {
    name identifier;
    std::size_t begin{},count{},previous=2*max_relations;
};
struct join_node {
    std::size_t first{},last{},left{},right{},predicate=max_boolean_nodes;
    join_kind kind{};
    bool natural{};
    std::size_t using_begin{},using_count{};
    std::size_t alias=2*max_relations;
    constexpr bool leaf() const {return last==first+1;}
};
struct select_statement {
    std::array<std::size_t,max_scalar_nodes> values_cells{};
    std::size_t values_rows{},values_columns{};
    name values_alias{};
    std::array<name,max_columns> values_names{};
    std::array<std::size_t,max_columns> values_expressions{};
    std::size_t values_begin{},values_end{},values_conditions_begin{},values_conditions_end{};

    std::array<scalar_node,max_scalar_nodes> scalars{};
    std::size_t scalar_count{};
    std::array<selection, max_columns> selections{};
    std::size_t selection_count{};
    bool distinct{};
    std::array<ordering,max_ordering> distinct_columns{};
    std::size_t distinct_count{};
    join_kind join{};
    bool natural_join{};
    std::array<name,max_columns> using_columns{};
    std::size_t using_count{};
    std::array<relation_ref, max_relations> relations{};
    std::array<join_node,2*max_relations-1> joins{};
    std::size_t join_count{},join_tree{};
    std::array<source_alias,2*max_relations> source_aliases{};
    std::array<name,max_columns> source_column_names{};
    std::size_t source_alias_count{},source_column_count{};
    std::array<bool,max_relations> nullable_relations{};
    std::size_t relation_count{};
    std::size_t join_root=max_boolean_nodes;
    std::array<predicate, max_predicates> conditions{};
    std::size_t condition_count{};
    std::array<boolean_node, max_boolean_nodes> boolean_nodes{};
    std::size_t boolean_count{}, where_root = max_boolean_nodes, having_root = max_boolean_nodes;
    bool parsing_having{},parsing_scalar{},empty_grouping{};
    bool expanded_grouping{},distinct_grouping{};
    grouping_sets groups{};
    std::array<ordering, max_columns> grouping_columns{};
    std::size_t grouping_count{};
    std::array<ordering, max_ordering> ordering_columns{};
    std::size_t ordering_count{};
    row_count limit{.all = true}, offset{};
    bool with_ties{};
};
constexpr bool null_extended(select_statement const& s,std::size_t relation) {
    if(s.relation_count>2)return s.nullable_relations[relation];
    return s.join==join_kind::full || (relation==0?s.join==join_kind::right:s.join==join_kind::left);
}
constexpr bool parse_collation(parser& p) {
    if (!p.take("collate")) return false;
    auto const collation = p.identifier();
    if (collation.view() != "C" && collation.view() != "POSIX")
        throw "ctdb SQL: only C/POSIX collations are supported";
    return true;
}
constexpr column_ref parse_column(parser& p) {
    column_ref result; result.identifier = p.identifier();
    if (p.take(token_kind::dot)) { result.qualifier = result.identifier; result.identifier = p.identifier(true); }
    return result;
}
constexpr std::size_t parse_or(parser&, select_statement&, unsigned);
constexpr std::size_t parse_scalar(parser&,select_statement&,unsigned=0);
constexpr std::size_t parse_arithmetic(parser&,select_statement&,unsigned);
constexpr std::size_t parse_sum(parser&,select_statement&,unsigned);
constexpr std::size_t append_scalar(select_statement&,scalar_node);
constexpr operand scalar_operand(select_statement const& statement,std::size_t index) {
    auto const& node=statement.scalars[index];
    if(node.kind==scalar_kind::leaf && node.value.kind!=operand_kind::decimal)return node.value;
    return {.kind=operand_kind::expression,.begin=index};
}
constexpr column_ref scalar_reference(select_statement const& statement,std::size_t index) {
    auto const value=scalar_operand(statement,index);
    if(value.kind==operand_kind::column)return value.column;
    return {.expression=index};
}
constexpr column_ref parse_aggregate(parser& p, select_statement& statement) {
    column_ref result;
    result.function = aggregate_function(p);
    p.advance(); p.expect(token_kind::left_paren);
    result.aggregate_distinct=p.take("distinct");
    if(!result.aggregate_distinct)(void)p.take("all");
    if (p.take(token_kind::star)) {
        if(result.aggregate_distinct)throw "ctdb SQL: DISTINCT requires an aggregate argument";
        if (result.function != aggregate::count) throw "ctdb SQL: only COUNT accepts star";
        result.aggregate_star = true;
    } else {
        auto const index=parse_scalar(p,statement);
        auto const column=scalar_reference(statement,index);
        result.qualifier=column.qualifier;result.identifier=column.identifier;result.expression=column.expression;
        if(result.function==aggregate::string_agg) {
            p.expect(token_kind::comma);auto const separator=parse_scalar(p,statement);
            result.expression=append_scalar(statement,{.kind=scalar_kind::string_agg_arguments,.first=index,.second=separator});
        }
    }
    if(collection_aggregate(result.function) && result.aggregate_distinct)throw "ctdb SQL: DISTINCT collection aggregates are unsupported";
    p.expect(token_kind::right_paren);
    if (p.take("filter")) {
        p.expect(token_kind::left_paren); p.expect("where");
        bool const having = statement.parsing_having;
        statement.parsing_having = false;
        result.filter_root = parse_or(p, statement, 0);
        statement.parsing_having = having;
        p.expect(token_kind::right_paren);
    }
    return result;
}
constexpr column_ref parse_reference(parser& p, select_statement* statement) {
    auto next = p; next.advance();
    if (statement && statement->parsing_having && next.current.kind == token_kind::left_paren &&
        aggregate_function(p) != aggregate::none)
        return parse_aggregate(p, *statement);
    return parse_column(p);
}
constexpr name parse_source_alias_name(parser& p) {
    if (p.take("as")) return p.identifier();
    else if (p.current.kind == token_kind::quoted_identifier ||
        (p.current.kind == token_kind::identifier && !p.keyword("where") && !p.keyword("join") &&
         !p.keyword("inner") && !p.keyword("on") && !p.keyword("order") && !p.keyword("group") &&
         !p.keyword("limit") && !p.keyword("fetch") && !p.keyword("left") && !p.keyword("right") && !p.keyword("full") &&
         !p.keyword("cross") && !p.keyword("natural") && !p.keyword("using") && !p.keyword("having") && !p.keyword("offset") && !p.keyword("returning") && !p.keyword("union") && !p.keyword("intersect") && !p.keyword("except"))) return p.identifier();
    return {};
}
constexpr relation_ref parse_relation(parser& p) {
    relation_ref result; result.table = p.identifier(); result.alias = result.table;
    if(auto alias=parse_source_alias_name(p);alias.size){result.alias=alias;result.explicit_alias=true;}
    return result;
}
constexpr operand parse_operand(parser& p, select_statement* statement = nullptr) {
    operand result;
    auto literal=p;literal.advance();
    if((p.keyword("b") || p.keyword("x")) && literal.current.kind==token_kind::string && literal.current.begin==p.current.begin+1) {
        result.kind=operand_kind::bits;result.integer=p.keyword("x");result.begin=p.current.begin;
        result.size=literal.current.begin+literal.current.size-result.begin;literal.advance();p=literal;
    } else if (p.current.kind == token_kind::parameter) {
        auto index = unsigned_number(p.source.substr(p.current.begin + 1, p.current.size - 1));
        if (!index || index > max_parameters) throw "ctdb SQL: parameter must be $1..$32";
        result.kind = operand_kind::parameter; result.parameter = index - 1; p.advance();
    } else if(p.current.kind==token_kind::decimal) {
        result.kind=operand_kind::decimal;result.begin=p.current.begin;result.size=p.current.size;p.advance();
    } else if (p.current.kind == token_kind::number || p.current.kind == token_kind::minus) {
        // PostgreSQL assigns integral-looking constants beyond BIGINT to
        // NUMERIC. Structural counts/defaults still use parser::integer().
        auto number=p;
        bool const negative=number.take(token_kind::minus);
        if(number.current.kind!=token_kind::number)throw "ctdb SQL: expected integer literal";
        auto const text=p.source.substr(number.current.begin,number.current.size);
        auto const integer=literal_integer(text,negative);
        if(integer) {result.kind=operand_kind::integer;result.integer=*integer;}
        else {
            result.kind=operand_kind::decimal;result.begin=p.current.begin;
            result.size=number.current.begin+number.current.size-result.begin;
        }
        number.advance();p=number;
    } else if (p.keyword("true") || p.keyword("false")) {
        result.kind = operand_kind::boolean; result.integer = p.keyword("true"); p.advance();
    } else if (p.current.kind == token_kind::string) {
        result.kind = operand_kind::string;
        result.begin = p.current.begin; result.size = p.current.size; p.advance();
    } else if (p.take("null")) result.kind=operand_kind::null_value;
    else { result.kind = operand_kind::column; result.column = parse_reference(p, statement); }
    return result;
}
constexpr comparison comparison_operator(parser& p) {
    auto const kind=p.current.kind;
    comparison op;
    switch(kind) {
    case token_kind::equal:op=comparison::equal;break;
    case token_kind::not_equal:op=comparison::not_equal;break;
    case token_kind::less:op=comparison::less;break;
    case token_kind::less_equal:op=comparison::less_equal;break;
    case token_kind::greater:op=comparison::greater;break;
    case token_kind::greater_equal:op=comparison::greater_equal;break;
    default:throw "ctdb SQL: unsupported comparison operator";
    }
    p.advance();return op;
}
constexpr predicate parse_comparison(parser& p, column_ref left, select_statement* statement = nullptr) {
    predicate result; result.left = left;
    result.op = comparison_operator(p);
    result.right = parse_operand(p, statement);
    return result;
}
constexpr predicate parse_predicate(parser& p) {
    auto left = parse_column(p);
    return parse_comparison(p, left);
}
constexpr std::size_t append_boolean(select_statement& statement, boolean_node node) {
    if (statement.boolean_count == max_boolean_nodes) throw "ctdb SQL: boolean expression exceeds 128 nodes";
    statement.boolean_nodes[statement.boolean_count] = node;
    return statement.boolean_count++;
}
// Recognize only a constructor, not ordinary parentheses around an expression.
// Nested commas belong to their own calls/constructors.
constexpr bool scan_row_constructor(parser& p,unsigned depth=0) {
    if(depth>=64)throw "ctdb SQL: row nesting exceeds 64 levels";
    auto probe=p;
    bool const explicit_row=probe.take("row");
    if(!probe.take(token_kind::left_paren))return false;
    // Extra parentheses around a constructor preserve its row shape. A grouped
    // comparison such as ((a,b)=(c,d)) must still use scalar boolean parsing.
    auto inner=probe;
    if(!explicit_row && scan_row_constructor(inner,depth+1) && inner.take(token_kind::right_paren)) {
        p=inner;return true;
    }
    unsigned nesting{};bool comma=false;
    while(probe.current.kind!=token_kind::end) {
        if(probe.current.kind==token_kind::comma && !nesting)comma=true;
        if(probe.current.kind==token_kind::right_paren) {
            if(!nesting) {
                if(!explicit_row && !comma)return false;
                probe.advance();p=probe;return true;
            }
            --nesting;
        } else if(probe.current.kind==token_kind::left_paren || probe.current.kind==token_kind::left_bracket)++nesting;
        else if(probe.current.kind==token_kind::right_bracket && nesting)--nesting;
        probe.advance();
    }
    return false;
}
constexpr bool row_constructor(parser p) {return scan_row_constructor(p);}
struct row_operand {
    struct field {std::size_t expression{};bool c_collation{};};
    std::array<field,max_columns> fields{};
    std::size_t size{};
};
constexpr row_operand parse_row_operand(parser& p,select_statement& statement,unsigned depth) {
    if(!row_constructor(p))throw "ctdb SQL: row predicate requires row constructors";
    bool const explicit_row=p.take("row");p.expect(token_kind::left_paren);
    auto inner=p;
    if(!explicit_row && scan_row_constructor(inner) && inner.take(token_kind::right_paren)) {
        auto const row=parse_row_operand(p,statement,depth+1);p.expect(token_kind::right_paren);return row;
    }
    row_operand row;
    if(!p.take(token_kind::right_paren)) {
        do {
            if(row.size==max_columns)throw "ctdb SQL: row constructor exceeds 64 fields";
            auto const expression=parse_scalar(p,statement,depth+1);
            row.fields[row.size++]={expression,parse_collation(p)};
        } while(p.take(token_kind::comma));
        p.expect(token_kind::right_paren);
    }
    return row;
}
constexpr std::size_t append_predicate(select_statement& statement,predicate pred) {
    if(statement.condition_count==max_predicates)throw "ctdb SQL: too many predicates (limit 32)";
    auto const index=statement.condition_count++;
    pred.having=statement.parsing_having;pred.scalar_condition=statement.parsing_scalar;
    statement.conditions[index]=pred;
    return append_boolean(statement,{boolean_kind::comparison,index});
}
constexpr std::size_t compare_rows(select_statement& statement,row_operand const& left,row_operand const& right,comparison op) {
    if(left.size!=right.size)throw "ctdb SQL: row comparison arity mismatch";
    if(!left.size) {
        if(op==comparison::is_distinct)return append_boolean(statement,{boolean_kind::constant,0});
        throw "ctdb SQL: cannot compare rows of zero length";
    }
    auto pair=[&](std::size_t i,comparison operation) {
        auto const a=left.fields[i],b=right.fields[i];
        return append_predicate(statement,{.left=scalar_reference(statement,a.expression),.op=operation,
            .right=scalar_operand(statement,b.expression),.c_collation=a.c_collation || b.c_collation});
    };
    if(op==comparison::equal || op==comparison::not_equal || op==comparison::is_distinct) {
        auto const distinct=op==comparison::is_distinct;
        auto root=pair(0,distinct?comparison::is_distinct:comparison::equal);
        for(std::size_t i=1;i<left.size;++i)
            root=append_boolean(statement,{distinct?boolean_kind::disjunction:boolean_kind::conjunction,root,pair(i,distinct?comparison::is_distinct:comparison::equal)});
        return op==comparison::not_equal?append_boolean(statement,{boolean_kind::negation,root}):root;
    }
    // CASE WHEN a=b THEN next_pair ELSE a<b END stops at an unequal OR NULL
    // pair. AND/OR expansion alone would evaluate later pairs after a NULL.
    auto root=pair(left.size-1,op);
    auto const strict=op==comparison::less_equal?comparison::less:op==comparison::greater_equal?comparison::greater:op;
    for(std::size_t i=left.size-1;i--;) {
        auto const equal=pair(i,comparison::equal),order=pair(i,strict);
        auto const next=append_scalar(statement,{.kind=scalar_kind::boolean_value,.condition=root});
        auto const otherwise=append_scalar(statement,{.kind=scalar_kind::boolean_value,.condition=order});
        auto const choice=append_scalar(statement,{.kind=scalar_kind::conditional,.first=next,.second=otherwise,.condition=equal});
        root=append_boolean(statement,{boolean_kind::scalar,choice,0,statement.parsing_having,statement.parsing_scalar});
    }
    return root;
}
// Return the field-wise negation flag, leaving other IS predicates untouched.
constexpr std::optional<bool> parse_null_test(parser& p) {
    if(p.take("isnull"))return false;
    if(p.take("notnull"))return true;
    auto probe=p;
    if(!probe.take("is"))return std::nullopt;
    bool const negated=probe.take("not");
    if(!probe.take("null"))return std::nullopt;
    p=probe;return negated;
}
constexpr std::size_t row_null_test(select_statement& statement,row_operand const& row,bool negated) {
    if(!row.size)return append_boolean(statement,{boolean_kind::constant,1});
    // Like PostgreSQL's RowExpr simplification, combine scalar NULL tests.
    // IS NOT NULL requires all fields nonnull, not NOT(all fields NULL).
    auto field_null=[&](row_operand::field field) {
        auto const root=append_predicate(statement,{.left=scalar_reference(statement,field.expression),.op=comparison::is_null,.right={},.c_collation=field.c_collation});
        return negated?append_boolean(statement,{boolean_kind::negation,root}):root;
    };
    auto root=field_null(row.fields[0]);
    for(auto const field:std::span(row.fields).subspan(1,row.size-1))
        root=append_boolean(statement,{boolean_kind::conjunction,root,field_null(field)});
    return root;
}
constexpr std::size_t row_in_list(parser& p,select_statement& statement,row_operand const& left,unsigned depth) {
    p.expect(token_kind::left_paren);
    auto root=compare_rows(statement,left,parse_row_operand(p,statement,depth),comparison::equal);
    while(p.take(token_kind::comma)) {
        auto const next=compare_rows(statement,left,parse_row_operand(p,statement,depth),comparison::equal);
        root=append_boolean(statement,{boolean_kind::disjunction,root,next});
    }
    p.expect(token_kind::right_paren);
    return root;
}
constexpr std::size_t row_interval(select_statement& statement,row_operand const& value,row_operand const& low,row_operand const& high) {
    auto const first=compare_rows(statement,value,low,comparison::greater_equal);
    auto const last=compare_rows(statement,value,high,comparison::less_equal);
    return append_boolean(statement,{boolean_kind::conjunction,first,last});
}
constexpr std::size_t row_between(parser& p,select_statement& statement,row_operand const& left,unsigned depth) {
    bool const symmetric=p.take("symmetric");
    if(!symmetric)(void)p.take("asymmetric");
    auto const lower=parse_row_operand(p,statement,depth);p.expect("and");
    auto const upper=parse_row_operand(p,statement,depth);
    auto root=row_interval(statement,left,lower,upper);
    if(symmetric)root=append_boolean(statement,{boolean_kind::disjunction,root,row_interval(statement,left,upper,lower)});
    return root;
}
constexpr std::size_t parse_row_predicate(parser& p,select_statement& statement,unsigned depth) {
    auto const left=parse_row_operand(p,statement,depth);
    if(auto const negated=parse_null_test(p))return row_null_test(statement,left,*negated);
    if(p.take("is")) {
        bool const negated=p.take("not");p.expect("distinct");p.expect("from");
        auto const root=compare_rows(statement,left,parse_row_operand(p,statement,depth),comparison::is_distinct);
        return negated?append_boolean(statement,{boolean_kind::negation,root}):root;
    }
    bool const negated=p.take("not");
    if(p.take("in")) {
        auto const root=row_in_list(p,statement,left,depth);
        return negated?append_boolean(statement,{boolean_kind::negation,root}):root;
    }
    if(p.take("between")) {
        auto const root=row_between(p,statement,left,depth);
        return negated?append_boolean(statement,{boolean_kind::negation,root}):root;
    }
    if(negated)throw "ctdb SQL: row NOT requires IN or BETWEEN";
    auto const op=comparison_operator(p);
    return compare_rows(statement,left,parse_row_operand(p,statement,depth),op);
}
struct scalar_predicate_target {
    column_ref column;
    bool c_collation;
};
constexpr std::size_t append_scalar_predicate(select_statement& statement,scalar_predicate_target target,predicate pred) {
    pred.c_collation=target.c_collation;
    return append_predicate(statement,pred);
}
constexpr std::size_t parse_like_predicate(parser& p,select_statement& statement,scalar_predicate_target target,unsigned depth) {
    auto const op=p.take("similar")?(p.expect("to"),comparison::similar):p.take("like")?comparison::like:(p.expect("ilike"),comparison::ilike);
    predicate pred{target.column,op,scalar_operand(statement,parse_arithmetic(p,statement,depth+1))};
    if(p.take("escape")) {
        auto const expression=parse_arithmetic(p,statement,depth+1);
        pred.has_escape=true;pred.escape=scalar_operand(statement,expression);
        if(pred.escape.kind!=operand_kind::string)pred.escape={.kind=operand_kind::expression,.begin=expression};
    }
    return append_scalar_predicate(statement,target,pred);
}
constexpr std::size_t parse_scalar_in_list(parser& p,select_statement& statement,scalar_predicate_target target,unsigned depth) {
    p.expect(token_kind::left_paren);
    auto root=append_scalar_predicate(statement,target,{target.column,comparison::equal,scalar_operand(statement,parse_arithmetic(p,statement,depth+1))});
    while(p.take(token_kind::comma)) {
        auto const next=append_scalar_predicate(statement,target,{target.column,comparison::equal,scalar_operand(statement,parse_arithmetic(p,statement,depth+1))});
        root=append_boolean(statement,{boolean_kind::disjunction,root,next});
    }
    p.expect(token_kind::right_paren);
    return root;
}
constexpr std::size_t scalar_interval(select_statement& statement,scalar_predicate_target target,operand low,operand high) {
    auto const first=append_scalar_predicate(statement,target,{target.column,comparison::greater_equal,low});
    auto const last=append_scalar_predicate(statement,target,{target.column,comparison::less_equal,high});
    return append_boolean(statement,{boolean_kind::conjunction,first,last});
}
constexpr std::size_t parse_scalar_between(parser& p,select_statement& statement,scalar_predicate_target target,unsigned depth) {
    bool const symmetric=p.take("symmetric");
    if(!symmetric)(void)p.take("asymmetric");
    auto const lower=scalar_operand(statement,parse_arithmetic(p,statement,depth+1));
    p.expect("and");
    auto const upper=scalar_operand(statement,parse_arithmetic(p,statement,depth+1));
    auto root=scalar_interval(statement,target,lower,upper);
    if(symmetric)root=append_boolean(statement,{boolean_kind::disjunction,root,scalar_interval(statement,target,upper,lower)});
    return root;
}
constexpr std::size_t parse_not(parser& p, select_statement& statement, unsigned depth) {
    if (depth >= 64) throw "ctdb SQL: boolean nesting exceeds 64 levels";
    if (p.take("not")) {
        auto child = parse_not(p, statement, depth + 1);
        return append_boolean(statement, {boolean_kind::negation, child});
    }
    if(row_constructor(p))return parse_row_predicate(p,statement,depth+1);
    auto const left=parse_arithmetic(p,statement,depth+1);
    auto const column=scalar_reference(statement,left);
    auto const before_collation=p;
    scalar_predicate_target const target{column,parse_collation(p)};
    if(auto const negated=parse_null_test(p)) {
        auto const root=append_scalar_predicate(statement,target,{column,comparison::is_null,{}});
        return *negated?append_boolean(statement,{boolean_kind::negation,root}):root;
    }
    if (p.take("is")) {
        bool const negated = p.take("not");
        if (p.take("distinct")) {
            p.expect("from");
            auto root=append_scalar_predicate(statement,target,{column,comparison::is_distinct,scalar_operand(statement,parse_arithmetic(p,statement,depth+1))});
            return negated ? append_boolean(statement,{boolean_kind::negation,root}) : root;
        }
        comparison op;
        if (p.take("unknown")) op = comparison::is_unknown;
        else if (p.take("true")) op = comparison::is_true;
        else if (p.take("false")) op = comparison::is_false;
        else throw "ctdb SQL: IS requires NULL, UNKNOWN, TRUE or FALSE";
        auto root = append_scalar_predicate(statement,target,{column,op,{}});
        return negated ? append_boolean(statement, {boolean_kind::negation, root}) : root;
    }
    bool negated = p.take("not");
    std::size_t root{};
    if(p.keyword("like") || p.keyword("ilike") || p.keyword("similar"))root=parse_like_predicate(p,statement,target,depth);
    else if(p.take("in"))root=parse_scalar_in_list(p,statement,target,depth);
    else if(p.take("between"))root=parse_scalar_between(p,statement,target,depth);
    else {
        if (negated) throw "ctdb SQL: expected IN, BETWEEN, LIKE or ILIKE after NOT";
        auto const kind=p.current.kind;
        if(kind!=token_kind::equal && kind!=token_kind::not_equal && kind!=token_kind::less && kind!=token_kind::less_equal && kind!=token_kind::greater && kind!=token_kind::greater_equal)
            {if(target.c_collation)p=before_collation;return append_boolean(statement,{boolean_kind::scalar,left,0,statement.parsing_having,statement.parsing_scalar});}
        auto const op=comparison_operator(p);
        return append_scalar_predicate(statement,target,{column,op,scalar_operand(statement,parse_arithmetic(p,statement,depth+1))});
    }
    return negated ? append_boolean(statement, {boolean_kind::negation, root}) : root;
}
constexpr std::size_t parse_and(parser& p, select_statement& statement, unsigned depth) {
    auto left = parse_not(p, statement, depth);
    while (p.take("and")) {
        auto right = parse_not(p, statement, depth);
        left = append_boolean(statement, {boolean_kind::conjunction, left, right});
    }
    return left;
}
constexpr std::size_t parse_or(parser& p, select_statement& statement, unsigned depth) {
    auto left = parse_and(p, statement, depth);
    while (p.take("or")) {
        auto right = parse_and(p, statement, depth);
        left = append_boolean(statement, {boolean_kind::disjunction, left, right});
    }
    return left;
}
constexpr std::size_t append_scalar(select_statement& statement,scalar_node node) {
    if((node.kind==scalar_kind::date_trunc)!=(node.truncation!=truncation_field::none) ||
       (node.kind==scalar_kind::temporal_part)!=(node.extraction!=extraction_field::none) ||
       (node.kind==scalar_kind::quote_text)!=(node.quoting!=quote_style::none))
        throw "ctdb SQL: scalar operation payload does not match kind";
    if(statement.scalar_count==max_scalar_nodes) throw "ctdb SQL: scalar expression exceeds 128 nodes";
    statement.scalars[statement.scalar_count]=node;
    return statement.scalar_count++;
}
constexpr bool conditional_scalar(parser const& p) {
    if(p.keyword("case"))return true;
    auto next=p;next.advance();
    return (p.keyword("coalesce") || p.keyword("nullif") || p.keyword("greatest") || p.keyword("least")) && next.current.kind==token_kind::left_paren;
}
constexpr std::string decode_string(std::string_view,std::size_t,std::size_t);
constexpr data_type parse_cast_type(parser& p,std::size_t& width,bool unbounded_character=false) {
    if(p.current.kind==token_kind::quoted_identifier && p.current.identifier.view()=="char") {p.advance();return data_type::internal_char;}
    if(p.keyword("bit") || p.keyword("varbit"))return parse_bit_type(p,width);
    if(p.take("int2vector"))return data_type::int2vector;
    if(p.take("oidvector"))return data_type::oidvector;
    if(p.take("oid"))return data_type::oid;
    if(p.take("name"))return data_type::name_type;
    if(p.take("money"))return data_type::money;
    if(p.take("macaddr"))return data_type::macaddr;
    if(p.take("macaddr8"))return data_type::macaddr8;
    if(p.take("pg_lsn"))return data_type::pg_lsn;
    if(p.take("numeric") || p.take("decimal"))return data_type::decimal;
    if(p.take("float8"))return data_type::floating;
    if(p.take("float4") || p.take("real"))return data_type::real;
    if(p.take("float"))return parse_float_precision(p);
    if(p.take("date"))return data_type::date;
    if(p.take("timestamp")) {
        if(p.take(token_kind::left_paren)) {
            auto const precision=p.integer();
            if(precision<0 || precision>6)throw "ctdb SQL: TIMESTAMP precision must be 0..6";
            width=static_cast<std::size_t>(precision)+1;
            p.expect(token_kind::right_paren);
        }
        if(p.take("without")) {p.expect("time");p.expect("zone");}
        else if(p.keyword("with"))throw "ctdb SQL: TIMESTAMP WITH TIME ZONE is unsupported";
        return data_type::timestamp;
    }
    if(p.take("time")) {
        if(p.take(token_kind::left_paren)) {
            auto const precision=p.integer();
            if(precision<0 || precision>6)throw "ctdb SQL: TIME precision must be 0..6";
            width=static_cast<std::size_t>(precision)+1;
            p.expect(token_kind::right_paren);
        }
        return data_type::time;
    }
    if(p.take("double")) {p.expect("precision");return data_type::floating;}
    if(p.take("smallint") || p.take("int2"))return data_type::smallint;
    if(p.take("integer") || p.take("int") || p.take("int4"))return data_type::integer;
    if(p.take("bigint") || p.take("int8"))return data_type::bigint;
    if(p.take("boolean") || p.take("bool"))return data_type::boolean;
    if(p.take("text"))return data_type::text;
    if(p.keyword("varchar") || p.keyword("character") || p.keyword("char")) {
        bool varying=p.take("varchar");
        if(!varying) {p.advance();varying=p.take("varying");}
        auto const type=varying?data_type::varchar:data_type::character;
        width=parse_character_width(p,type,varying || unbounded_character?0:1);
        return type;
    }
    throw "ctdb SQL: cast target must be SMALLINT, INTEGER, BIGINT, BOOLEAN or TEXT";
}
constexpr std::size_t parse_primary(parser&,select_statement&,unsigned);
template<std::size_t Arity> requires(Arity>0 && Arity<=4)
constexpr std::size_t parse_fixed_call(parser& p,select_statement& statement,unsigned depth,scalar_node node) {
    p.expect(token_kind::left_paren);
    std::array<std::size_t,4> args{max_scalar_nodes,max_scalar_nodes,max_scalar_nodes,max_scalar_nodes};
    for(std::size_t i=0;i<Arity;++i) {
        if(i)p.expect(token_kind::comma);
        args[i]=parse_scalar(p,statement,depth+1);
    }
    p.expect(token_kind::right_paren);
    node.first=args[0];node.second=args[1];node.third=args[2];node.fourth=args[3];
    return append_scalar(statement,node);
}
constexpr std::size_t parse_case_expression(parser& p,select_statement& statement,unsigned depth) {
    std::array<std::size_t,max_scalar_nodes> conditions{},values{};std::size_t count{};
    auto const input=p.keyword("when")?max_scalar_nodes:parse_scalar(p,statement,depth+1);
    do {
        if(count==max_scalar_nodes) throw "ctdb SQL: too many CASE branches";
        p.expect("when");auto const previous=statement.parsing_scalar;statement.parsing_scalar=true;
        conditions[count]=input==max_scalar_nodes?parse_or(p,statement,0):parse_scalar(p,statement,depth+1);
        statement.parsing_scalar=previous;p.expect("then");
        values[count++]=parse_scalar(p,statement,depth+1);
    } while(p.keyword("when"));
    auto result=p.take("else") ? parse_scalar(p,statement,depth+1)
        : append_scalar(statement,{.value={.kind=operand_kind::null_value}});
    p.expect("end");
    auto label=statement.scalars[result].label;
    if(label.strength<2)label={make_name("case"),1};
    while(count) {
        --count;
        result=input==max_scalar_nodes
            ?append_scalar(statement,{.kind=scalar_kind::conditional,.first=values[count],.second=result,.condition=conditions[count]})
            :append_scalar(statement,{.kind=scalar_kind::case_branch,.first=values[count],.second=result,.third=conditions[count]});
    }
    if(input!=max_scalar_nodes)result=append_scalar(statement,{.kind=scalar_kind::simple_case,.first=input,.second=result});
    statement.scalars[result].label=label;return result;
}
struct string_arguments {
    std::size_t first{},second=max_scalar_nodes,third=max_scalar_nodes,fourth=max_scalar_nodes;
    bool pattern{};
};
constexpr bool constant_repeat_arguments(select_statement const& statement,string_arguments args) {
    auto const first=statement.scalars[args.first];auto second=statement.scalars[args.second];
    if(second.kind==scalar_kind::negate || second.kind==scalar_kind::positive)second=statement.scalars[second.first];
    return first.kind==scalar_kind::leaf && (first.value.kind==operand_kind::string || first.value.kind==operand_kind::null_value) &&
        second.kind==scalar_kind::leaf && (second.value.kind==operand_kind::integer || second.value.kind==operand_kind::null_value);
}
constexpr string_arguments parse_overlay_arguments(parser& p,select_statement& statement,unsigned depth) {
    string_arguments args{.first=parse_scalar(p,statement,depth+1)};
    p.expect("placing");args.second=parse_scalar(p,statement,depth+1);
    p.expect("from");args.third=parse_scalar(p,statement,depth+1);
    if(p.take("for"))args.fourth=parse_scalar(p,statement,depth+1);
    return args;
}
constexpr string_arguments parse_trim_arguments(parser& p,select_statement& statement,unsigned depth,ctdb::detail::string_function& function) {
    string_arguments args;
    bool const direction=p.keyword("leading") || p.keyword("trailing") || p.keyword("both");
    if(p.take("leading"))function=ctdb::detail::string_function::ltrim;
    else if(p.take("trailing"))function=ctdb::detail::string_function::rtrim;
    else (void)p.take("both");
    if(p.take("from"))args.first=parse_scalar(p,statement,depth+1);
    else {
        args.first=parse_scalar(p,statement,depth+1);
        if(p.take("from")) {args.second=args.first;args.first=parse_scalar(p,statement,depth+1);}
        else {
            if(direction)throw "ctdb SQL: directional TRIM requires FROM";
            if(p.take(token_kind::comma))args.second=parse_scalar(p,statement,depth+1);
        }
    }
    return args;
}
constexpr string_arguments parse_substring_arguments(parser& p,select_statement& statement,unsigned depth,bool standard) {
    string_arguments args{.first=parse_arithmetic(p,statement,depth+1)};
    if(standard && p.take("similar")) {
        args.pattern=true;args.second=parse_arithmetic(p,statement,depth+1);
        p.expect("escape");args.third=parse_scalar(p,statement,depth+1);
    } else if(standard && p.take("from")) {
        args.second=parse_scalar(p,statement,depth+1);
        if(p.take("for"))args.third=parse_scalar(p,statement,depth+1);
    } else if(standard && p.take("for")) {
        args.third=parse_scalar(p,statement,depth+1);
        args.second=p.take("from")?parse_scalar(p,statement,depth+1)
            :append_scalar(statement,{.value={.kind=operand_kind::integer,.integer=1}});
    } else {
        p.expect(token_kind::comma);args.second=parse_scalar(p,statement,depth+1);
        if(p.take(token_kind::comma))args.third=parse_scalar(p,statement,depth+1);
    }
    return args;
}
constexpr string_arguments parse_position_arguments(parser& p,select_statement& statement,unsigned depth) {
    string_arguments args;
    args.second=parse_arithmetic(p,statement,depth+1);p.expect("in");
    args.first=parse_scalar(p,statement,depth+1);
    return args;
}
constexpr string_arguments parse_regular_string_arguments(parser& p,select_statement& statement,unsigned depth,ctdb::detail::string_function function) {
    string_arguments args{.first=parse_scalar(p,statement,depth+1)};
    if(function==ctdb::detail::string_function::split_part || function==ctdb::detail::string_function::replace || function==ctdb::detail::string_function::translate) {
        p.expect(token_kind::comma);args.second=parse_scalar(p,statement,depth+1);
        p.expect(token_kind::comma);args.third=parse_scalar(p,statement,depth+1);
    } else if(ctdb::detail::string_slice(function) || function==ctdb::detail::string_function::strpos || ctdb::detail::string_predicate(function) ||
        function==ctdb::detail::string_function::repeat || ctdb::detail::string_padding(function)) {
        p.expect(token_kind::comma);args.second=parse_scalar(p,statement,depth+1);
        if(ctdb::detail::string_padding(function) && p.take(token_kind::comma))args.third=parse_scalar(p,statement,depth+1);
    } else if(ctdb::detail::string_trim(function) && p.take(token_kind::comma))
        args.second=parse_scalar(p,statement,depth+1);
    return args;
}
constexpr std::size_t parse_string_function(parser& p,select_statement& statement,unsigned depth,ctdb::detail::string_function function) {
    bool const trim=p.keyword("trim"),position=p.keyword("position"),standard_substring=p.keyword("substring");
    p.advance();p.expect(token_kind::left_paren);
    auto const args=function==ctdb::detail::string_function::overlay?parse_overlay_arguments(p,statement,depth)
        :trim?parse_trim_arguments(p,statement,depth,function)
        :function==ctdb::detail::string_function::substring?parse_substring_arguments(p,statement,depth,standard_substring)
        :position?parse_position_arguments(p,statement,depth)
        :parse_regular_string_arguments(p,statement,depth,function);
    p.expect(token_kind::right_paren);
    if(args.pattern)function=ctdb::detail::string_function::pattern_substring;
    else if(standard_substring && args.third!=max_scalar_nodes)function=ctdb::detail::string_function::substring_dispatch;
    auto const kind=function==ctdb::detail::string_function::repeat && constant_repeat_arguments(statement,args)?scalar_kind::repeat:scalar_kind::string_function;
    return append_scalar(statement,{.kind=kind,.function=function,.first=args.first,.second=args.second,.third=args.third,.fourth=args.fourth});
}
constexpr std::size_t parse_date_trunc_call(parser& p,select_statement& statement,unsigned depth) {
    p.advance();p.expect(token_kind::left_paren);
    if(p.current.kind!=token_kind::string)throw "ctdb SQL: DATE_TRUNC field must be a literal";
    auto const field=decode_string(p.source,p.current.begin,p.current.size);p.advance();
    truncation_field part{};
    if(field=="millennium" || field=="MILLENNIUM")part=truncation_field::millennium;
    else if(field=="century" || field=="CENTURY")part=truncation_field::century;
    else if(field=="decade" || field=="DECADE")part=truncation_field::decade;
    else if(field=="year" || field=="YEAR")part=truncation_field::year;
    else if(field=="quarter" || field=="QUARTER")part=truncation_field::quarter;
    else if(field=="month" || field=="MONTH")part=truncation_field::month;
    else if(field=="week" || field=="WEEK")part=truncation_field::week;
    else if(field=="day" || field=="DAY")part=truncation_field::day;
    else if(field=="hour" || field=="HOUR")part=truncation_field::hour;
    else if(field=="minute" || field=="MINUTE")part=truncation_field::minute;
    else if(field=="second" || field=="SECOND")part=truncation_field::second;
    else if(field=="millisecond" || field=="MILLISECOND")part=truncation_field::millisecond;
    else if(field=="microsecond" || field=="MICROSECOND")part=truncation_field::microsecond;
    else throw "ctdb SQL: unsupported DATE_TRUNC field";
    p.expect(token_kind::comma);auto const child=parse_scalar(p,statement,depth+1);
    p.expect(token_kind::right_paren);
    return append_scalar(statement,{.kind=scalar_kind::date_trunc,.truncation=part,.first=child});
}
constexpr std::size_t parse_temporal_part_call(parser& p,select_statement& statement,unsigned depth) {
    bool const extract=p.keyword("extract");p.advance();p.expect(token_kind::left_paren);
    std::string field;
    if(extract)field=p.identifier().owned();
    else {
        if(p.current.kind!=token_kind::string)throw "ctdb SQL: date_part field must be a literal";
        field=decode_string(p.source,p.current.begin,p.current.size);p.advance();
    }
    extraction_field part{};
    if(field=="microsecond" || field=="microseconds" || field=="usec")part=extraction_field::microsecond;
    else if(field=="millisecond" || field=="milliseconds" || field=="msec")part=extraction_field::millisecond;
    else if(field=="second" || field=="seconds")part=extraction_field::second;
    else if(field=="minute" || field=="minutes")part=extraction_field::minute;
    else if(field=="hour" || field=="hours")part=extraction_field::hour;
    else if(field=="epoch")part=extraction_field::epoch;
    else if(field=="year")part=extraction_field::year;
    else if(field=="month")part=extraction_field::month;
    else if(field=="day")part=extraction_field::day;
    else if(field=="quarter")part=extraction_field::quarter;
    else if(field=="decade")part=extraction_field::decade;
    else if(field=="century")part=extraction_field::century;
    else if(field=="millennium")part=extraction_field::millennium;
    else if(field=="isoyear")part=extraction_field::isoyear;
    else if(field=="week")part=extraction_field::week;
    else if(field=="dow")part=extraction_field::dow;
    else if(field=="isodow")part=extraction_field::isodow;
    else if(field=="doy")part=extraction_field::doy;
    else if(field=="julian")part=extraction_field::julian;
    else throw "ctdb SQL: unsupported EXTRACT field";
    if(extract)p.expect("from");else p.expect(token_kind::comma);
    auto const child=parse_scalar(p,statement,depth+1);p.expect(token_kind::right_paren);
    return append_scalar(statement,{.kind=scalar_kind::temporal_part,.cast_type=extract?data_type::decimal:data_type::floating,.extraction=part,.first=child});
}
constexpr std::size_t parse_integer_pair_call(parser& p,select_statement& statement,unsigned depth) {
    auto const op=p.keyword("gcd")?ctdb::detail::integer_operation::gcd:ctdb::detail::integer_operation::lcm;
    p.advance();return parse_fixed_call<2>(p,statement,depth,{.kind=scalar_kind::integer_function,.operation=op});
}
constexpr std::size_t parse_input_valid_call(parser& p,select_statement& statement,unsigned depth) {
    p.advance();p.expect(token_kind::left_paren);
    auto const first=parse_scalar(p,statement,depth+1);p.expect(token_kind::comma);
    if(p.current.kind!=token_kind::string)throw "ctdb SQL: input validation requires a literal type name";
    auto const text=decode_string(p.source,p.current.begin,p.current.size);p.advance();
    parser type_parser(text);std::size_t width{};auto const type=parse_cast_type(type_parser,width);type_parser.finish();
    if(type==data_type::decimal)throw "ctdb SQL: NUMERIC input-validation targets are not implemented";
    p.expect(token_kind::right_paren);
    return append_scalar(statement,{.kind=scalar_kind::input_valid,.cast_type=type,.cast_width=width,.first=first});
}
constexpr std::size_t parse_boolean_comparison_call(parser& p,select_statement& statement,unsigned depth) {
    bool const negate=p.keyword("boolne");p.advance();p.expect(token_kind::left_paren);
    auto const first=append_scalar(statement,{.kind=scalar_kind::boolean_argument,.first=parse_scalar(p,statement,depth+1)});
    p.expect(token_kind::comma);
    auto const second=append_scalar(statement,{.kind=scalar_kind::boolean_argument,.first=parse_scalar(p,statement,depth+1)});
    p.expect(token_kind::right_paren);
    auto root=append_predicate(statement,{.left={.expression=first},.op=comparison::equal,.right={.kind=operand_kind::expression,.begin=second}});
    if(negate)root=append_boolean(statement,{boolean_kind::negation,root});
    return append_scalar(statement,{.kind=scalar_kind::boolean_value,.condition=root});
}
constexpr std::size_t parse_quantize_call(parser& p,select_statement& statement,unsigned depth,scalar_kind kind) {
    p.advance();p.expect(token_kind::left_paren);
    auto const child=parse_scalar(p,statement,depth+1);
    auto const scale=p.take(token_kind::comma)?parse_scalar(p,statement,depth+1):max_scalar_nodes;
    p.expect(token_kind::right_paren);
    return append_scalar(statement,{.kind=kind,.first=child,.second=scale});
}
constexpr std::size_t parse_call_arguments(parser& p,select_statement& statement,unsigned depth) {
    auto first=max_scalar_nodes,last=max_scalar_nodes;
    do {
        bool const variadic=p.take("variadic");
        if(variadic && last!=max_scalar_nodes)throw "ctdb SQL: VARIADIC must supply the complete variable argument list";
        auto const value=parse_scalar(p,statement,depth+1);
        if(variadic && p.current.kind!=token_kind::right_paren)throw "ctdb SQL: VARIADIC must be the final argument";
        auto const argument=append_scalar(statement,{.kind=scalar_kind::concat_argument,.first=value,.variadic=variadic});
        if(last==max_scalar_nodes)first=argument;else statement.scalars[last].second=argument;
        last=argument;
    } while(p.take(token_kind::comma));
    return first;
}
constexpr inferred_name cast_label(select_statement const&,std::size_t,data_type);
struct array_cast_type {data_type type;std::size_t width;};
constexpr std::size_t array_cast(parser& p,select_statement& statement,std::size_t input,array_cast_type target) {
    auto const [type,width]=target;
    auto const label=cast_label(statement,input,type);
    p.expect(token_kind::right_bracket);
    if(p.current.kind==token_kind::left_bracket)throw "ctdb SQL: multidimensional arrays are unsupported";
    auto& source=statement.scalars[input];
    if(source.kind!=scalar_kind::array_literal) {
        if(source.kind!=scalar_kind::leaf || (source.value.kind!=operand_kind::null_value &&
            !(source.value.kind==operand_kind::string && decode_string(p.source,source.value.begin,source.value.size)=="{}")))
            return append_scalar(statement,{.kind=scalar_kind::array_conversion,.cast_type=type,.cast_width=width,.first=input,.label=label});
        bool const null=source.value.kind==operand_kind::null_value;
        input=append_scalar(statement,{.kind=scalar_kind::array_literal,.array_null=null});
    }
    auto const first=statement.scalars[input].first;
    for(auto argument=first;argument!=max_scalar_nodes;argument=statement.scalars[argument].second) {
        auto const child=statement.scalars[argument].first;
        auto const converted=append_scalar(statement,{.kind=scalar_kind::cast,.cast_type=type,.cast_width=width,.first=child});
        statement.scalars[argument].first=converted;
    }
    statement.scalars[input].cast_type=type;statement.scalars[input].cast_width=width;statement.scalars[input].array_cast=true;statement.scalars[input].label=label;
    return input;
}
constexpr std::size_t parse_atom_body(parser& p,select_statement& statement,unsigned depth) {
    if(depth>=64) throw "ctdb SQL: scalar nesting exceeds 64 levels";
    // Keep signed numeric literals intact, including std::numeric_limits<std::int64_t>::min(). General unary
    // operators retain their operand's width instead of lowering to integer 0-x.
    auto lookahead=p;lookahead.advance();
    if(p.take("array")) {
        p.expect(token_kind::left_bracket);auto first=max_scalar_nodes,last=max_scalar_nodes;
        if(!p.take(token_kind::right_bracket)) {
            do {
                auto const value=parse_scalar(p,statement,depth+1);
                auto const argument=append_scalar(statement,{.kind=scalar_kind::concat_argument,.first=value});
                if(last==max_scalar_nodes)first=argument;else statement.scalars[last].second=argument;
                last=argument;
            } while(p.take(token_kind::comma));
            p.expect(token_kind::right_bracket);
        }
        return append_scalar(statement,{.kind=scalar_kind::array_literal,.first=first,.label={make_name("array"),2}});
    }
    if(p.keyword("grouping") && lookahead.current.kind==token_kind::left_paren) {
        p.advance();p.expect(token_kind::left_paren);
        std::array<std::size_t,31> args{};std::size_t count{};
        do {
            if(count==args.size())throw "ctdb SQL: GROUPING accepts at most 31 arguments";
            args[count++]=parse_scalar(p,statement,depth+1);
        } while(p.take(token_kind::comma));
        p.expect(token_kind::right_paren);
        auto chain=max_scalar_nodes;
        while(count)chain=append_scalar(statement,{.kind=scalar_kind::grouping_argument,.first=args[--count],.second=chain});
        return append_scalar(statement,{.kind=scalar_kind::grouping,.first=chain,.label={make_name("grouping"),1}});
    }
    if(p.take("current_date"))return append_scalar(statement,{.kind=scalar_kind::current_date,.label={make_name("current_date"),2}});
    if(p.keyword("date_trunc") && lookahead.current.kind==token_kind::left_paren) return parse_date_trunc_call(p,statement,depth);
    if((p.keyword("extract") || p.keyword("date_part")) && lookahead.current.kind==token_kind::left_paren) return parse_temporal_part_call(p,statement,depth);
    auto after_number=lookahead;after_number.advance();
    if(p.take(token_kind::absolute))return append_scalar(statement,{.kind=scalar_kind::absolute,.first=parse_primary(p,statement,depth+1)});
    if(p.current.kind==token_kind::plus || (p.current.kind==token_kind::minus &&
        (lookahead.current.kind!=token_kind::number || after_number.current.kind==token_kind::cast_operator ||
         !literal_integer(p.source.substr(lookahead.current.begin,lookahead.current.size),true)))) {
        auto const kind=p.take(token_kind::plus)?scalar_kind::positive:(p.advance(),scalar_kind::negate);
        auto const child=parse_primary(p,statement,depth+1);
        auto const& value=statement.scalars[child];
        // PostgreSQL folds a sign on a bare constant before inferring its width.
        // Preserve operators/casts as expressions so their own overflow checks run.
        if(kind==scalar_kind::negate && value.kind==scalar_kind::leaf &&
           value.value.kind==operand_kind::integer && value.value.integer!=std::numeric_limits<std::int64_t>::min())
            return append_scalar(statement,{.value={.kind=operand_kind::integer,.integer=-value.value.integer}});
        return append_scalar(statement,{.kind=kind,.first=child});
    }
    auto const typed_literal=[&] {
        if(lookahead.current.kind==token_kind::string || p.keyword("timestamp"))return true;
        if(p.keyword("char") || p.keyword("character") || p.keyword("varchar")) {
            auto probe=p;std::size_t width{};(void)parse_cast_type(probe,width,true);
            return probe.current.kind==token_kind::string;
        }
        return false;
    }();
    if(typed_literal &&
       (p.keyword("smallint") || p.keyword("int2") || p.keyword("integer") || p.keyword("int") || p.keyword("int4") ||
        p.keyword("name") || p.keyword("money") || p.keyword("oid") || p.keyword("macaddr") || p.keyword("macaddr8") || p.keyword("pg_lsn") || p.keyword("bigint") || p.keyword("int8") || p.keyword("boolean") || p.keyword("bool") || p.keyword("numeric") || p.keyword("decimal") || p.keyword("float8") || p.keyword("float4") || p.keyword("real") || p.keyword("float") || p.keyword("time") || p.keyword("date") || p.keyword("timestamp") || p.keyword("text") || p.keyword("varchar") || p.keyword("char") || p.keyword("character"))) {
        std::size_t width{};auto const type=parse_cast_type(p,width,true);
        auto const child=append_scalar(statement,{.value=parse_operand(p)});
        return append_scalar(statement,{.kind=scalar_kind::cast,.cast_type=type,.cast_width=width,.first=child});
    }
    if(p.current.kind==token_kind::square_root || p.current.kind==token_kind::cube_root) {
        auto const kind=p.current.kind==token_kind::square_root?scalar_kind::numeric_float_sqrt:scalar_kind::numeric_cbrt;
        p.advance();return append_scalar(statement,{.kind=kind,.first=parse_sum(p,statement,depth+1)});
    }
    if(p.take(token_kind::bit_not))
        return append_scalar(statement,{.kind=scalar_kind::integer_function,.operation=ctdb::detail::integer_operation::bit_not,.first=parse_sum(p,statement,depth+1)});
    if((p.keyword("gcd") || p.keyword("lcm")) && lookahead.current.kind==token_kind::left_paren) return parse_integer_pair_call(p,statement,depth);
    if(p.keyword("pg_input_is_valid") && lookahead.current.kind==token_kind::left_paren) return parse_input_valid_call(p,statement,depth);
    if((p.keyword("booleq") || p.keyword("boolne")) && lookahead.current.kind==token_kind::left_paren) return parse_boolean_comparison_call(p,statement,depth);
    if(p.take("cast")) {
        p.expect(token_kind::left_paren);
        auto const child=parse_scalar(p,statement,depth+1);p.expect("as");
        if(p.take("bytea")) {
            p.expect(token_kind::right_paren);
            return append_scalar(statement,{.kind=scalar_kind::bytea_literal,.first=child,.label={make_name("bytea"),1}});
        }
        std::size_t width{};auto const type=parse_cast_type(p,width);
        if(p.take(token_kind::left_bracket)) {auto const result=array_cast(p,statement,child,{type,width});p.expect(token_kind::right_paren);return result;}
        p.expect(token_kind::right_paren);
        return append_scalar(statement,{.kind=scalar_kind::cast,.cast_type=type,.cast_width=width,.first=child});
    }
    if(p.current.kind==token_kind::identifier && lookahead.current.kind==token_kind::left_paren) {
        if(p.keyword("float8") || p.keyword("float4") || p.keyword("int8") || p.keyword("int4") || p.keyword("int2") || p.keyword("numeric") || p.keyword("text") || p.keyword("oid")) {
            auto const label=p.current.identifier;
            std::size_t width{};auto const type=parse_cast_type(p,width);
            auto const child=parse_fixed_call<1>(p,statement,depth,{.kind=scalar_kind::cast,.cast_type=type,.cast_width=width,.label={label,1}});
            return child;
        }
        if(p.take("format")) {
            p.expect(token_kind::left_paren);auto const pattern=parse_scalar(p,statement,depth+1);
            auto const arguments=p.take(token_kind::comma)?parse_call_arguments(p,statement,depth):max_scalar_nodes;
            p.expect(token_kind::right_paren);
            return append_scalar(statement,{.kind=scalar_kind::sql_format,.first=pattern,.second=arguments});
        }
        if(p.keyword("quote_ident") || p.keyword("quote_literal") || p.keyword("quote_nullable")) {
            auto const conversion=p.keyword("quote_ident")?quote_style::identifier:p.keyword("quote_literal")?quote_style::literal:quote_style::nullable;
            p.advance();return parse_fixed_call<1>(p,statement,depth,{.kind=scalar_kind::quote_text,.quoting=conversion});
        }
        if(p.keyword("concat") || p.keyword("concat_ws")) {
            auto const kind=p.keyword("concat")?scalar_kind::concat_call:scalar_kind::concat_ws_call;
            p.advance();p.expect(token_kind::left_paren);
            auto separator=max_scalar_nodes;
            if(kind==scalar_kind::concat_ws_call) {
                separator=parse_scalar(p,statement,depth+1);p.expect(token_kind::comma);
            }
            if(p.current.kind==token_kind::right_paren)throw "ctdb SQL: CONCAT requires at least one value";
            auto const first=parse_call_arguments(p,statement,depth);
            p.expect(token_kind::right_paren);
            return append_scalar(statement,{.kind=kind,.first=first,.second=separator});
        }
        if(p.keyword("num_nulls") || p.keyword("num_nonnulls")) {
            auto const kind=p.keyword("num_nulls")?scalar_kind::num_nulls:scalar_kind::num_nonnulls;
            p.advance();p.expect(token_kind::left_paren);
            if(p.current.kind==token_kind::right_paren)throw "ctdb SQL: null-count functions require at least one argument";
            auto result=max_scalar_nodes;
            do {
                if(p.keyword("variadic"))throw "ctdb SQL: VARIADIC arrays are unsupported";
                auto const argument=parse_scalar(p,statement,depth+1);
                result=append_scalar(statement,{.kind=kind,.first=argument,.second=result});
            } while(p.take(token_kind::comma));
            p.expect(token_kind::right_paren);return result;
        }
        if(p.take("get_bit"))return parse_fixed_call<2>(p,statement,depth,{.kind=scalar_kind::string_function,.function=ctdb::detail::string_function::get_bit});
        if(p.take("set_bit"))return parse_fixed_call<3>(p,statement,depth,{.kind=scalar_kind::string_function,.function=ctdb::detail::string_function::set_bit});
        if(p.take("bit_count"))return parse_fixed_call<1>(p,statement,depth,{.kind=scalar_kind::string_function,.function=ctdb::detail::string_function::bit_count});
        if(p.take(scalar_component<scalar_kind::parse_ident>::name)) {
            p.expect(token_kind::left_paren);auto const first=parse_scalar(p,statement,depth+1);auto strict=max_scalar_nodes;
            if(p.take(token_kind::comma)) {
                if(p.take("strict")){p.expect(token_kind::equal);p.expect(token_kind::greater);}
                strict=parse_scalar(p,statement,depth+1);
            }
            p.expect(token_kind::right_paren);return append_scalar(statement,{.kind=scalar_kind::parse_ident,.first=first,.second=strict});
        }
        template for(constexpr auto call:component_calls)
            if(p.take(call.name))return parse_fixed_call<call.arity>(p,statement,depth,{.kind=call.kind});
        if(p.take("to_date"))return parse_fixed_call<2>(p,statement,depth,{.kind=scalar_kind::to_date});
        if(p.take("to_char"))return parse_fixed_call<2>(p,statement,depth,{.kind=scalar_kind::number_format});
        if(p.take("macaddr8_set7bit"))return parse_fixed_call<1>(p,statement,depth,{.kind=scalar_kind::mac_set7bit});
        if(p.take("hmac")) return parse_fixed_call<3>(p,statement,depth,{.kind=scalar_kind::hmac});
        if(p.take("digest")) return parse_fixed_call<2>(p,statement,depth,{.kind=scalar_kind::digest});
        if(p.take("md5")) return parse_fixed_call<1>(p,statement,depth,{.kind=scalar_kind::md5});
        // The lexer already folds unquoted names; LEFT/RIGHT are also keywords.
        auto const function=ctdb::detail::string_function_named(p.current.identifier.view());
        if(function!=ctdb::detail::string_function::none && p.current.kind==token_kind::identifier) return parse_string_function(p,statement,depth,function);
    }
    if(p.keyword("abs") && lookahead.current.kind==token_kind::left_paren) {
        p.advance();return parse_fixed_call<1>(p,statement,depth,{.kind=scalar_kind::absolute});
    }
    if(lookahead.current.kind==token_kind::left_paren) {
        for(auto const& function:ctdb::detail::float_functions)if(p.keyword(function.name)) {
            p.advance();scalar_node node{.kind=scalar_kind::float_math,.float_op=function.operation};
            return function.binary?parse_fixed_call<2>(p,statement,depth,node):parse_fixed_call<1>(p,statement,depth,node);
        }
        bool const single=p.keyword("float4send") || p.keyword("float4_from_bits");
        if(single || p.keyword("float8send") || p.keyword("float8_from_bits")) {
            bool const from_bits=p.keyword("float4_from_bits") || p.keyword("float8_from_bits");p.advance();
            return parse_fixed_call<1>(p,statement,depth,{.kind=from_bits?scalar_kind::float_from_bits:scalar_kind::float_send,.cast_type=single?data_type::real:data_type::floating});
        }
    }
    if(p.keyword("round") && lookahead.current.kind==token_kind::left_paren) return parse_quantize_call(p,statement,depth,scalar_kind::numeric_round);
    if(p.keyword("trunc") && lookahead.current.kind==token_kind::left_paren)return parse_quantize_call(p,statement,depth,scalar_kind::numeric_trunc);
    if(p.keyword("floor") && lookahead.current.kind==token_kind::left_paren){p.advance();return parse_fixed_call<1>(p,statement,depth,{.kind=scalar_kind::numeric_floor});}
    if((p.keyword("ceil") || p.keyword("ceiling")) && lookahead.current.kind==token_kind::left_paren){p.advance();return parse_fixed_call<1>(p,statement,depth,{.kind=scalar_kind::numeric_ceil});}
    if(p.keyword("sqrt") && lookahead.current.kind==token_kind::left_paren){p.advance();return parse_fixed_call<1>(p,statement,depth,{.kind=scalar_kind::numeric_sqrt});}
    if(p.keyword("cbrt") && lookahead.current.kind==token_kind::left_paren){p.advance();return parse_fixed_call<1>(p,statement,depth,{.kind=scalar_kind::numeric_cbrt});}
    if(p.keyword("sign") && lookahead.current.kind==token_kind::left_paren){p.advance();return parse_fixed_call<1>(p,statement,depth,{.kind=scalar_kind::numeric_sign});}
    if(p.keyword("div") && lookahead.current.kind==token_kind::left_paren) {
        p.advance();return parse_fixed_call<2>(p,statement,depth,{.kind=scalar_kind::integral_quotient});
    }
    if(p.keyword("mod") && lookahead.current.kind==token_kind::left_paren) {
        p.advance();return parse_fixed_call<2>(p,statement,depth,{.kind=scalar_kind::remainder});
    }
    if(p.take(token_kind::left_paren)) {
        auto const result=parse_scalar(p,statement,depth+1);p.expect(token_kind::right_paren);return result;
    }
    if(p.take("case")) return parse_case_expression(p,statement,depth);
    if(conditional_scalar(p)) {
        auto const kind=p.keyword("nullif")?scalar_kind::nullif:p.keyword("greatest")?scalar_kind::greatest
            :p.keyword("least")?scalar_kind::least:scalar_kind::coalesce;
        p.advance();p.expect(token_kind::left_paren);
        auto const first=parse_scalar(p,statement,depth+1);
        if(kind==scalar_kind::nullif) {
            p.expect(token_kind::comma);auto const second=parse_scalar(p,statement,depth+1);p.expect(token_kind::right_paren);
            return append_scalar(statement,{.kind=scalar_kind::nullif,.first=first,.second=second});
        }
        std::array<std::size_t,max_scalar_nodes> args{};std::size_t count{};args[count++]=first;
        while(p.take(token_kind::comma)) {
            if(count==max_scalar_nodes)throw "ctdb SQL: too many scalar function arguments";
            args[count++]=parse_scalar(p,statement,depth+1);
        }
        p.expect(token_kind::right_paren);auto result=args[--count];
        while(count)result=append_scalar(statement,{.kind=kind,.first=args[--count],.second=result});
        return result;
    }
    auto next=p;next.advance();
    if(next.current.kind==token_kind::left_paren && aggregate_function(p)!=aggregate::none)
        return append_scalar(statement,{.kind=scalar_kind::reduction,.value={.kind=operand_kind::column,.column=parse_aggregate(p,statement)}});
    return append_scalar(statement,{.value=parse_operand(p)});
}
constexpr inferred_name cast_label(select_statement const& statement,std::size_t child,data_type type) {
    auto const label=statement.scalars[child].label;
    if(label.strength==2)return label;
    auto const spelling=type==data_type::bit?"bit":type==data_type::varbit?"varbit":type==data_type::name_type?"name":type==data_type::money?"money":type==data_type::oid?"oid":type==data_type::macaddr?"macaddr":type==data_type::macaddr8?"macaddr8":type==data_type::pg_lsn?"pg_lsn":type==data_type::smallint?"int2":type==data_type::integer?"int4":type==data_type::bigint?"int8":type==data_type::boolean?"bool":type==data_type::decimal?"numeric":type==data_type::floating?"float8":type==data_type::real?"float4":type==data_type::time?"time":type==data_type::date?"date":type==data_type::timestamp?"timestamp":type==data_type::varchar?"varchar":type==data_type::character?"bpchar":type==data_type::internal_char?"char":type==data_type::bytea?"bytea":"text";
    return {make_name(spelling),1};
}
constexpr std::size_t parse_atom(parser& p,select_statement& statement,unsigned depth) {
    auto const start=p;auto probe=p;probe.advance();
    auto const result=parse_atom_body(p,statement,depth);
    auto& node=statement.scalars[result];
    if(node.kind==scalar_kind::cast && node.cast_type==data_type::date) {
        auto const& child=statement.scalars[node.first];
        if(child.kind==scalar_kind::leaf && child.value.kind==operand_kind::string)
            if(auto offset=ctdb::detail::relative_date_offset(decode_string(p.source,child.value.begin,child.value.size)))
                node={.kind=scalar_kind::current_date,.value={.integer=*offset},.label={make_name("date"),1}};
    }
    if(start.current.kind==token_kind::left_paren || (node.kind==scalar_kind::array_literal && node.array_cast))return result;
    if(node.kind==scalar_kind::cast && start.current.kind==token_kind::identifier && probe.current.kind==token_kind::left_paren && !start.keyword("cast"))
        node.label={start.current.identifier,2};
    else if(node.kind==scalar_kind::cast || node.kind==scalar_kind::bytea_literal)
        node.label=cast_label(statement,node.first,node.kind==scalar_kind::bytea_literal?data_type::bytea:node.cast_type);
    else if(start.keyword("case"))return result;
    else if(start.current.kind==token_kind::identifier && probe.current.kind==token_kind::left_paren) {
        auto label=start.current.identifier;
        if(start.keyword("trim"))label=make_name(node.function==ctdb::detail::string_function::ltrim?"ltrim":node.function==ctdb::detail::string_function::rtrim?"rtrim":"btrim");
        node.label={label,2};
    } else if(node.kind==scalar_kind::leaf && node.value.kind==operand_kind::column)node.label={node.value.column.identifier,2};
    return result;
}
constexpr std::size_t parse_primary(parser& p,select_statement& statement,unsigned depth) {
    auto result=parse_atom(p,statement,depth);
    while(p.current.kind==token_kind::cast_operator || p.current.kind==token_kind::left_bracket) {
        if(p.take(token_kind::left_bracket)) {
            auto const subscript=parse_scalar(p,statement,depth+1);p.expect(token_kind::right_bracket);
            result=append_scalar(statement,{.kind=scalar_kind::array_subscript,.first=result,.second=subscript,.label=statement.scalars[result].label});continue;
        }
        p.expect(token_kind::cast_operator);
        if(p.take("bytea")) {
            result=append_scalar(statement,{.kind=scalar_kind::bytea_literal,.first=result,.label=cast_label(statement,result,data_type::bytea)});
            continue;
        }
        std::size_t width{};auto const type=parse_cast_type(p,width);
        if(p.take(token_kind::left_bracket)){result=array_cast(p,statement,result,{type,width});continue;}
        auto const& child=statement.scalars[result];
        if(type==data_type::date && child.kind==scalar_kind::leaf && child.value.kind==operand_kind::string) {
            if(auto offset=ctdb::detail::relative_date_offset(decode_string(p.source,child.value.begin,child.value.size))) {
                result=append_scalar(statement,{.kind=scalar_kind::current_date,.value={.integer=*offset},.label=cast_label(statement,result,type)});continue;
            }
        }
        result=append_scalar(statement,{.kind=scalar_kind::cast,.cast_type=type,.cast_width=width,.first=result,.label=cast_label(statement,result,type)});
    }
    return result;
}
constexpr std::size_t parse_power(parser& p,select_statement& statement,unsigned depth) {
    auto left=parse_primary(p,statement,depth);
    while(p.take(token_kind::power))left=append_scalar(statement,{.kind=scalar_kind::float_math,.float_op=ctdb::detail::float_operation::power,.first=left,.second=parse_primary(p,statement,depth)});
    return left;
}
constexpr std::size_t parse_product(parser& p,select_statement& statement,unsigned depth) {
    auto left=parse_power(p,statement,depth);
    while(p.current.kind==token_kind::star || p.current.kind==token_kind::slash || p.current.kind==token_kind::percent) {
        auto const kind=p.current.kind==token_kind::star ? scalar_kind::multiply
            : p.current.kind==token_kind::slash ? scalar_kind::divide : scalar_kind::remainder;
        p.advance();left=append_scalar(statement,{.kind=kind,.first=left,.second=parse_power(p,statement,depth)});
    }
    return left;
}
constexpr std::size_t parse_sum(parser& p,select_statement& statement,unsigned depth) {
    auto left=parse_product(p,statement,depth);
    while(p.current.kind==token_kind::plus || p.current.kind==token_kind::minus) {
        auto const kind=p.take(token_kind::plus)?scalar_kind::add:(p.advance(),scalar_kind::subtract);
        left=append_scalar(statement,{.kind=kind,.first=left,.second=parse_product(p,statement,depth)});
    }
    return left;
}
constexpr std::size_t parse_arithmetic(parser& p,select_statement& statement,unsigned depth) {
    auto left=parse_sum(p,statement,depth);
    for(;;) {
        if(p.take(token_kind::concatenate)) {
            left=append_scalar(statement,{.kind=scalar_kind::concatenate,.first=left,.second=parse_sum(p,statement,depth)});
            continue;
        }
        if(p.take(token_kind::starts_with)) {
            left=append_scalar(statement,{.kind=scalar_kind::string_function,.function=ctdb::detail::string_function::starts_with,.first=left,.second=parse_sum(p,statement,depth)});
            continue;
        }
        bool c_collation=false;
        if(p.keyword("collate")) {
            auto next=p;
            auto const collation=parse_collation(next);
            if(pattern_operator(next.current.kind)) {p=next;c_collation=collation;}
        }
        auto const token=p.current.kind;
        if(pattern_operator(token)) {
            p.advance();
            auto const op=token==token_kind::bit_not || token==token_kind::not_regular?comparison::regular:token==token_kind::ilike || token==token_kind::not_ilike?comparison::ilike:comparison::like;
            auto root=append_predicate(statement,{.left=scalar_reference(statement,left),.op=op,
                .right=scalar_operand(statement,parse_sum(p,statement,depth)),.c_collation=c_collation});
            if(token==token_kind::not_regular || token==token_kind::not_like || token==token_kind::not_ilike)
                root=append_boolean(statement,{boolean_kind::negation,root});
            left=append_scalar(statement,{.kind=scalar_kind::boolean_value,.condition=root});
            continue;
        }
        ctdb::detail::integer_operation op;
        switch(p.current.kind) {
        case token_kind::bit_and:op=ctdb::detail::integer_operation::bit_and;break;
        case token_kind::bit_or:op=ctdb::detail::integer_operation::bit_or;break;
        case token_kind::bit_xor:op=ctdb::detail::integer_operation::bit_xor;break;
        case token_kind::shift_left:op=ctdb::detail::integer_operation::shift_left;break;
        case token_kind::shift_right:op=ctdb::detail::integer_operation::shift_right;break;
        default:return left;
        }
        p.advance();left=append_scalar(statement,{.kind=scalar_kind::integer_function,.operation=op,.first=left,.second=parse_sum(p,statement,depth)});
    }
}
constexpr std::size_t parse_scalar(parser& p,select_statement& statement,unsigned depth) {
    auto const previous=statement.parsing_scalar;statement.parsing_scalar=true;
    auto const root=parse_or(p,statement,depth);statement.parsing_scalar=previous;
    auto const node=statement.boolean_nodes[root];
    if(node.kind==boolean_kind::scalar) {statement.boolean_nodes[root]={boolean_kind::constant,0};return node.left;}
    return append_scalar(statement,{.kind=scalar_kind::boolean_value,.condition=root});
}
constexpr row_count parse_count(parser& p,select_statement& statement,bool limit,bool allow_all=true) {
    row_count result{.specified=true};
    if(limit && allow_all && p.take("all")) {result.all=true;return result;}
    auto const begin=statement.scalar_count;
    auto const condition_begin=statement.condition_count;
    auto expression=allow_all?parse_scalar(p,statement):parse_atom(p,statement,0);
    if(statement.scalars[expression].kind==scalar_kind::leaf && statement.scalars[expression].value.kind==operand_kind::string)
        expression=append_scalar(statement,{.kind=scalar_kind::cast,.cast_type=data_type::bigint,.first=expression});
    for(auto& condition:std::span(statement.conditions).subspan(condition_begin,statement.condition_count-condition_begin))
        condition.pagination=true;
    for(auto& node:std::span(statement.scalars).subspan(begin,statement.scalar_count-begin)) {
        node.pagination=true;
        if(node.kind==scalar_kind::reduction)throw "ctdb SQL: pagination cannot contain aggregates";
        if(node.kind==scalar_kind::leaf && node.value.kind==operand_kind::column)
            throw "ctdb SQL: pagination cannot reference row columns";
    }
    auto const& root=statement.scalars[expression];
    if(root.kind==scalar_kind::leaf && root.value.kind==operand_kind::null_value)result.all=limit;
    else if(root.kind==scalar_kind::leaf && root.value.kind==operand_kind::parameter) {
        result.parameter=true;result.parameter_index=root.value.parameter;
    } else {
        // Keep literal capacity proofs, including parentheses and unary signs.
        auto leaf=expression;
        while(statement.scalars[leaf].kind==scalar_kind::positive)leaf=statement.scalars[leaf].first;
        auto const& value=statement.scalars[leaf];
        if(value.kind==scalar_kind::leaf && value.value.kind==operand_kind::integer) {
            result.value=value.value.integer;
            if(result.value<0)throw "ctdb SQL: LIMIT/OFFSET must be nonnegative";
        } else result.expression=expression;
    }
    return result;
}
constexpr bool ordinal_reference(parser p) {
    if(p.current.kind==token_kind::minus)p.advance();
    if(p.current.kind!=token_kind::number)return false;
    p.advance();
    return p.current.kind==token_kind::comma || p.current.kind==token_kind::right_paren || p.current.kind==token_kind::end || p.current.kind==token_kind::semicolon ||
        p.keyword("asc") || p.keyword("desc") || p.keyword("using") || p.keyword("nulls") || p.keyword("collate") ||
        p.keyword("having") || p.keyword("order") || p.keyword("limit") || p.keyword("offset") || p.keyword("fetch");
}
constexpr void parse_values_rows(parser& p,select_statement& result) {
    std::size_t cells{};
    do {
        p.expect(token_kind::left_paren);
        std::size_t columns{};
        if(p.current.kind==token_kind::right_paren)throw "ctdb SQL: VALUES requires at least one column";
        do {
            if(columns==max_columns || cells==max_scalar_nodes)throw "ctdb SQL: VALUES exceeds its field/cell budget";
            if(p.keyword("default"))throw "ctdb SQL: DEFAULT is only allowed in INSERT VALUES";
            result.values_cells[cells++]=parse_scalar(p,result);
            ++columns;
        } while(p.take(token_kind::comma));
        p.expect(token_kind::right_paren);
        if(result.values_rows && columns!=result.values_columns)throw "ctdb SQL: VALUES rows must have equal arity";
        result.values_columns=columns;++result.values_rows;
    } while(p.take(token_kind::comma));
}
constexpr void parse_values(parser& p,select_statement& result) {
    parse_values_rows(p,result);
    for(std::size_t column=0;column<result.values_columns;++column) {
        auto const expression=append_scalar(result,{.kind=scalar_kind::values_column,.value={.kind=operand_kind::integer,.integer=static_cast<std::int64_t>(column)}});
        result.selections[result.selection_count++]={.expression=expression,.column={},.alias=indexed_name("column",column+1)};
    }
}
constexpr void parse_values_source(parser& p,select_statement& result) {
    p.expect(token_kind::left_paren);
    if(!p.take("values"))throw "ctdb SQL: derived tables currently require VALUES";
    result.values_begin=result.scalar_count;result.values_conditions_begin=result.condition_count;
    parse_values_rows(p,result);
    result.values_end=result.scalar_count;result.values_conditions_end=result.condition_count;
    p.expect(token_kind::right_paren);
    (void)p.take("as");result.values_alias=p.identifier();
    for(std::size_t column=0;column<result.values_columns;++column)
        result.values_names[column]=indexed_name("column",column+1);
    if(p.take(token_kind::left_paren)) {
        std::size_t count{};
        do {
            if(count==result.values_columns)throw "ctdb SQL: too many derived VALUES column aliases";
            result.values_names[count++]=p.identifier();
        } while(p.take(token_kind::comma));
        p.expect(token_kind::right_paren);
    }
    for(std::size_t column=0;column<result.values_columns;++column)
        result.values_expressions[column]=append_scalar(result,{.kind=scalar_kind::values_column,
            .value={.kind=operand_kind::integer,.integer=static_cast<std::int64_t>(column)}});
}
// Bind this row source to the ordinary expression AST. Scalar cells stay in
// their own scope; consumers retain standard input/output alias precedence.
constexpr void parse_scalar_source(parser& p,select_statement& result) {
    auto const label=p.current.identifier;
    result.values_begin=result.scalar_count;result.values_conditions_begin=result.condition_count;
    result.values_cells[0]=parse_scalar(p,result);result.values_columns=1;result.values_rows=1;
    result.values_end=result.scalar_count;result.values_conditions_end=result.condition_count;
    result.values_alias=label;
    if(p.take("as"))result.values_alias=p.identifier();
    else if(p.current.kind==token_kind::identifier && !p.keyword("where") && !p.keyword("group") && !p.keyword("having") && !p.keyword("order") && !p.keyword("limit") && !p.keyword("offset") && !p.keyword("fetch"))result.values_alias=p.identifier();
    result.values_names[0]=result.values_alias;
    if(p.take(token_kind::left_paren)){result.values_names[0]=p.identifier();p.expect(token_kind::right_paren);}
    result.values_expressions[0]=append_scalar(result,{.kind=scalar_kind::values_column,.value={.kind=operand_kind::integer,.integer=0}});
}
constexpr void lower_values_source(select_statement& result) {
    for(auto const& node:std::span(result.scalars).subspan(result.values_begin,result.values_end-result.values_begin)) {
        if(node.kind==scalar_kind::leaf && node.value.kind==operand_kind::column)
            throw "ctdb SQL: derived VALUES cannot reference outside columns";
        if(node.kind==scalar_kind::reduction)throw "ctdb SQL: aggregates are not allowed in VALUES";
    }
    auto reference=[&](column_ref const& ref) {
        auto found=max_scalar_nodes;
        if(ref.expression!=max_scalar_nodes || ref.aggregate_star || !ref.identifier.size)return found;
        if(ref.qualifier.size && ref.qualifier!=result.values_alias)return found;
        for(std::size_t i=0;i<result.values_columns;++i)if(ref.identifier==result.values_names[i]) {
            if(found!=max_scalar_nodes)throw "ctdb SQL: ambiguous derived VALUES column";
            found=result.values_expressions[i];
        }
        return found;
    };
    auto lower=[&](column_ref& ref) {
        auto const index=reference(ref);
        if(index!=max_scalar_nodes)ref.expression=index;
    };
    for(std::size_t i=0;i<result.scalar_count;++i) {
        if(i>=result.values_begin && i<result.values_end)continue;
        auto& node=result.scalars[i];
        if(node.kind==scalar_kind::leaf && node.value.kind==operand_kind::column) {
            auto const index=reference(node.value.column);
            if(index!=max_scalar_nodes) {auto const label=node.label;node=result.scalars[index];node.label=label;}
        } else if(node.kind==scalar_kind::reduction)lower(node.value.column);
    }
    for(std::size_t i=0;i<result.condition_count;++i) {
        if(i>=result.values_conditions_begin && i<result.values_conditions_end)continue;
        auto& c=result.conditions[i];lower(c.left);
        if(c.right.kind==operand_kind::column) {
            lower(c.right.column);
            if(c.right.column.expression!=max_scalar_nodes && c.right.column.function==aggregate::none)
                c.right={.kind=operand_kind::expression,.begin=c.right.column.expression};
        }
    }
    auto const selections=result.selections;auto const count=result.selection_count;result.selection_count=0;
    auto append=[&](selection item) {
        if(result.selection_count==max_columns)throw "ctdb SQL: too many selected fields (limit 64)";
        result.selections[result.selection_count++]=item;
    };
    for(auto item:std::span(selections).first(count)) {
        if(item.star) {
            if(item.column.qualifier.size && item.column.qualifier!=result.values_alias)throw "ctdb SQL: unknown star qualifier";
            for(std::size_t i=0;i<result.values_columns;++i)
                append({.expression=result.values_expressions[i],.column={},.alias=result.values_names[i]});
        } else {
            lower(item.column);
            if(item.function==aggregate::none && item.column.expression!=max_scalar_nodes)item.expression=item.column.expression;
            append(item);
        }
    }
    for(auto& key:std::span(result.grouping_columns).first(result.grouping_count))lower(key.column);
    auto lower_order=[&](ordering& key) {
        if(!key.column.qualifier.size && key.column.expression==max_scalar_nodes &&
           std::ranges::any_of(std::span(result.selections).first(result.selection_count),[&](auto const& item){return item.alias==key.column.identifier;}))return;
        lower(key.column);
    };
    for(auto& key:std::span(result.ordering_columns).first(result.ordering_count))lower_order(key);
    for(auto& key:std::span(result.distinct_columns).first(result.distinct_count))lower_order(key);
}
// Explicit JOIN binds more tightly than a comma. The compact tree records
// lexical ON visibility and null-extension without materializing intermediate rows.
constexpr void append_source_alias(parser& p,select_statement& s,std::size_t node,name identifier) {
    if(s.source_alias_count==s.source_aliases.size())throw "ctdb SQL: too many source aliases";
    source_alias alias{identifier,s.source_column_count,0,s.joins[node].alias};
    if(p.take(token_kind::left_paren)) {
        do {
            if(s.source_column_count==max_columns)throw "ctdb SQL: too many source column aliases";
            s.source_column_names[s.source_column_count++]=p.identifier();
            ++alias.count;
        }while(p.take(token_kind::comma));
        p.expect(token_kind::right_paren);
    }
    s.joins[node].alias=s.source_alias_count;
    s.source_aliases[s.source_alias_count++]=alias;
}
constexpr std::size_t append_relation(parser& p,select_statement& s) {
    if(s.relation_count==max_relations)throw "ctdb SQL: too many relations (limit 8)";
    auto const relation=parse_relation(p);
    auto const index=s.relation_count++;
    s.relations[index]=relation;
    auto const node=s.join_count++;
    s.joins[node]={.first=index,.last=index+1};
    if(p.current.kind==token_kind::left_paren) {
        if(!relation.explicit_alias)throw "ctdb SQL: source column aliases require a table alias";
        append_source_alias(p,s,node,relation.alias);
    }
    return node;
}
constexpr std::size_t append_join(select_statement& s,std::size_t left,std::size_t right,join_kind kind,std::size_t root) {
    auto const index=s.join_count++;
    s.joins[index]={s.joins[left].first,s.joins[right].last,left,right,root,kind};
    if(kind==join_kind::right || kind==join_kind::full)
        std::ranges::fill(std::span(s.nullable_relations).subspan(s.joins[left].first,s.joins[left].last-s.joins[left].first),true);
    if(kind==join_kind::left || kind==join_kind::full)
        std::ranges::fill(std::span(s.nullable_relations).subspan(s.joins[right].first,s.joins[right].last-s.joins[right].first),true);
    s.join=kind;
    if(root!=max_boolean_nodes)s.join_root=s.join_root==max_boolean_nodes?root:append_boolean(s,{boolean_kind::conjunction,s.join_root,root});
    return index;
}
constexpr void scope_join_operands(select_statement& s,std::size_t first,std::size_t last,std::size_t scalar_begin,std::size_t condition_begin) {
    auto scope=[&](column_ref& ref){ref.scope_begin=first;ref.scope_end=last;ref.join_scope=true;};
    for(auto& scalar:std::span(s.scalars).subspan(scalar_begin,s.scalar_count-scalar_begin))scope(scalar.value.column);
    for(auto& condition:std::span(s.conditions).subspan(condition_begin,s.condition_count-condition_begin)) {
        scope(condition.left);scope(condition.right.column);
    }
}
constexpr bool starts_query_source(parser p) {
    if(!p.take(token_kind::left_paren))return false;
    if(p.keyword("select") || p.keyword("values") || p.keyword("table") || p.keyword("with"))return true;
    if(!starts_query_source(p))return false;
    std::size_t depth{};
    do {
        if(p.current.kind==token_kind::end)throw "ctdb SQL: unterminated source";
        if(p.current.kind==token_kind::left_paren)++depth;
        else if(p.current.kind==token_kind::right_paren)--depth;
        p.advance();
    }while(depth);
    return p.current.kind==token_kind::right_paren || p.keyword("union") || p.keyword("intersect") ||
        p.keyword("except") || p.keyword("order") || p.keyword("limit") || p.keyword("offset") || p.keyword("fetch");
}
constexpr std::size_t parse_join_chain(parser&,select_statement&);
constexpr std::size_t parse_join_factor(parser& p,select_statement& s) {
    if(!p.take(token_kind::left_paren))return append_relation(p,s);
    auto const root=parse_join_chain(p,s);
    p.expect(token_kind::right_paren);
    if(auto alias=parse_source_alias_name(p);alias.size)append_source_alias(p,s,root,alias);
    return root;
}
constexpr std::size_t parse_join_chain(parser& p,select_statement& s) {
    auto left=parse_join_factor(p,s);
    for(;;) {
        bool const natural=p.take("natural"),cross=p.take("cross"),inner=p.take("inner");
        auto kind=join_kind::inner;
        if(p.take("left"))kind=join_kind::left;
        else if(p.take("right"))kind=join_kind::right;
        else if(p.take("full"))kind=join_kind::full;
        if(kind!=join_kind::inner)(void)p.take("outer");
        if(!natural && !cross && !inner && kind==join_kind::inner && !p.keyword("join"))break;
        if(natural && cross)throw "ctdb SQL: NATURAL CROSS JOIN is unsupported";
        if((cross && inner) || ((cross || inner) && kind!=join_kind::inner))throw "ctdb SQL: conflicting join kinds";
        p.expect("join");
        auto const right=parse_join_factor(p,s);
        auto const using_begin=s.using_count;
        std::size_t root=max_boolean_nodes;
        if(cross)root=append_boolean(s,{boolean_kind::constant,1});
        else if(natural || p.take("using")) {
            s.natural_join|=natural;
            if(!natural) {
                p.expect(token_kind::left_paren);
                do {
                    if(s.using_count==max_columns)throw "ctdb SQL: too many USING columns";
                    auto const column=p.identifier();
                    if(std::ranges::contains(std::span(s.using_columns).subspan(using_begin,s.using_count-using_begin),column))throw "ctdb SQL: duplicate USING column";
                    s.using_columns[s.using_count++]=column;
                }while(p.take(token_kind::comma));
                p.expect(token_kind::right_paren);
            }
        } else {
            p.expect("on");
            auto const scalars=s.scalar_count,conditions=s.condition_count;
            root=parse_or(p,s,0);
            scope_join_operands(s,s.joins[left].first,s.joins[right].last,scalars,conditions);
        }
        left=append_join(s,left,right,kind,root);
        s.joins[left].natural=natural;
        s.joins[left].using_begin=using_begin;
        s.joins[left].using_count=s.using_count-using_begin;
    }
    return left;
}
constexpr void parse_from(parser& p,select_statement& s) {
    auto root=parse_join_chain(p,s);
    while(p.take(token_kind::comma)) {
        auto const right=parse_join_chain(p,s);
        root=append_join(s,root,right,join_kind::inner,append_boolean(s,{boolean_kind::constant,1}));
    }
    s.join_tree=root;
}
constexpr void parse_distinct_on(parser& p,select_statement& result) {
    if(!result.distinct || !p.take("on"))return;
    p.expect(token_kind::left_paren);
    do {
        if(result.distinct_count==max_ordering)throw "ctdb SQL: DISTINCT ON exceeds 8 fields";
        ordering item;
        if(ordinal_reference(p)) {
            auto const ordinal=p.integer();
            if(ordinal<=0 || ordinal>static_cast<std::int64_t>(max_columns))throw "ctdb SQL: invalid DISTINCT ON ordinal";
            item.ordinal=static_cast<std::size_t>(ordinal);
        } else item.column=scalar_reference(result,parse_scalar(p,result));
        item.c_collation=parse_collation(p);
        result.distinct_columns[result.distinct_count++]=item;
    } while(p.take(token_kind::comma));
    p.expect(token_kind::right_paren);
}
constexpr void parse_selection(parser& p,select_statement& result) {
    if(result.selection_count==max_columns)throw "ctdb SQL: too many selected fields (limit 64)";
    selection item;
    auto star_probe=p;
    if(p.take(token_kind::star))item.star=true;
    else {
        bool qualified_star=false;
        if(star_probe.current.kind==token_kind::identifier || star_probe.current.kind==token_kind::quoted_identifier) {
            auto const qualifier=star_probe.current.identifier;star_probe.advance();
            if(star_probe.take(token_kind::dot) && star_probe.take(token_kind::star)) {
                item.star=true;item.column.qualifier=qualifier;p=star_probe;qualified_star=true;
            }
        }
        if(!qualified_star) {
            auto const index=parse_scalar(p,result);
            auto const& node=result.scalars[index];
            if(node.kind==scalar_kind::leaf && node.value.kind==operand_kind::column)item.column=node.value.column;
            else if(node.kind==scalar_kind::reduction) {
                item.column=node.value.column;item.function=item.column.function;
                item.aggregate_star=item.column.aggregate_star;item.filter_root=item.column.filter_root;
            } else item.expression=index;
            item.alias=node.label.strength?node.label.identifier:make_name("?column?");
        }
    }
    if(p.take("as"))item.alias=p.identifier(true);
    else if(p.current.kind==token_kind::quoted_identifier ||
            (p.current.kind==token_kind::identifier && !p.keyword("from") && !p.keyword("where") && !p.keyword("group") &&
             !p.keyword("having") && !p.keyword("order") && !p.keyword("limit") &&
             !p.keyword("offset") && !p.keyword("fetch")))item.alias=p.identifier();
    if(item.star && item.alias.size)throw "ctdb SQL: star cannot have an alias";
    result.selections[result.selection_count++]=item;
}
constexpr bool grouping_tuple(parser p) {
    if(!p.take(token_kind::left_paren))return false;
    if(p.current.kind==token_kind::right_paren)return true;
    std::size_t depth=1;
    while(depth && p.current.kind!=token_kind::end) {
        if(depth==1 && p.current.kind==token_kind::comma)return true;
        if(p.current.kind==token_kind::left_paren)++depth;
        else if(p.current.kind==token_kind::right_paren)--depth;
        p.advance();
    }
    return false;
}
constexpr grouping_sets parse_grouping_item(parser& p,select_statement& result,unsigned depth=0) {
    if(depth==64)throw "ctdb SQL: grouping nesting exceeds 64 levels";
    if(p.take("grouping")) {
        result.expanded_grouping=true;p.expect("sets");p.expect(token_kind::left_paren);
        grouping_sets sets;
        do {sets.unite(parse_grouping_item(p,result,depth+1));}while(p.take(token_kind::comma));
        p.expect(token_kind::right_paren);return sets;
    }
    if(p.keyword("rollup") || p.keyword("cube")) {
        result.expanded_grouping=true;bool const cube=p.take("cube");if(!cube)p.expect("rollup");
        p.expect(token_kind::left_paren);
        std::array<std::uint64_t,max_columns> units{};std::size_t count{};
        do {
            if(count==units.size())throw "ctdb SQL: too many grouping units";
            auto const item=parse_grouping_item(p,result,depth+1);
            if(item.size!=1)throw "ctdb SQL: ROLLUP/CUBE items must be expressions or tuples";
            units[count++]=item.masks[0];
        }while(p.take(token_kind::comma));
        p.expect(token_kind::right_paren);
        return expand_grouping(std::span(units).first(count),cube);
    }
    if(grouping_tuple(p)) {
        p.expect(token_kind::left_paren);auto sets=singleton_group();
        if(!p.take(token_kind::right_paren)) {
            do {sets=sets.product(parse_grouping_item(p,result,depth+1));}while(p.take(token_kind::comma));
            p.expect(token_kind::right_paren);
        } else result.empty_grouping=true;
        return sets;
    }
    // Redundant parentheses around grouping tuples do not make row expressions.
    if(p.current.kind==token_kind::left_paren) {
        auto inner=p;inner.advance();
        if(grouping_tuple(inner)) {
            p.advance();auto sets=parse_grouping_item(p,result,depth+1);p.expect(token_kind::right_paren);return sets;
        }
    }
    ordering item;
    if(ordinal_reference(p)) {
        auto const ordinal=p.integer();
        if(ordinal<=0 || ordinal>static_cast<std::int64_t>(max_columns))throw "ctdb SQL: invalid GROUP BY ordinal";
        item.ordinal=static_cast<std::size_t>(ordinal);
    } else item.column=scalar_reference(result,parse_scalar(p,result));
    for(std::size_t i=0;i<result.grouping_count;++i) {
        auto const& previous=result.grouping_columns[i];
        if((item.ordinal && item.ordinal==previous.ordinal) || (!item.ordinal && !previous.ordinal &&
            item.column.expression==max_scalar_nodes && previous.column.expression==max_scalar_nodes &&
            item.column.identifier==previous.column.identifier && item.column.qualifier==previous.column.qualifier))
            return singleton_group(std::uint64_t{1}<<i);
    }
    if(result.grouping_count==max_columns)throw "ctdb SQL: GROUP BY exceeds 64 fields";
    auto const index=result.grouping_count++;result.grouping_columns[index]=item;
    return singleton_group(std::uint64_t{1}<<index);
}
constexpr void parse_group_by(parser& p,select_statement& result) {
    if(!p.take("group"))return;
    p.expect("by");result.distinct_grouping=p.take("distinct");if(!result.distinct_grouping)(void)p.take("all");
    auto sets=singleton_group();
    do {sets=sets.product(parse_grouping_item(p,result));}while(p.take(token_kind::comma));
    result.groups=sets;
}
constexpr void parse_select_body(parser& p,select_statement& result) {
    p.expect("select");
    result.distinct = p.take("distinct");
    parse_distinct_on(p,result);
    if (!result.distinct) p.take("all");
    do {parse_selection(p,result);} while(p.take(token_kind::comma));
    if (p.take("from")) {
    if(starts_query_source(p))parse_values_source(p,result);
    else if(p.keyword("parse_ident"))parse_scalar_source(p,result);
    else {
    parse_from(p,result);
    }
    }
    if (p.take("where")) result.where_root = parse_or(p, result, 0);
    parse_group_by(p,result);
    if (p.take("having")) {
        result.parsing_having = true;
        result.having_root = parse_or(p, result, 0);
        result.parsing_having = false;
    }
}
constexpr void lower_values_order(select_statement& result,std::size_t values_end,std::size_t values_conditions_end) {
    // VALUES exposes its generated fields as input columns to ORDER BY,
    // including nested expressions. Do not expose them inside VALUES cells.
    auto reference=[&](column_ref const& column) {
        if(!column.qualifier.size && column.expression==max_scalar_nodes)
            for(auto const& output:std::span(result.selections).first(result.selection_count))
                if(column.identifier==output.alias)return output.expression;
        return max_scalar_nodes;
    };
    for(auto& node:std::span(result.scalars).subspan(values_end,result.scalar_count-values_end)) {
        if(node.kind==scalar_kind::leaf && node.value.kind==operand_kind::column) {
            auto const column=reference(node.value.column);
            if(column!=max_scalar_nodes)node=result.scalars[column];
        }
    }
    for(auto& condition:std::span(result.conditions).subspan(values_conditions_end,result.condition_count-values_conditions_end)) {
        auto const left=reference(condition.left);
        if(left!=max_scalar_nodes)condition.left={.expression=left};
        if(condition.right.kind==operand_kind::column) {
            auto const right=reference(condition.right.column);
            if(right!=max_scalar_nodes)condition.right={.kind=operand_kind::expression,.begin=right};
        }
    }
    for(auto const& node:std::span(result.scalars).first(result.scalar_count))
        if(node.kind==scalar_kind::reduction)throw "ctdb SQL: aggregates are not allowed in VALUES";
}
constexpr void parse_order_by(parser& p,select_statement& result) {
    if(!p.take("order"))return;
    p.expect("by");
    do {
        if(result.ordering_count==max_ordering)throw "ctdb SQL: ORDER BY exceeds 8 fields";
        ordering item;
        if(ordinal_reference(p)) {
            auto const ordinal=p.integer();
            if(ordinal<=0 || ordinal>static_cast<std::int64_t>(max_columns))throw "ctdb SQL: invalid ORDER BY ordinal";
            item.ordinal=static_cast<std::size_t>(ordinal);
        } else item.column=scalar_reference(result,parse_scalar(p,result));
        if(item.ordinal && p.keyword("collate"))throw "ctdb SQL: COLLATE requires a named ORDER BY field";
        item.c_collation=parse_collation(p);
        if(p.take("using")) {
            if(p.take(token_kind::greater))item.descending=true;
            else if(!p.take(token_kind::less))throw "ctdb SQL: ORDER BY USING supports only < or >";
        } else if(p.take("desc"))item.descending=true;
        else p.take("asc");
        item.nulls_first=item.descending;
        if(p.take("nulls")) {
            if(p.take("first"))item.nulls_first=true;
            else {p.expect("last");item.nulls_first=false;}
        }
        result.ordering_columns[result.ordering_count++]=item;
    } while(p.take(token_kind::comma));
}
constexpr void parse_pagination(parser& p,select_statement& result) {
    while(p.keyword("limit") || p.keyword("offset") || p.keyword("fetch")) {
        bool const fetch=p.take("fetch");
        bool const limit=fetch || p.take("limit");
        if(!limit)p.expect("offset");
        auto& destination=limit?result.limit:result.offset;
        if(destination.specified)throw "ctdb SQL: repeated LIMIT/OFFSET";
        if(fetch) {
            if(!p.take("first"))p.expect("next");
            destination=(p.keyword("row") || p.keyword("rows"))?row_count{.specified=true,.value=1}:parse_count(p,result,true,false);
            if(!p.take("row"))p.expect("rows");
            if(p.take("with")){p.expect("ties");result.with_ties=true;}
            else p.expect("only");
            if(result.with_ties && destination.all)throw "ctdb SQL: WITH TIES count cannot be NULL";
        } else {
            destination=parse_count(p,result,limit);
            if(!limit && !p.take("row"))(void)p.take("rows");
        }
    }
}
constexpr void lower_boolean_scalars(select_statement& result) {
    for(auto& node:std::span(result.boolean_nodes.data(),result.boolean_count)) {
        if(node.kind!=boolean_kind::scalar)continue;
        if(result.condition_count==max_predicates)throw "ctdb SQL: too many predicates (limit 32)";
        auto const index=result.condition_count++;
        result.conditions[index]={scalar_reference(result,node.left),comparison::equal,{.kind=operand_kind::boolean,.integer=1},node.having,node.scalar_condition};
        result.conditions[index].pagination=result.scalars[node.left].pagination;
        node={boolean_kind::comparison,index};
    }
}
constexpr select_statement parse_select(std::string_view sql) {
    parser p(sql);
    select_statement result;
    if(p.take("values"))parse_values(p,result);
    else if(p.take("table")) {
        auto const table=p.identifier();
        result.relations[result.relation_count++]={table,table};
        result.selections[result.selection_count++]={.column={},.star=true};
    } else parse_select_body(p,result);
    auto const values_end=result.scalar_count,values_conditions_end=result.condition_count;
    parse_order_by(p,result);
    parse_pagination(p,result);
    if(result.values_alias.size)lower_values_source(result);
    else if(result.values_rows)lower_values_order(result,values_end,values_conditions_end);
    if(result.with_ties && !result.ordering_count)throw "ctdb SQL: WITH TIES requires ORDER BY";
    lower_boolean_scalars(result);
    p.finish(); return result;
}
constexpr std::string decode_string(std::string_view sql, std::size_t begin, std::size_t size) {
    if(sql[begin]=='b' || sql[begin]=='B' || sql[begin]=='x' || sql[begin]=='X')return std::string(1,sql[begin])+decode_string(sql,begin+1,size-1);
    bool const escaped=sql[begin]=='e' || sql[begin]=='E';
    std::string result;
    auto hex=[](char c)->unsigned {return c>='0' && c<='9'?c-'0':c>='a' && c<='f'?c-'a'+10:c>='A' && c<='F'?c-'A'+10:16;};
    auto add=[&](unsigned value) {if(value==0)throw "ctdb SQL: NUL in SQL string";result+=static_cast<char>(value);};
    auto unicode=[&](unsigned value) {
        if(value>0x10ffff || (value>=0xd800 && value<=0xdfff))throw "ctdb SQL: invalid Unicode escape";
        if(value<0x80)add(value);
        else if(value<0x800){add(0xc0|(value>>6));add(0x80|(value&63));}
        else if(value<0x10000){add(0xe0|(value>>12));add(0x80|((value>>6)&63));add(0x80|(value&63));}
        else {add(0xf0|(value>>18));add(0x80|((value>>12)&63));add(0x80|((value>>6)&63));add(0x80|(value&63));}
    };
    for (std::size_t i=begin+1+escaped,end=begin+size-1;i<end;++i) {
        char const c=sql[i];
        if(c=='\''){add(c);++i;}
        else if(!escaped || c!='\\')add(static_cast<unsigned char>(c));
        else {
            if(++i==end)throw "ctdb SQL: unterminated escape string";
            char const next=sql[i];
            if(next=='b')add('\b');else if(next=='f')add('\f');else if(next=='n')add('\n');
            else if(next=='r')add('\r');else if(next=='t')add('\t');
            else if(next>='0' && next<='7') {
                unsigned value=next-'0';
                for(unsigned n=1;n<3 && i+1<end && sql[i+1]>='0' && sql[i+1]<='7';++n)value=value*8+sql[++i]-'0';
                add(value&255);
            } else if(next=='x') {
                unsigned value{},n{};
                while(n<2 && i+1<end && hex(sql[i+1])<16){value=value*16+hex(sql[++i]);++n;}
                if(n)add(value);else add('x');
            } else if(next=='u' || next=='U') {
                unsigned value{};unsigned const count=next=='u'?4:8;
                for(unsigned n=0;n<count;++n){if(++i==end || hex(sql[i])==16)throw "ctdb SQL: invalid Unicode escape";value=value*16+hex(sql[i]);}
                if(value>=0xd800 && value<=0xdbff) {
                    if(i+6>=end || sql[i+1]!='\\' || sql[i+2]!='u')throw "ctdb SQL: invalid Unicode surrogate pair";
                    i+=2;unsigned low{};
                    for(unsigned n=0;n<4;++n){if(++i==end || hex(sql[i])==16)throw "ctdb SQL: invalid Unicode escape";low=low*16+hex(sql[i]);}
                    if(low<0xdc00 || low>0xdfff)throw "ctdb SQL: invalid Unicode surrogate pair";
                    value=0x10000+(value-0xd800)*1024+low-0xdc00;
                }
                unicode(value);
            } else add(static_cast<unsigned char>(next));
        }
    }
    return result;
}
} // namespace detail
} // namespace ctdb::sql
