"""Generate and verify every statement of a pinned sequential upstream script."""
import argparse
from dataclasses import dataclass
from collections import defaultdict
import hashlib
import json
import os
import re
from pathlib import Path
import subprocess
import tempfile
from run import Connection, run, canonical
from pg_cluster import connected_cluster

ROOT=Path(__file__).resolve().parents[2]

def copy_parts(text):
    """Pinned psql COPY text block; no SQL lexing is applied to payload bytes."""
    headers=statements(text,_copy_header_only=True)
    if len(headers)!=1:raise ValueError('COPY requires a header terminator')
    end=len(headers[0])-1
    command=re.sub(r'--[^\r\n]*(?:\r\n?|\n|$)|/\*.*?\*/',' ',text[:end+1],flags=re.S).strip()
    if not re.fullmatch(r'COPY\s+[a-zA-Z_][a-zA-Z_0-9]*\s+FROM\s+stdin\s*;',command,re.I):raise ValueError('Unsupported COPY header')
    at=end+1
    while at<len(text) and text[at] in ' \t':at+=1
    if text.startswith('\r\n',at):at+=2
    elif text[at:at+1] in ('\n','\r'):at+=1
    else:raise ValueError('COPY data must begin on the following line')
    match=re.search(r'^\\\.(?:\r?\n|\r|$)',text[at:],re.M)
    if not match:raise ValueError('Unterminated COPY data')
    finish=at+match.end()
    return text[:end+1],text[at:at+match.start()],finish

def statements(text, *, allow_psql_display=False, allow_copy=False, schema_displays=(), allow_dollar=False, _copy_header_only=False):
    """Split the supported SQL lexical subset without removing source bytes.

    Comments are whitespace, including nested block comments. Quotes hide all
    delimiters. Dollar strings require opt-in; unsupported psql commands fail closed;
    ordinary strings follow standard_conforming_strings=on, like the compiler.
    """
    result=[];start=0;i=0;has_code=False
    while i<len(text):
        if text[i] in ' \t\n\r\f\v':i+=1;continue
        if text.startswith('--',i):
            i+=2
            while i<len(text) and text[i] not in '\r\n':i+=1
            continue
        if text.startswith('/*',i):
            depth=1;i+=2
            while i<len(text) and depth:
                if text.startswith('/*',i):depth+=1;i+=2
                elif text.startswith('*/',i):depth-=1;i+=2
                else:i+=1
            if depth:raise ValueError('Unterminated block comment')
            continue
        c=text[i]
        if c in "'\"":
            escaped=c=="'" and i>0 and text[i-1] in 'eE' and (i==1 or not (text[i-2].isalnum() or text[i-2] in '_$'))
            quote=c;i+=1;has_code=True
            while i<len(text):
                if escaped and text[i]=='\\':i+=2;continue
                if text[i]==quote:
                    i+=1
                    if i<len(text) and text[i]==quote:i+=1;continue
                    break
                i+=1
            else:raise ValueError('Unterminated quoted token')
            continue
        if c=='\\' and allow_psql_display and not has_code:
            end=text.find('\n',i)
            end=len(text) if end<0 else end+1
            command=text[i:end].strip()
            if command!=r"\pset null '(null)'" and command not in tuple(r"\d "+name for name in schema_displays):raise ValueError('Unsupported psql command')
            result.append(text[start:end]);start=i=end;continue
        if c=='$' and allow_dollar:
            marker=re.match(r'\$(?:[A-Za-z_][A-Za-z_0-9]*)?\$',text[i:])
            if marker:
                delimiter=marker[0];end=text.find(delimiter,i+len(delimiter))
                if end<0:raise ValueError('Unterminated dollar string')
                i=end+len(delimiter);has_code=True;continue
        if c=='$' and i+1<len(text) and text[i+1].isdigit():
            i+=1;has_code=True;continue
        if c in '$\\':raise ValueError('Unsupported whole-script lexical construct')
        if c==';':
            if not has_code:raise ValueError('Empty SQL statement is unsupported')
            header=text[start:i+1]
            command=re.sub(r'--[^\r\n]*(?:\r\n?|\n|$)|/\*.*?\*/',' ',header,flags=re.S).strip()
            if re.match(r'COPY\b',command,re.I):
                if _copy_header_only:return [header]
                if not allow_copy:raise ValueError('COPY requires explicit opt-in')
                _,_,finish=copy_parts(text[start:]);finish+=start
                result.append(text[start:finish]);start=i=finish;has_code=False;continue
            result.append(header);start=i+1;has_code=False
        else:has_code=True
        i+=1
    if has_code:raise ValueError('Incomplete SQL statement')
    if result:result[-1]+=text[start:]
    return result

def load(name):
    scripts=json.loads((Path(__file__).with_name('whole_scripts.json')).read_text())['scripts']
    spec=next(s for s in scripts if s['name']==name)
    source=ROOT/'3rd_party/postgresql/source'/spec['source_root']
    file=spec['file']
    for kind in ('sql','expected'):
        path=source/kind/(file+('.sql' if kind=='sql' else '.out'))
        if hashlib.sha256(path.read_bytes()).hexdigest()!=spec[kind+'_sha256']:raise ValueError('Changed pinned script '+str(path))
    sql=statements((source/'sql'/f'{file}.sql').read_bytes().decode('utf-8'),allow_psql_display=spec.get('psql_display',False),allow_copy=spec.get('copy',False),schema_displays=spec.get('schema_displays',()),allow_dollar=spec.get('dollar_strings',False))
    if len(sql)!=len(spec['steps']):raise ValueError('Every statement must have a step')
    if fixture:=spec.get('fixture'):
        path=ROOT/'3rd_party/postgresql/source'/fixture['path']
        if hashlib.sha256(path.read_bytes()).hexdigest()!=fixture['sha256']:raise ValueError('Changed pinned fixture '+str(path))
        source=path.read_text()
        setup=statements(source) if not fixture.get('slices') else [source[a:b] for a,b in fixture['slices']]
        spec['fixture_sql']=[setup[i] for i in fixture['statements']]
        if any(len(statements(fragment))!=1 for fragment in spec['fixture_sql']):raise ValueError('Fixture fragments must be complete individual statements')
    if spec.get('fixture_only'):
        spec['tables']=[{'name':spec['table'],'sql':spec['fixture_sql'][0]}]
        spec['seed_sql']=spec['fixture_sql'][1:]
    return spec,sql

def literal(sql):
    # SQL string/identifier contents can themselves contain a C++ raw delimiter.
    for index in range(10000):
        delimiter=f'ctdb{index}'
        if ')'+delimiter+'"' not in sql:return 'R"'+delimiter+'('+sql+')'+delimiter+'"'
    raise ValueError('No available C++ raw string delimiter')

def emit_state(spec,tables,key,table):
    entry=next(t for t in tables if t['name']==table)
    if projection:=entry.get('native_state_query'):
        return '{using State=ctdb::sql::query<'+literal(projection)+',C>;require(State{}.execute(db.view(),[](auto const& row){emit("'+key+'",row);}));}'
    return 'db.get_table<"'+table+'">().for_each([](auto const& row){emit("'+key+'",row);});'

def write_if_changed(path, content):
    if not path.exists() or path.read_text()!=content:
        path.write_text(content)

def table_specs(spec):
    if 'tables' in spec:return spec['tables']
    return [{'name':spec['table'],'step':0}] if spec.get('table') else []

def state_key(spec,index,table):
    return f'{index}/state/{table}' if spec.get('named_states','tables' in spec) else f'{index}/state'

def floating_fixture(text):
    """Pinned IEEE fixture DDL only, never general CREATE TYPE/FUNCTION support."""
    command=re.sub(r'--[^\r\n]*(?:\r\n?|\n|$)',' ',text).strip()
    patterns=(r'create type xfloat[48];',
        r"create function xfloat([48])in\(cstring\) returns xfloat\1 immutable strict\s+language internal as 'int\1in';",
        r"create function xfloat([48])out\(xfloat\1\) returns cstring immutable strict\s+language internal as 'int\1out';",
        r'create type xfloat([48]) \(input = xfloat\1in, output = xfloat\1out, like = (?:float\1|no_such_type)\);',
        r'create cast \((?:xfloat4 as (?:float4|integer)|(?:float4|integer) as xfloat4)\) without function;',
        r'create cast \((?:xfloat8 as (?:float8|bigint)|(?:float8|bigint) as xfloat8)\) without function;',
        r'drop type xfloat[48] cascade;',r'SET extra_float_digits = -?[01];',r'RESET extra_float_digits;')
    if not any(re.fullmatch(pattern,command,re.I) for pattern in patterns):raise ValueError('Unsupported floating fixture contract')
    return command

def floating_queries(text,step):
    if projection:=step.get("fixture_projection"):
        table=projection["table"];columns=projection["columns"]
        if not re.fullmatch(r"[a-z_][a-z_0-9]*",table) or not columns or any(not re.fullmatch(r"[a-z_][a-z_0-9]*",c) for c in columns):raise ValueError("Invalid fixture projection")
        text,count=re.subn(r"SELECT \* FROM "+re.escape(table)+r"(?=\s*;)","SELECT "+",".join(columns)+" FROM "+table,text,flags=re.I)
        if count!=1:raise ValueError("Fixture projection requires one plain SELECT star")
    if step.get('floating_table'):
        text=re.sub(r'SELECT (f\.)?\*(?= FROM FLOAT[48]_TBL)',lambda m:'SELECT '+('f.' if m[1] else '')+'f1',text,flags=re.I)
    if not step.get('floating_bits'):return [text]
    width=step['floating_bits']
    chain=f'bits::{"integer" if width==4 else "bigint"}::xfloat{width}::float{width}'
    if text.count(chain)!=1:raise ValueError('Unexpected floating fixture cast')
    lowered=text.replace(chain,f'float{width}_from_bits(bits::{"integer" if width==4 else "bigint"})')
    # Keep the native scalar budget; each slice contains unchanged original
    # VALUES rows, in original order. The oracle executes the whole source query.
    start=lowered.index('with testdata(bits) as (values')+len('with testdata(bits) as (values')
    end=lowered.index(')\nselect',start)
    rows=list(re.finditer(r"\(x'[0-9a-f]+'\)",lowered[start:end],re.I))
    if not rows:raise ValueError('Missing floating fixture rows')
    output=[]
    for at in range(0,len(rows),96):
        batch=rows[at:at+96]
        body=lowered[start+batch[0].start():start+batch[-1].end()]
        output.append(lowered[:start]+body+lowered[end:])
    return output

def generated_units(output,spec):
    """Additional C++ translation units, shared by CMake and the generator."""
    limit=spec.get('split_steps')
    if not limit:return []
    if not isinstance(limit,int) or limit<=0:raise ValueError('split_steps must be positive')
    if 'phases' in spec:raise ValueError('Explicit catalog phases need a split layout')
    if 'restore_at' in spec:
        boundary=spec['restore_at'];sizes=(boundary,len(spec['steps'])-boundary)
        result=[]
        for phase,size in enumerate(sizes):
            path=output.with_name(output.stem+f'_phase{phase}.cpp')
            result.append(path)
            result.extend(path.with_name(path.stem+f'_part{i}.cpp') for i in range((size+limit-1)//limit))
        return result
    return [output.with_name(output.stem+f'_part{i}.cpp') for i in range((len(spec['steps'])+limit-1)//limit)]

def generated_byproducts(output,spec):
    if not spec.get('split_steps'):return []
    if 'restore_at' not in spec:return [output.with_suffix('.hpp')]
    return [output.with_name(output.stem+f'_phase{i}'+suffix) for i in range(2) for suffix in ('.hpp','.errors.json')]

@dataclass(frozen=True)
class SegmentSource:
    header:str
    prefix:tuple[str,...]
    blocks:tuple[str,...]
    suffix:tuple[str,...]

def write_segments(output,spec,source):
    header=source.header
    namespace='ns_'+output.stem;shared=output.with_suffix('.hpp')
    units=generated_units(output,spec)
    database=f'ctdb::transactional_database<C,32768,{",".join(str(spec.get("capacity",4)) for _ in table_specs(spec) or [None])}>'
    include_end=header.index('using ')
    declarations=''.join(f'void part{i}(Database&,std::string const&);\n' for i in range(len(units)))
    write_if_changed(shared,'#pragma once\n'+header[:include_end]+f'namespace {namespace} {{\n'+header[include_end:]+f'using Database={database};\n'+declarations+'}\n')
    limit=spec['split_steps']
    for i,path in enumerate(units):
        body='\n'.join(source.blocks[i*limit:(i+1)*limit])
        write_if_changed(path,f'#include "{shared.name}"\nnamespace {namespace} {{\nvoid part{i}(Database& db,[[maybe_unused]] std::string const& path){{\n'+body+'\n}\n}\n')
    prefix=list(source.prefix)
    prefix[0]=prefix[0].replace(spec.get('function','int main'),'void run_impl',1)
    calls=[f'part{i}(db,path);' for i in range(len(units))]
    wrapper=spec.get('function','int main')+f'(int argc,char** argv){{{namespace}::run_impl(argc,argv);}}\n'
    write_if_changed(output,f'#include "{shared.name}"\nnamespace {namespace} {{\n'+'\n'.join(prefix+calls+list(source.suffix))+'\n}\n'+wrapper)

def generate(output,name,spec=None,sql=None):
    if spec is None:spec,sql=load(name)
    if 'phases' in spec:
        parts=[];ends=0
        for index,scope in enumerate(spec['phases']):
            begin,end=scope['begin'],scope['end']
            if begin!=ends or not begin<end<=len(sql):raise ValueError('Phases must partition every statement')
            ends=end
            phase={key:value for key,value in spec.items() if key not in ('phases','tables','fixture','seed_sql')}
            phase.update(scope);phase['steps']=spec['steps'][begin:end];phase['offset']=begin;phase['named_states']=True;phase['initial_state']=False;phase['function']='void run'
            phase['tables']=[dict(entry,**({'step':entry['step']-begin} if 'step' in entry else {})) for entry in scope['tables']]
            phase['seed_sql']=[sql[at] for at in scope.get('seed_steps',[])]
            path=output.with_name(output.stem+f'_phase{index}.cpp');generate(path,name+f'_phase{index}',phase,sql[begin:end])
            if json.loads(path.with_suffix('.errors.json').read_text()):raise ValueError('Phase binding probes need a scoped catalog')
            source=path.read_text();body=source.index('using ');parts.append(f'namespace phase{index} {{\n'+source[body:]+'\n}')
        if ends!=len(sql):raise ValueError('Phases omit statements')
        source='#include <ctdb/storage_api.hpp>\n#include "support.hpp"\n#include "allocation_probe.hpp"\n'+'\n'.join(parts)
        source+='\nint main(int argc,char** argv){'+''.join(f'phase{i}::run(argc,argv);' for i in range(len(parts)))+'}\n'
        write_if_changed(output,source);write_if_changed(output.with_suffix('.errors.json'),'[]\n');return
    if 'restore_at' in spec:
        boundary=spec['restore_at']
        if not 0<boundary<len(sql) or spec['steps'][boundary-1]['kind']!='drop':
            raise ValueError('A restored scope must start at CREATE and end at DROP')
        if len(table_specs(spec))!=1 or not spec.get('fixture_sql'):
            raise ValueError('A restored scope requires one table and its pinned fixture')
        creation=table_specs(spec)[0]['step']
        if not creation<boundary or spec['steps'][creation]['kind']!='create' or any(step['kind'] not in ('query','query_error') for step in spec['steps'][:creation]):
            raise ValueError('Only queries may precede the temporary CREATE')
        parts=[]
        for index,(begin,end) in enumerate(((0,boundary),(boundary,len(sql)))):
            phase={key:value for key,value in spec.items() if key not in ('restore_at','fixture')}
            phase['steps']=spec['steps'][begin:end];phase['offset']=begin;phase['named_states']='tables' in spec
            if index:
                phase['tables']=[{'name':spec['table'],'sql':spec['fixture_sql'][0]}]
                phase['seed_sql']=spec['fixture_sql'][1:]
            phase['temporary_scope']=index==0
            phase['function']=f'void run_{name}_phase{index}' if spec.get('split_steps') else 'void run'
            path=output.with_name(output.stem+f'_phase{index}.cpp')
            generate(path,name+f'_phase{index}',phase,sql[begin:end])
            if json.loads(path.with_suffix('.errors.json').read_text()):raise ValueError('Scoped binding-error probes need an explicit catalog')
            if spec.get('split_steps'):parts.append(f'void run_{name}_phase{index}(int,char**);')
            else:
                source=path.read_text();body=source.index('using ')
                parts.append(f'namespace phase{index} {{\n'+source[body:]+'\n}')
        calls=''.join(f'run_{name}_phase{i}(argc,argv);' for i in range(2)) if spec.get('split_steps') else 'phase0::run(argc,argv);phase1::run(argc,argv);'
        write_if_changed(output,'#include <ctdb/storage_api.hpp>\n#include "support.hpp"\n#include "allocation_probe.hpp"\n'+'\n'.join(parts)+'\nint main(int argc,char** argv){'+calls+'}\n')
        write_if_changed(output.with_suffix('.errors.json'),'[]\n')
        return
    tables=table_specs(spec);capacity=spec.get('capacity',4)
    header='#include <ctdb/storage_api.hpp>\n#include "support.hpp"\n#include "allocation_probe.hpp"\n'
    definitions=[]
    for index,table in enumerate(tables):
        step=table.get('step');alias=f'T{index}'
        table_sql=table.get('native_sql',table.get('sql',sql[step] if step is not None else ''))
        if step is not None and spec['steps'][step]['kind']=='create_as':
            header+=f'using {alias}=ctdb::sql::create_table_as<{literal(sql[step])},ctdb::sql::catalog<{",".join(definitions)}>>;\n'
        else:header+=f'using {alias}=ctdb::sql::create_table<{literal(table_sql)},{spec.get("text_bytes",10000)}>;\n'
        definitions.append(alias)
    if not definitions:
        header+='using T0=ctdb::sql::create_table<"CREATE TABLE whole_owner(id INTEGER PRIMARY KEY)">;\n'
        definitions=['T0']
    if 'temporary_scope' in spec:
        header+=f'static_assert(T0::definition.temporary=={str(spec["temporary_scope"]).lower()});\n'
    header+=f'using C=ctdb::sql::catalog<{",".join(definitions)}>;\n'
    capacities=','.join(str(capacity) for _ in definitions)
    lines=[header,spec.get('function','int main')+'(int argc,char** argv){require(argc==3);',
           f'auto const path=std::string(argv[1])+"/whole-{name}.wal";',
           'bool const preallocated=std::string_view(argv[2])=="preallocated";',
           '{allocation_probe::scope allocations;',
           f'ctdb::transactional_database<C,32768,{capacities}> db(ctdb::wal_options{{.preallocate_bytes=preallocated?65536ul:0ul}});',
           'require(db.create(path));']
    active=[t['name'] for t in tables if 'sql' in t]
    for seed in spec.get('seed_sql',[]):
        lines+=['{',f'using Seed=ctdb::sql::statement<{literal(seed)},C>;',f'Seed::workspace<{capacity}> work;', 'require(Seed{}.execute(db,{},work,[](auto){require(false);}));','}']
    if spec.get('offset') and spec.get('initial_state',True):
        for table in active:
            key=state_key(spec,spec['offset']-1,table)
            lines.append(emit_state(spec,tables,key,table))
    blocks=[];prefix_end=len(lines);date_order="mdy"
    for i,(step,text) in enumerate(zip(spec['steps'],sql,strict=True)):
        block_start=len(lines)
        kind=step['kind'];label=i+spec.get('offset',0);lines.append('{')
        table=step.get('table',spec.get('table'))
        if kind in ('create','create_as'):
            table=next(t['name'] for t in tables if t.get('step')==i)
            active.append(table)
            if spec.get('split_steps'):lines.append(f'[[maybe_unused]] constexpr std::string_view original_sql={literal(text)};')
        if kind=='temporal_fixture':
            order=temporal_fixture(text,date_order)
            date_order=order
            lines.append(f'[[maybe_unused]] constexpr std::string_view fixture_sql={literal(text)};')
        elif kind=='float_fixture':
            command=floating_fixture(text)
            lines.append(f'[[maybe_unused]] constexpr std::string_view fixture_sql={literal(text)};')
            if command.lower().startswith('set extra_float_digits'):
                digits=int(command.split('=')[1].strip(' ;'))
                lines.append(f'upstream_float_digits={digits};')
            elif command.lower().startswith('reset extra_float_digits'):lines.append('upstream_float_digits=1;')
            else:
                lines.append('static_assert(std::numeric_limits<float>::is_iec559 && std::numeric_limits<double>::is_iec559 && sizeof(float)==4 && sizeof(double)==8);')
                if step.get('sqlstate'):
                    if step['sqlstate']!='42704' or 'like = no_such_type' not in command.lower():raise ValueError('Unsupported floating fixture failure')
                    lines.append('static_assert(!std::ranges::contains(std::array{std::string_view("float4"),std::string_view("float8"),std::string_view("integer"),std::string_view("bigint")},std::string_view("no_such_type")));')
        elif kind=='schema_contract':
            if text.strip()!=r"\d "+table:raise ValueError('Unsupported schema display contract')
            index=next(j for j,t in enumerate(tables) if t['name']==table)
            lines.append(f'[[maybe_unused]] constexpr std::string_view display_sql={literal(text)};')
            lines.append(f'static_assert(T{index}::definition.size=={step["columns"]});')
            for column in step['bits']:
                lines.append(f'static_assert(ctdb::detail::bit_capacity(ctdb::detail::scalar_type(std::meta::type_of(^^T{index}::row_type::{column["name"]})))=={column["width"]});')
                lines.append(f'static_assert(ctdb::detail::bit_varying(ctdb::detail::scalar_type(std::meta::type_of(^^T{index}::row_type::{column["name"]})))=={str(column["varying"]).lower()});')
                lines.append(f'static_assert(ctdb::sql::detail::default_of(^^T{index}::row_type::{column["name"]}).kind==ctdb::sql::detail::default_kind::text);')
        elif kind=='identifier_contract':
            lines.append(f'[[maybe_unused]] constexpr std::string_view procedural_sql={literal(text)};')
            for query in identifier_queries(text):
                lines += ['{',f'using Q=ctdb::sql::query<{literal(query)},C>;',
                          f'require(Q{{}}.execute(db.view(),[](auto const& row){{emit("{label}/result",row);}}));','}']
        elif kind=='loop_contract':
            query=loop_query(text)
            lines.append(f'[[maybe_unused]] constexpr std::string_view procedural_sql={literal(text)};')
            lines += [f'using Q=ctdb::sql::query<{literal(query)},C>;',
                      f'require(Q{{}}.execute(db.view(),[](auto const& row){{emit("{label}/result",row);}}));']
        elif kind in ('create','display'):pass
        elif kind=='drop':
            if not re.fullmatch(r"(?:\s|--[^\r\n]*(?:\r\n?|\n|$))*DROP\s+TABLE\s+"+re.escape(table)+r"\s*;\s*",text,re.IGNORECASE):raise ValueError("Unsupported lifecycle statement")
            active.remove(table)
            if spec.get('split_steps'):lines.append(f'[[maybe_unused]] constexpr std::string_view original_sql={literal(text)};')
        elif kind=='index_contract':
            command=re.sub(r'--[^\n]*(?:\n|$)','',text).strip()
            match=re.fullmatch(r'CREATE INDEX (\w+) ON (\w+) USING (btree|hash) \((\w+)\);',command,re.IGNORECASE)
            if not match or match[2].lower()!=table or match[3].lower()!=step['method'] or match[4].lower()!=step['column']:
                raise ValueError('Unsupported index contract adaptation')
            index=next(j for j,t in enumerate(tables) if t['name']==table)
            lines.append(f'[[maybe_unused]] constexpr std::string_view index_sql={literal(text)};')
            lines.append(f'verify_index_contract<^^T{index}::row_type::{step["column"]},{capacity}>(db.get_table<"{table}">());')
        elif kind=='error':
            lines.append('// Expected compile-time binding rejection; no edit is executed.')
        elif kind in ('query','query_error','plan_contract'):
            if kind=='plan_contract':
                lines.append(f'[[maybe_unused]] constexpr std::string_view explain_sql={literal(text)};')
                text=explain_query(text)
            if step.get('floating_bits') or step.get('floating_table') or step.get('fixture_projection'):lines.append(f'[[maybe_unused]] constexpr std::string_view original_sql={literal(text)};')
            for chunk,query in enumerate(floating_queries(text,step)):
                lines += ['{',f'using Q=ctdb::sql::configured_query<{literal(query)},C,ctdb::date_order::{date_order}>;' if spec.get('date_settings') else f'using Q=ctdb::sql::query<{literal(query)},C>;',f'std::array<Q::workspace_type,{capacity}> work;']
                if kind in ('query','plan_contract'):
                    lines += [f'require(Q{{}}.execute(db.view(),[](auto const& row){{emit("{label}/result",row);}},work));']
                    if chunk==0:lines += [f'emit_types<Q::result_type>("{label}/types");']
                else:
                    lines += ['auto const failed=Q{}.execute(db.view(),[](auto const&){require(false);},work);',f'require(!failed && failed.error()==ctdb::error::{step["record_error"]});']
                lines += ['}']
        elif kind in ('mutation','mutation_error','copy','create_as'):
            if kind=='create_as':
                index=next(j for j,t in enumerate(tables) if t.get('step')==i)
                lines.append(f'using Op=T{index}::population<C>;')
            else:lines.append(f'using Op=ctdb::sql::{"copy_from" if kind=="copy" else "statement"}<{literal(text)},C>;')
            lines += [f'Op::workspace<{capacity}> work;',
                      f'auto const before=db.get_table<"{table}">().size();',
                      'auto const result=Op{}.execute(db,{},work,[](auto){require(false);});']
            if kind=='mutation_error':lines.append(f'require(!result && result.error().record==ctdb::error::{step["record_error"]});')
            else:lines.append('require(result);')
            if 'affected' in step:lines.append(f'require(work.stages.current.pending.size()=={step["affected"]});')
            lines.append(f'require(static_cast<std::ptrdiff_t>(db.get_table<"{table}">().size())-static_cast<std::ptrdiff_t>(before)=={step.get("delta",0)});')
        else:raise ValueError(kind)
        for table in active:
            key=state_key(spec,label,table)
            lines.append(emit_state(spec,tables,key,table))
        if spec.get('verify_persistence') and kind=='mutation':
            lines+=['require(db.compact());require(db.close());require(db.open(path));']
            for table in active:lines.append(emit_state(spec,tables,f'{label}/reopen/{table}',table))
        lines+=['}'];blocks.append('\n'.join(lines[block_start:]))
    suffix_start=len(lines)
    lines+=['require(db.close());require(::unlink(path.c_str())==0);',
            'require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);','}','}']
    output.parent.mkdir(parents=True,exist_ok=True)
    if spec.get('split_steps'):write_segments(output,spec,SegmentSource(header,tuple(lines[1:prefix_end]),tuple(blocks),tuple(lines[suffix_start:])))
    else:write_if_changed(output,'\n'.join(lines)+'\n')
    errors=[dict(index=i,source=header+f'[[maybe_unused]] constexpr std::string_view original_sql={literal(sql[i])};\nctdb::sql::{"query" if step.get("query") else "statement"}<{literal(step.get("probe_sql",sql[i]))},C> rejected;\n',diagnostic=step['diagnostic'])
            for i,step in enumerate(spec['steps']) if step['kind']=='error']
    write_if_changed(output.with_suffix('.errors.json'),json.dumps(errors)+'\n')

def explain_query(text):
    """Plan-only contract: execute the original query, not PG plan display text."""
    command=re.sub(r'--[^\r\n]*(?:\r\n?|\n|$)',' ',text).strip()
    match=re.fullmatch(r'EXPLAIN\s*\(COSTS\s+OFF\)\s+(SELECT\b.*)',command,re.I|re.S)
    if not match:raise ValueError('Unsupported EXPLAIN contract')
    query=match[1]
    if len(statements(query))!=1:raise ValueError('EXPLAIN must contain exactly one query')
    return query

def temporal_fixture(text,order):
    """Compile-time input policy, ISO output, UTC clock; no dynamic SQL session."""
    command=re.sub(r'--[^\r\n]*(?:\r\n?|\n|$)',' ',text).strip()
    match=re.fullmatch(r'SET datestyle TO (iso|ymd|dmy|mdy);',command,re.I)
    if match:return order if match[1].lower()=='iso' else match[1].lower()
    if re.fullmatch(r'RESET datestyle;',command,re.I):return 'mdy'
    raise ValueError('Unsupported temporal session fixture')

def identifier_queries(text):
    """Pinned two-notice fixture, not general procedural execution."""
    command=re.sub(r'--[^\r\n]*(?:\r\n?|\n|$)',' ',text).strip()
    match=re.fullmatch(r"DO \$\$\s*DECLARE r text\[\];\s*BEGIN\s*r := parse_ident\(('(?:[^']|'')*')\);\s*RAISE NOTICE '%', format\('%I\.%I', r\[1\], r\[2\]\);\s*r := parse_ident\(('(?:[^']|'')*')\);\s*RAISE NOTICE '%', format\('%I\.%I', r\[1\], r\[2\]\);\s*END;\s*\$\$;",command,re.I)
    if not match:raise ValueError('Unsupported identifier procedural fixture')
    return [f"SELECT format('%I.%I',r[1],r[2]) AS notice FROM parse_ident({value}) AS r" for value in match.groups()]

def loop_query(text):
    """One recorded fixture adaptation; this does not implement PL/pgSQL."""
    command=re.sub(r'--[^\r\n]*(?:\r\n?|\n|$)',' ',text).strip()
    match=re.fullmatch(r"DO \$\$\s*DECLARE\s+i int;\s*BEGIN\s*FOR i IN ([0-9_]+)\.\.([0-9_]+) LOOP\s*RAISE NOTICE 'i = %', i;\s*END LOOP;\s*END \$\$;",command,re.I)
    if not match:raise ValueError('Unsupported procedural fixture contract')
    return f'SELECT i FROM generate_series({match[1]}, {match[2]}) AS t(i)'

def verify(args):
    spec,sql=load(args.script)
    if os.geteuid()==0:return 77
    with tempfile.TemporaryDirectory(dir='/dev/shm',prefix='ctdb-whole-') as temporary:
        root=Path(temporary)
        compiler=[args.compiler,'-std=c++26','-freflection','-fsyntax-only','-I',str(ROOT/'include'),'-I',str(ROOT/'tests/upstream'),'-I',str(ROOT/'tests')]
        if bool(args.module_mapper)!=bool(args.module_dir):raise ValueError('Module probes require both a mapper and its build directory')
        if args.module_mapper:
            mapper=Path(args.module_mapper).resolve()
            if not mapper.is_file():raise ValueError('Missing module mapper: '+str(mapper))
            compiler+=['-fmodules-ts','-DCTDB_USE_MODULES','-fmodule-mapper='+str(mapper)]
        for error in json.loads(Path(args.errors).read_text()):
            probe=root/f'error-{error["index"]}.cpp';probe.write_text(error['source'])
            rejected=subprocess.run(compiler+[str(probe)],cwd=args.module_dir,capture_output=True,text=True,timeout=60)
            if rejected.returncode==0 or 'internal compiler error' in rejected.stderr.lower() or error['diagnostic'] not in rejected.stderr:
                raise AssertionError('Expected binding rejection was not verified: '+rejected.stderr)
        with connected_cluster(args.initdb,args.pg_ctl,Connection,root=root) as (_,pg):
            expected={};active=[t['name'] for t in table_specs(spec) if 'sql' in t]
            for setup in spec.get('postgres_setup',[])+spec.get('fixture_sql',[]):pg.execute(setup)
            for i,(step,text) in enumerate(zip(spec['steps'],sql,strict=True)):
                if step['kind']=='float_fixture':floating_fixture(text)
                if step['kind']=='temporal_fixture':temporal_fixture(text,'mdy')
                result=[] if step['kind'] in ('display','schema_contract') else pg.execute(text,step.get('sqlstate'))
                if step['kind']=='identifier_contract':
                    identifier_queries(text)
                    if pg.notices!=step['notices']:raise AssertionError('Identifier fixture notices changed')
                    expected[f'{i}/result']=[[['notice',notice]] for notice in pg.notices]
                if step['kind']=='loop_contract':
                    loop_query(text)
                    notices=[]
                    for notice in pg.notices:
                        match=re.fullmatch(r'i = (-?[0-9]+)',notice)
                        if not match:raise AssertionError('Unexpected procedural NOTICE: '+notice)
                        notices.append([['i',int(match[1])]])
                    if notices!=step['rows']:raise AssertionError('Procedural fixture notices changed')
                    expected[f'{i}/result']=notices
                if step['kind']=='plan_contract':
                    if not result or pg.last_types!=[['QUERY PLAN',25]]:raise AssertionError('EXPLAIN did not produce a plan')
                    result=pg.execute(explain_query(text))
                if step['kind'] in ('query','plan_contract'):
                    expected[f'{i}/result']=result;expected[f'{i}/types']=[pg.last_types]
                    if (result if step.get('ordered') else canonical(result))!=(step['rows'] if step.get('ordered') else canonical(step['rows'])):raise AssertionError('Upstream expected result changed')
                if step['kind'] in ('mutation','copy','create_as') and pg.last_affected!=str(step.get('affected',abs(step['delta']))):raise AssertionError('Mutation count mismatch')
                if step['kind'] in ('create','create_as'):active.append(next(t['name'] for t in table_specs(spec) if t.get('step')==i))
                if step['kind']=='drop' and i+1!=spec.get('restore_at'):active.remove(step.get('table',spec.get('table')))
                for table in active:
                    query=next((entry.get('state_query') for entry in table_specs(spec) if entry['name']==table),None)
                    expected[state_key(spec,i,table)]=pg.execute(query or f'SELECT * FROM {table}')
                    if spec.get('verify_persistence') and step['kind']=='mutation':expected[f'{i}/reopen/{table}']=expected[state_key(spec,i,table)]
            for layout in ('append','preallocated'):
                actual=defaultdict(list)
                for line in run([args.executable,root,layout]).splitlines():
                    key,row=json.loads(line)
                    if key not in expected:raise AssertionError('Unexpected output '+key)
                    actual[key].append(row)
                mismatches=[]
                for key,rows in expected.items():
                    ordered=key.endswith('/result') and spec['steps'][int(key.split('/')[0])].get('ordered')
                    if (actual[key] if ordered else canonical(actual[key]))!=(rows if ordered else canonical(rows)):
                        mismatches.append(f'{layout}: mismatch at {key}: ctdb={repr(actual[key])[:1000]}, PostgreSQL={repr(rows)[:1000]}')
                if mismatches:raise AssertionError(f'{len(mismatches)} mismatches:\n'+'\n'.join(mismatches[:10]))
                print(f'{layout}: {spec["source_root"]}/sql/{spec["file"]}.sql complete logical coverage, {sum(step['kind'] not in ('display','schema_contract') for step in spec['steps'])}/{sum(step['kind'] not in ('display','schema_contract') for step in spec['steps'])} SQL statements; {sum(step['kind'] in ('display','schema_contract') for step in spec['steps'])} display commands; adaptations: {spec["adaptations"]}')

    return 0

def main():
    parser=argparse.ArgumentParser();parser.add_argument('--output',type=Path)
    parser.add_argument('--script',required=True);parser.add_argument('--list-units',action='store_true');parser.add_argument('--list-byproducts',action='store_true')
    for name in ('executable','errors','compiler','initdb','pg-ctl','module-mapper','module-dir'):parser.add_argument('--'+name)
    args=parser.parse_args()
    if args.list_units or args.list_byproducts:
        spec,_=load(args.script)
        files=generated_units(args.output,spec) if args.list_units else generated_byproducts(args.output,spec)
        print(';'.join(map(str,files)));return 0
    if args.output:generate(args.output,args.script);return 0
    return verify(args)
if __name__=='__main__':raise SystemExit(main())
