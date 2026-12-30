#pragma once
#include <ctdb/detail/text_ops.hpp>
#include <array>
#include <bit>
#include <charconv>
#include <cstdint>
#include <limits>

namespace ctdb::detail {
// Thompson automata provide bounded storage and linear work in subject length
// for a fixed pattern, including ambiguous repetitions and empty cycles.
inline constexpr std::size_t similar_capacity=256;
using similar_bits=std::array<std::uint64_t,similar_capacity/64>;
struct similar_range {char32_t first{},last{};};
enum class similar_kind {accept,literal,any,character_class,fork,capture_begin,capture_end};
struct similar_state {
    similar_kind kind{};
    std::uint16_t next{},other{},range_begin{},range_count{};
    char32_t value{};
    bool inverted{};
};
struct similar_program {
    std::array<similar_state,similar_capacity> states{};
    std::array<similar_range,similar_capacity> ranges{};
    std::array<similar_bits,similar_capacity> closures{};
    std::size_t size{1},range_count{};
    std::uint16_t start{};
};
struct similar_view {
    std::span<similar_state const> states;
    std::span<similar_range const> ranges;
    std::span<similar_bits const> closures;
    std::uint16_t start{};
};
constexpr similar_view view_similar(similar_program const& p) {
    return {std::span(p.states).first(p.size),std::span(p.ranges).first(p.range_count),std::span(p.closures).first(p.size),p.start};
}
consteval similar_view static_similar_view(similar_program const& p) {
    return {std::define_static_array(std::span(p.states).first(p.size)),
        std::define_static_array(std::span(p.ranges).first(p.range_count)),
        std::define_static_array(std::span(p.closures).first(p.size)),p.start};
}
enum class pattern_language {similar,regular_search,regular_start,regular_end,regular_full};
namespace similar_detail {
enum class operation {empty,literal,any,character_class,concatenate,alternate,repeat};
struct expression {
    operation op{};
    std::uint16_t first{},second{},minimum{},maximum{},range_begin{},range_count{};
    char32_t value{};
    bool inverted{};
};
inline constexpr auto unbounded=std::numeric_limits<std::uint16_t>::max();
struct syntax {
    std::string_view text;
    like_escape escape;
    pattern_language language=pattern_language::similar;
    bool top_level_alternative{};
    std::size_t position{},size{},range_count{};
    std::optional<error> issue{};
    std::array<expression,similar_capacity> expressions{};
    std::array<similar_range,similar_capacity> ranges{};
    constexpr std::uint16_t fail(error value) {if(!issue)issue=value;position=text.size();return 0;}
    constexpr char32_t peek() {
        if(position==text.size())return 0;
        auto const scalar=read_utf8(text,position);
        if(!scalar.valid)return fail(error::invalid_text_encoding);
        return scalar.value;
    }
    constexpr bool special(char32_t value) {return peek()==value && !(escape.enabled && value==escape.value);}
    constexpr bool separator() {
        if(language!=pattern_language::similar || !escape.enabled || peek()!=escape.value)return false;
        auto const next=read_utf8(text,position).next;
        return next<text.size() && read_utf8(text,next).value==U'"';
    }
    constexpr char32_t take() {auto const value=peek();if(position<text.size())position=read_utf8(text,position).next;return value;}
    constexpr std::uint16_t append(expression value) {
        if(size==expressions.size())return fail(error::invalid_regular_expression);
        expressions[size]=value;return static_cast<std::uint16_t>(size++);
    }
    constexpr void range(char32_t first,char32_t last) {
        if(first>last || range_count==ranges.size()) {fail(error::invalid_regular_expression);return;}
        ranges[range_count++]={first,last};
    }
    constexpr bool shorthand(char32_t code) {
        std::array<similar_range,4> items{};std::size_t count{};
        auto const lower=code>=U'A' && code<=U'Z'?code+32:code;
        if(lower==U'd') {items[0]={U'0',U'9'};count=1;}
        else if(lower==U's') {items[0]={9,13};items[1]={32,32};count=2;}
        else if(lower==U'w') {items={{{48,57},{65,90},{95,95},{97,122}}};count=4;}
        else return false;
        if(lower==code)for(auto const item:std::span(items).first(count))range(item.first,item.last);
        else {
            char32_t first{};
            for(auto const item:std::span(items).first(count)) {if(first<item.first)range(first,item.first-1);first=item.last+1;}
            range(first,0x10FFFF);
        }
        return true;
    }
    constexpr char32_t escaped_number(int base,std::size_t minimum,std::size_t maximum,bool quoted_first=false) {
        auto const remaining=text.substr(position,maximum);auto limit=remaining.size();
        if(escape.enabled && escape.value<128)limit=std::min(limit,remaining.find(static_cast<char>(escape.value),quoted_first?1:0));
        std::uint32_t value{};
        auto const result=std::from_chars(remaining.data(),remaining.data()+limit,value,base);
        auto const digits=static_cast<std::size_t>(result.ptr-remaining.data());
        if(result.ec!=std::errc{} || digits<minimum || value>0x7FFFFFFF)return fail(error::invalid_regular_expression);
        position+=digits;
        if(base==8 && value>255) {--position;value>>=3;}
        return static_cast<char32_t>(value);
    }
    constexpr char32_t escaped_character() {
        auto const begin=position;auto const code=take();
        switch(code) {
        case U'a':return 7;case U'b':return 8;case U'f':return 12;case U'n':return 10;
        case U'r':return 13;case U't':return 9;case U'v':return 11;
        case U'B':return U'\\';case U'e':return 27;
        case U'x':return escaped_number(16,1,255);
        case U'u':return escaped_number(16,4,4);
        case U'U':return escaped_number(16,8,8);
        default:
            if(code==U'0' || (code>=U'1' && code<=U'9' && peek()>=U'0' && peek()<=U'9' && !(escape.enabled && peek()==escape.value))) {
                position=begin;return escaped_number(8,1,3,true);
            }
            // Reject unsupported ARE assertions/backreferences rather than
            // silently interpreting them as literal characters.
            if((code>=U'a' && code<=U'z') || (code>=U'A' && code<=U'Z') || (code>=U'0' && code<=U'9'))return fail(error::invalid_regular_expression);
            return code;
        }
    }
    constexpr void named_class() {
        // C/POSIX classification, independent of host locale and signed char.
        position+=2;auto const begin=position;
        while(position<text.size() && peek()!=U':')take();
        auto const name=text.substr(begin,position-begin);
        if(take()!=U':' || take()!=U']') {fail(error::invalid_regular_expression);return;}
        if(escape.enabled && escape.value<128 && name.contains(static_cast<char>(escape.value))) {
            fail(error::invalid_regular_expression);return;
        }
        bool const alpha=name=="alpha" || name=="alnum";
        if(alpha || name=="upper")range(U'A',U'Z');
        if(alpha || name=="lower")range(U'a',U'z');
        if(name=="digit" || name=="alnum" || name=="xdigit")range(U'0',U'9');
        if(name=="xdigit") {range(U'A',U'F');range(U'a',U'f');}
        if(name=="space") {range(U'\t',U'\r');range(U' ',U' ');}
        if(name=="blank") {range(U'\t',U'\t');range(U' ',U' ');}
        if(name=="cntrl") {range(1,31);range(127,127);}
        if(name=="graph")range(33,126);
        if(name=="print")range(32,126);
        if(name=="punct") {range(33,47);range(58,64);range(91,96);range(123,126);}
        if(name!="alpha" && name!="alnum" && name!="upper" && name!="lower" && name!="digit" && name!="xdigit" && name!="space" && name!="blank" && name!="cntrl" && name!="graph" && name!="print" && name!="punct")fail(error::invalid_regular_expression);
    }
    constexpr char32_t class_character() {
        if((text.substr(position,2)=="[." && !(escape.enabled && escape.value==U'.')) ||
            (text.substr(position,2)=="[=" && !(escape.enabled && escape.value==U'='))) {
            take();auto const delimiter=take();auto value=take();
            // SQL escaping emits a backslash into the collating-element name;
            // the regex class lexer then treats that name literally.
            if(escape.enabled && value==escape.value)value=U'\\';
            if(take()!=delimiter || take()!=U']')return fail(error::invalid_regular_expression);
            return value;
        }
        auto value=take();
        if(escape.enabled && value==escape.value) {
            if(position==text.size())return fail(error::invalid_regular_expression);
            value=escaped_character();
        }
        return value;
    }
    constexpr std::uint16_t character_class() {
        expression result{.op=operation::character_class,.range_begin=static_cast<std::uint16_t>(range_count)};
        if(special(U'^')) {take();result.inverted=true;}
        bool first=true;
        while(position<text.size()) {
            if(special(U']') && !first) {take();result.range_count=static_cast<std::uint16_t>(range_count-result.range_begin);return append(result);}
            first=false;
            if(text.substr(position,2)=="[:" && !(escape.enabled && escape.value==U':')) {named_class();continue;}
            if(escape.enabled && peek()==escape.value) {
                auto const after=read_utf8(text,position).next;
                if(after<text.size() && shorthand(read_utf8(text,after).value)) {take();take();continue;}
            }
            auto const from=class_character();
            if(special(U'-') && position+1<text.size() && text[position+1]!=']') {
                take();range(from,class_character());
            } else range(from,from);
        }
        return fail(error::invalid_regular_expression);
    }
    constexpr std::uint16_t atom(unsigned depth) {
        if(depth>64 || position==text.size())return fail(error::invalid_regular_expression);
        auto const value=take();
        if(escape.enabled && value==escape.value) {
            if(position==text.size())return language==pattern_language::similar?append({}):fail(error::invalid_regular_expression);
            auto const begin=range_count;
            if(shorthand(peek())) {take();return append({.op=operation::character_class,.range_begin=static_cast<std::uint16_t>(begin),.range_count=static_cast<std::uint16_t>(range_count-begin)});}
            return append({.op=operation::literal,.value=escaped_character()});
        }
        if(value==U'(') {
            auto const child=alternative(depth+1);
            if(take()!=U')')return fail(error::invalid_regular_expression);
            return child;
        }
        if(value==U'[')return character_class();
        if(language!=pattern_language::similar) {
            if(value==U'.')return append({.op=operation::any});
            if(value==U'^' || value==U'$')return fail(error::invalid_regular_expression);
        }
        if(language==pattern_language::similar && (value==U'_' || value==U'%')) {
            auto const child=append({.op=operation::any});
            return value==U'_'?child:append({.op=operation::repeat,.first=child,.maximum=unbounded});
        }
        if(value==U'*' || value==U'+' || value==U'?' || value==U')' ||
            (value==U'{' && peek()>=U'0' && peek()<=U'9' && !(escape.enabled && peek()==escape.value)))return fail(error::invalid_regular_expression);
        return append({.op=operation::literal,.value=value});
    }
    constexpr std::uint16_t number() {
        unsigned value{};bool digit=false;
        while(peek()>=U'0' && peek()<=U'9') {
            if(escape.enabled && peek()==escape.value)return fail(error::invalid_regular_expression);
            digit=true;value=value*10+static_cast<unsigned>(take()-U'0');if(value>=similar_capacity)return fail(error::invalid_regular_expression);
        }
        if(!digit)return fail(error::invalid_regular_expression);
        return static_cast<std::uint16_t>(value);
    }
    constexpr std::uint16_t quantified(unsigned depth) {
        auto const child=atom(depth);auto const token=escape.enabled && peek()==escape.value?char32_t{}:peek();
        expression repeat{.op=operation::repeat,.first=child};
        if(token==U'*' || token==U'+' || token==U'?') {
            take();repeat.minimum=token==U'+'?1:0;repeat.maximum=token==U'?'?1:unbounded;
        } else if(token==U'{' && position+1<text.size() && text[position+1]>='0' && text[position+1]<='9' &&
            !(escape.enabled && static_cast<char32_t>(text[position+1])==escape.value)) {
            take();repeat.minimum=number();repeat.maximum=repeat.minimum;
            if(peek()==U',') {
                if(escape.enabled && escape.value==U',')return fail(error::invalid_regular_expression);
                take();repeat.maximum=peek()==U'}'?unbounded:number();
            }
            if(!special(U'}') || take()!=U'}' || repeat.maximum<repeat.minimum)return fail(error::invalid_regular_expression);
        } else return child;
        // Laziness changes capture preference, not full-match membership.
        if(special(U'?'))take();
        if(special(U'*') || special(U'+') || special(U'?') || special(U'{'))return fail(error::invalid_regular_expression);
        return append(repeat);
    }
    constexpr std::uint16_t sequence(unsigned depth) {
        std::uint16_t result{};bool empty=true;
        while(position<text.size() && !special(U'|') && !special(U')') && !separator()) {
            auto const child=quantified(depth);
            result=empty?child:append({.op=operation::concatenate,.first=result,.second=child});empty=false;
        }
        return empty?append({}):result;
    }
    constexpr std::uint16_t alternative(unsigned depth=0) {
        auto result=sequence(depth);
        while(special(U'|')) {if(depth==0)top_level_alternative=true;take();result=append({.op=operation::alternate,.first=result,.second=sequence(depth)});}
        return result;
    }
};
struct emitter {
    syntax const& tree;
    similar_program& program;
    std::optional<error> issue{};
    constexpr std::uint16_t append(similar_state value) {
        if(program.size==program.states.size()) {issue=error::invalid_regular_expression;return 0;}
        program.states[program.size]=value;return static_cast<std::uint16_t>(program.size++);
    }
    constexpr std::uint16_t emit(std::uint16_t index,std::uint16_t next) {
        if(issue)return 0;
        auto const node=tree.expressions[index];
        switch(node.op) {
        case operation::empty:return next;
        case operation::literal:return append({.kind=similar_kind::literal,.next=next,.value=node.value});
        case operation::any:return append({.kind=similar_kind::any,.next=next});
        case operation::character_class:return append({.kind=similar_kind::character_class,.next=next,.range_begin=node.range_begin,.range_count=node.range_count,.inverted=node.inverted});
        case operation::concatenate:return emit(node.first,emit(node.second,next));
        case operation::alternate:return append({.kind=similar_kind::fork,.next=emit(node.first,next),.other=emit(node.second,next)});
        case operation::repeat:
            if(node.maximum==unbounded) {
                auto const fork=append({.kind=similar_kind::fork,.next=next});
                program.states[fork].other=emit(node.first,fork);next=fork;
            } else for(auto i=node.minimum;i<node.maximum;++i)next=append({.kind=similar_kind::fork,.next=next,.other=emit(node.first,next)});
            for(std::uint16_t i=0;i<node.minimum;++i)next=emit(node.first,next);
            return next;
        }
        std::unreachable();
    }
};
constexpr bool set_bit(similar_bits& bits,std::size_t index) {
    auto const mask=std::uint64_t{1}<<(index%64);auto& word=bits[index/64];bool const absent=!(word&mask);word|=mask;return absent;
}
constexpr similar_bits closure(similar_program const& p,std::uint16_t start) {
    similar_bits visited{},result{};std::array<std::uint16_t,similar_capacity> pending{};std::size_t count{};
    set_bit(visited,start);pending[count++]=start;
    while(count) {
        auto const index=pending[--count];auto const state=p.states[index];
        if(state.kind!=similar_kind::fork) {set_bit(result,index);continue;}
        for(auto child:{state.next,state.other})if(set_bit(visited,child))pending[count++]=child;
    }
    return result;
}
}
constexpr std::expected<similar_program,error> compile_similar(std::string_view text,like_escape escape={},bool capture=false,pattern_language language=pattern_language::similar) {
    if(!valid_utf8(text))return std::unexpected(error::invalid_text_encoding);
    similar_detail::syntax tree{.text=text,.escape=escape,.language=language};
    std::array<std::uint16_t,3> parts{tree.alternative()};std::size_t count=1;
    while(tree.separator()) {
        if(count==parts.size())return std::unexpected(error::invalid_escape_usage);
        tree.take();tree.take();
        parts[count++]=tree.alternative();
    }
    if(tree.issue)return std::unexpected(*tree.issue);
    if(tree.top_level_alternative && language!=pattern_language::similar && language!=pattern_language::regular_search)return std::unexpected(error::invalid_regular_expression);
    if(tree.position!=text.size())return std::unexpected(error::invalid_regular_expression);
    similar_program program;program.range_count=tree.range_count;
    std::ranges::copy(std::span(tree.ranges).first(tree.range_count),program.ranges.begin());
    similar_detail::emitter output{tree,program,{}};
    if(capture) {
        auto const suffix=count==3?output.emit(parts[2],0):std::uint16_t{};
        auto const end=output.append({.kind=similar_kind::capture_end,.next=suffix});
        auto const middle=output.emit(parts[count==1?0:1],end);
        auto const begin=output.append({.kind=similar_kind::capture_begin,.next=middle});
        program.start=count==1?begin:output.emit(parts[0],begin);
    } else {
        auto root=parts[0];
        for(std::size_t i=1;i<count;++i)root=tree.append({.op=similar_detail::operation::concatenate,.first=root,.second=parts[i]});
        if(language!=pattern_language::similar) {
            auto wildcard=[&]{auto const any=tree.append({.op=similar_detail::operation::any});return tree.append({.op=similar_detail::operation::repeat,.first=any,.maximum=similar_detail::unbounded});};
            if(language==pattern_language::regular_search || language==pattern_language::regular_end)root=tree.append({.op=similar_detail::operation::concatenate,.first=wildcard(),.second=root});
            if(language==pattern_language::regular_search || language==pattern_language::regular_start)root=tree.append({.op=similar_detail::operation::concatenate,.first=root,.second=wildcard()});
        }
        if(tree.issue)return std::unexpected(*tree.issue);
        program.start=output.emit(root,0);
    }
    if(output.issue)return std::unexpected(*output.issue);
    for(std::size_t i=0;i<program.size;++i)program.closures[i]=similar_detail::closure(program,static_cast<std::uint16_t>(i));
    return program;
}
consteval similar_program compile_similar_literal(std::string_view text,like_escape escape={},bool capture=false) {
    auto const compiled=compile_similar(text,escape,capture);
    if(!compiled)throw capture?"ctdb SQL: invalid or excessive SUBSTRING pattern":"ctdb SQL: invalid or excessive SIMILAR TO pattern";
    return *compiled;
}
constexpr bool similar_like_pattern(std::string_view text,like_escape escape={}) {
    for(std::size_t at=0;at<text.size();) {
        auto scalar=read_utf8(text,at);if(!scalar.valid)return false;at=scalar.next;
        if(escape.enabled && scalar.value==escape.value) {
            if(at==text.size())return false;
            scalar=read_utf8(text,at);if(!scalar.valid)return false;at=scalar.next;
            if(scalar.value==U'"' || (scalar.value>=U'0' && scalar.value<=U'9') ||
                (scalar.value>=U'A' && scalar.value<=U'Z') || (scalar.value>=U'a' && scalar.value<=U'z'))return false;
        } else if(std::u32string_view(U"[]()|*+?{}").contains(scalar.value))return false;
    }
    return true;
}
constexpr status validate_similar(std::string_view text,like_escape escape={}) {
    if(similar_like_pattern(text,escape))return validate_pattern(text,escape);
    auto const compiled=compile_similar(text,escape);
    if(!compiled)return std::unexpected(compiled.error());
    return {};
}
constexpr bool similar_accepts(similar_state const& state,std::span<similar_range const> ranges,char32_t value) {
    if(state.kind==similar_kind::any)return true;
    if(state.kind==similar_kind::literal)return state.value==value;
    if(state.kind!=similar_kind::character_class)return false;
    bool const contained=std::ranges::any_of(ranges.subspan(state.range_begin,state.range_count),[&](auto const& range){return value>=range.first && value<=range.last;});
    return contained!=state.inverted;
}
constexpr bool match_similar(std::string_view text,similar_view program) {
    auto active=program.closures[program.start];auto const words=(program.states.size()+63)/64;
    for(std::size_t at=0;at<text.size();) {
        auto const scalar=read_utf8(text,at);if(!scalar.valid)return false;at=scalar.next;
        similar_bits next{};
        for(std::size_t word=0;word<words;++word)for(auto bits=active[word];bits;bits&=bits-1) {
            auto const index=word*64+static_cast<std::size_t>(std::countr_zero(bits));auto const state=program.states[index];
            if(similar_accepts(state,program.ranges,scalar.value))for(std::size_t i=0;i<words;++i)next[i]|=program.closures[state.next][i];
        }
        active=next;
        if(std::ranges::all_of(std::span(active).first(words),[](auto word){return word==0;}))return false;
    }
    return active[0]&1;
}
struct similar_capture {
    std::size_t begin,end;
    constexpr bool preferred_to(similar_capture const& other) const {
        return begin<other.begin || (begin==other.begin && end>other.end);
    }
};
// Each state has a fixed capture phase. Keeping its best boundary pair cannot
// discard a better accepting path: all future transitions are identical.
struct similar_capture_frontier {
    similar_bits active{};
    // First insertion initializes a slot; only active slots are read. Alternating
    // frontiers avoids clearing or copying these payload arrays per character.
    std::array<similar_capture,similar_capacity> values;
    constexpr void merge(similar_view program,std::uint16_t start,similar_capture value,std::size_t offset) {
        auto const& closure=program.closures[start];
        for(std::size_t word=0;word<(program.states.size()+63)/64;++word)for(auto bits=closure[word];bits;bits&=bits-1) {
            auto const index=word*64+static_cast<std::size_t>(std::countr_zero(bits));auto const state=program.states[index];
            if(state.kind==similar_kind::capture_begin || state.kind==similar_kind::capture_end) {
                auto boundary=value;
                if(state.kind==similar_kind::capture_begin)boundary.begin=offset;
                else boundary.end=offset;
                // Tags are placed between independently compiled parts, so
                // there are at most two tags and no cycle through a tag.
                merge(program,state.next,boundary,offset);
            } else if(similar_detail::set_bit(active,index) || value.preferred_to(values[index]))values[index]=value;
        }
    }
};
constexpr std::optional<std::string_view> capture_similar(std::string_view text,similar_view program) {
    std::array<similar_capture_frontier,2> frontiers;std::size_t current{};
    frontiers[current].merge(program,program.start,{},0);
    auto const words=(program.states.size()+63)/64;
    for(std::size_t at=0;at<text.size();) {
        auto const scalar=read_utf8(text,at);if(!scalar.valid)return {};at=scalar.next;
        auto const& active=frontiers[current];auto& next=frontiers[current^1];next.active={};
        for(std::size_t word=0;word<words;++word)for(auto bits=active.active[word];bits;bits&=bits-1) {
            auto const index=word*64+static_cast<std::size_t>(std::countr_zero(bits));auto const state=program.states[index];
            if(similar_accepts(state,program.ranges,scalar.value))next.merge(program,state.next,active.values[index],at);
        }
        current^=1;
        if(std::ranges::all_of(std::span(next.active).first(words),[](auto word){return word==0;}))return {};
    }
    auto const& active=frontiers[current];
    if(!(active.active[0]&1))return {};
    auto const result=active.values[0];return text.substr(result.begin,result.end-result.begin);
}
constexpr std::expected<std::optional<std::string_view>,error> capture_similar_pattern(std::string_view value,std::string_view pattern,like_escape escape) {
    if(similar_like_pattern(pattern,escape))
        return like_match<false>(value,pattern,escape)?std::optional(value):std::nullopt;
    auto const compiled=compile_similar(pattern,escape,true);
    if(!compiled)return std::unexpected(compiled.error());
    return capture_similar(value,view_similar(*compiled));
}
}
