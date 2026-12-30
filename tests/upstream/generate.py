"""Generate compile-time SQL fixtures from an audited, pinned manifest."""
import argparse
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parent
UPSTREAM = ROOT.parent.parent / '3rd_party/postgresql'

def load():
    provenance = json.loads((UPSTREAM / 'SOURCE.json').read_text())
    for file, expected in provenance['files'].items():
        if hashlib.sha256((UPSTREAM / 'source/src/test/regress/sql' / file).read_bytes()).hexdigest() != expected:
            raise ValueError(f'Upstream checksum changed: {file}')
    cases = json.loads((ROOT / 'cases.json').read_text())['cases']
    if len({c['id'] for c in cases}) != len(cases):
        raise ValueError('Duplicate case ID')
    for c in cases:
        if 'expect_unique_join' in c and (c['kind']!='query' or type(c['expect_unique_join']) is not bool):
            raise ValueError(f'Invalid unique join expectation: {c["id"]}')
        if 'expect_unique_lookup' in c and (c['kind']!='query' or type(c['expect_unique_lookup']) is not bool):
            raise ValueError(f'Invalid unique lookup expectation: {c["id"]}')
        if 'order_key_indexes' in c:
            keys=c['order_key_indexes']
            if not c['ordered'] or not keys or len(set(keys))!=len(keys) or any(type(i) is not int or i<0 for i in keys):
                raise ValueError(f'Invalid peer ordering keys: {c["id"]}')
        adaptation=c['sql_adaptation']
        if adaptation not in ('unchanged','fixture','source_rewrite','statement_extraction','collation','reduced_coverage'):
            raise ValueError(f'Unknown adaptation category: {c["id"]}')
        if (adaptation=='unchanged') != (c['sql']==c['source']['sql']):
            raise ValueError(f'Incorrect unchanged SQL classification: {c["id"]}')
        src = c['source']
        lines = (UPSTREAM / 'source/src/test/regress/sql' / src['file']).read_text().splitlines()
        if '\n'.join(lines[src['first_line'] - 1:src['last_line']]) != src['sql']:
            raise ValueError(f'Provenance mismatch: {c["id"]}')
        if 'expected_error' in c and c['expected_error'] not in ('22003', '22012', '22001', '22007', '22008', '22011', '22023', '22004', '2201G', '2201F', '22025', '2200C', '2201B', '22P02', '23514', '23505', '23503', '21000'):
            raise ValueError(f'Unsupported error SQLSTATE: {c["id"]}')
        if c['status'] == 'supported':
            for t in tables(c):
                if len(t['rows']) > t['capacity']:
                    raise ValueError(f'Seed rows exceed table capacity: {c["id"]}/{t["table"]}')
        if c['status'] not in ('supported', 'blocked'):
            raise ValueError(f'Unrecognized status: {c["id"]}')
    return cases

def tables(c):
    return [c, *c.get('additional_tables', [])]

def state_key(c, index, kind):
    return c['id'] + '/' + kind + (('/' + tables(c)[index]['table']) if index else '')

def ddl(c):
    fields = [f'{f["name"]} {f["type"]} ' + ('PRIMARY KEY' if f.get('primary_key') else '' if f.get('nullable') else 'NOT NULL') + ((' DEFAULT ' + f['default_sql']) if 'default_sql' in f else '') for f in c['columns']]
    return f'CREATE TABLE {c["table"]} (' + ', '.join([*fields,*c.get('constraints',[])]) + ')'

def literal(v):
    if v is None: return 'std::nullopt'
    if isinstance(v, str): return json.dumps(v)
    if isinstance(v, bool): return 'true' if v else 'false'
    if v == -(1 << 63): return 'std::numeric_limits<std::int64_t>::min()'
    if isinstance(v, int): return str(v)
    raise ValueError(f'Unsupported seed type: {v!r}')

def field_literal(v, column):
    temporal=column['type'].lower().split('(')[0].split()[0]
    if isinstance(v,str) and temporal in ('float8','double'):
        return f'*ctdb::floating_value::parse({json.dumps(v)})'
    if isinstance(v,str) and temporal in ('float4','real'):
        return f'*ctdb::real_value::parse({json.dumps(v)})'
    if isinstance(v,str) and temporal in ('numeric','decimal'):
        return f'*ctdb::decimal_value::parse({json.dumps(v)})'
    if isinstance(v,str) and temporal in ('date','time','timestamp'):
        parser={'date':'date_input','time':'time_input','timestamp':'timestamp_input'}[temporal]
        return f'*ctdb::detail::{parser}({json.dumps(v)})'
    return literal(v)

def case_lines(c):
    name = 'case_' + c['id']
    lines = []
    relations = tables(c)
    lines += [f'void {name}(char const* root, bool preallocated) {{']
    lines += [f'using Definition{i} = ctdb::sql::create_table<{json.dumps(ddl(t))}, {t["text_bytes"]}>;' for i,t in enumerate(relations)]
    lines += ['using Schema = ctdb::sql::catalog<' + ','.join(f'Definition{i}' for i in range(len(relations))) + '>;',
              f'using Operation = ctdb::sql::{"query" if c["kind"] == "query" else "statement"}<{json.dumps(c["sql"])}, Schema>;',
              f'ctdb::transactional_database<Schema, 16384, {", ".join(str(t["capacity"]) for t in relations)}> db(ctdb::wal_options{{.preallocate_bytes=preallocated?65536ul:0ul}});',
              f'auto path = std::string(root) + "/{c["id"]}.wal";',
              'require(db.create(path)); require(db.begin());']
    if 'expect_unique_join' in c:
        lines += [f'static_assert(Operation::uses_unique_key_join=={str(c["expect_unique_join"]).lower()});']
    if 'expect_unique_lookup' in c:
        lines += [f'static_assert(Operation::uses_unique_key_lookup=={str(c["expect_unique_lookup"]).lower()});']
    for t in relations:
        for row in t['rows']:
            lines.append(f'require(db.insert<{json.dumps(t["table"])}>({{{", ".join(field_literal(v,col) for v,col in zip(row,t["columns"],strict=True))}}}));')
    lines += ['require(db.commit());', f'std::size_t emitted{{}}; auto output=[&](auto const& row){{++emitted; emit({json.dumps(c["id"]+"/result")},row);}};']
    if c['kind'] == 'query':
        lines += [f'std::array<Operation::workspace_type,{c.get("workspace_capacity",c["capacity"])}> work;', 'auto result=Operation{}.execute(db.view(),output,work);']
    else:
        lines += [f'Operation::workspace<{c["capacity"]}> work;', 'auto result=Operation{}.execute(db,{},work,output);']
    lines += [f'check_result(result,{json.dumps(c.get("expected_error","00000"))},emitted);']
    if 'expected_error' not in c:
        lines += [f'emit_operation_types<Operation>({json.dumps(c["id"]+"/result_types")});']
    for i,t in enumerate(relations):
        lines += [f'emit_types<Definition{i}::row_type>({json.dumps(state_key(c,i,"state_types"))});',
                  f'db.get_table<{json.dumps(t["table"])}>().for_each([](auto const& row){{emit({json.dumps(state_key(c,i,"state"))},row);}});']
    lines += ['require(db.close()); require(::unlink(path.c_str())==0);', '}']
    return lines


def write_source(output, lines):
    output.parent.mkdir(parents=True, exist_ok=True)
    content = '\n'.join(lines) + '\n'
    if not output.exists() or output.read_text() != content:
        output.write_text(content)


def generate(output, cases_per_unit=32, case_prefix=None):
    if cases_per_unit < 0:
        raise ValueError('cases_per_unit must be nonnegative')
    cases = load()
    if case_prefix is not None:
        cases=[c for c in cases if c["id"].startswith(case_prefix)]
        if not cases:raise ValueError("No cases match prefix: "+case_prefix)
    prelude = ['#include <ctdb/api.hpp>', '#include "support.hpp"']
    functions = ['case_' + c['id'] for c in cases if c['status'] == 'supported']
    lines = list(prelude)
    if cases_per_unit:
        # Partition the manifest, including blocked entries, so CMake can know
        # all outputs at configure time without duplicating support decisions.
        for index, begin in enumerate(range(0, max(1, len(cases)), cases_per_unit)):
            unit = list(prelude)
            for c in cases[begin:begin + cases_per_unit]:
                if c['status'] == 'supported':
                    unit += case_lines(c)
            write_source(output.with_name(f'{output.stem}_{index}.cpp'), unit)
        lines += [f'void {name}(char const*, bool);' for name in functions]
    else:
        for c in cases:
            if c['status'] == 'supported':
                lines += case_lines(c)
    lines += ['int main(int argc,char** argv){ if(argc!=3)return 2; bool preallocated=std::string_view(argv[2])=="preallocated";']
    lines += [f'{f}(argv[1],preallocated);' for f in functions]
    lines += ['}']
    write_source(output, lines)

if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--output', required=True, type=Path)
    parser.add_argument('--cases-per-unit', type=int, default=32, help='Manifest entries per translation unit; 0 keeps the monolithic comparison')
    parser.add_argument("--case-prefix",help="Generate a focused batch from the same audited manifest")
    args = parser.parse_args()
    generate(args.output, args.cases_per_unit, args.case_prefix)
