"""Inventory the complete pinned PostgreSQL release; never infer SQL support.

Default: regenerate JSON and Markdown. --check: verify source hashes and require
both generated inventories to be current. No network or PostgreSQL server needed.
"""
import argparse
from collections import Counter, defaultdict
import hashlib
import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
VENDOR = ROOT / '3rd_party/postgresql'
SOURCE = VENDOR / 'source'
MANIFEST = ROOT / 'tests/upstream/cases.json'
JSON_OUTPUT = ROOT / 'tests/upstream/inventory.json'
REPORT = ROOT / 'docs/POSTGRESQL_TEST_INVENTORY.md'
TEST_COMPONENTS = {'test', 'tests', 't', 'sql', 'expected', 'specs', 'regress'}

# Triage of files, not claims that all statements in a file are supported.
AUDIT_NOW = set('''aggregates boolean case expressions int2 int4 int8 numeric
insert insert_conflict update delete returning with sequence identity constraints
foreign_key join select select_distinct select_having limit text strings char varchar
collate transactions errors'''.split())
NEXT_FEATURES = set('''subselect union select_distinct_on groupingsets window
create_cast create_index create_table alter_table copy copy2 copydml copyselect
copyencoding date time timetz timestamp timestamptz interval float4 float8 numeric_big
uuid json jsonb jsonpath jsonb_jsonpath sqljson sqljson_queryfuncs sqljson_jsontable
arrays rowtypes domain enum prepare truncate merge generated_stored generated_virtual
functional_deps select_implicit'''.split())


def family(path):
    parts = Path(path).parts
    if path.startswith('src/test/'):
        if parts[2] == 'modules' and len(parts) > 3:
            return '/'.join(parts[:4])
        return '/'.join(parts[:3])
    if path.startswith('contrib/'):
        return '/'.join(parts[:2])
    if path.startswith(('src/bin/', 'src/interfaces/', 'src/pl/', 'src/tools/')):
        return '/'.join(parts[:3])
    return '/'.join(parts[:-1])


def is_test_asset(path):
    return bool(set(Path(path).parts[:-1]) & TEST_COMPONENTS)


def kind(path):
    p = Path(path)
    if p.suffix == '.sql' and ('sql' in p.parts or '/ecpg/test/' in path):
        return 'sql_script'
    if p.suffix == '.source' and '/regress/input/' in path:
        return 'sql_template'
    if p.suffix == '.spec' and 'specs' in p.parts:
        return 'isolation_spec'
    if p.suffix == '.pl' and 't' in p.parts:
        return 'tap_script'
    if p.suffix == '.pgc' and '/ecpg/test/' in path:
        return 'ecpg_program'
    if p.suffix in ('.c', '.cpp') and ('/libpq/test/' in path or '/test/examples/' in path):
        return 'client_program'
    if 'expected' in p.parts or '/regress/output/' in path:
        return 'expected_output'
    if 'schedule' in p.name:
        return 'schedule'
    return 'support'


def triage(path, asset_kind):
    stem = Path(path).stem
    if path.startswith('src/test/regress/sql/'):
        if stem in AUDIT_NOW:
            return 'P0', 'Audit existing/adjacent semantics; mixed unsupported statements need case review.'
        if stem in NEXT_FEATURES:
            return 'P1', 'Common feature backlog; extract cases as each prerequisite lands.'
        return 'P2', 'Broader PostgreSQL compatibility; statement-level prerequisites unreviewed.'
    if asset_kind == 'isolation_spec':
        return 'P1', 'Concurrency/MVCC/locking harness required; inspect single-transaction invariants now.'
    if path.startswith('src/test/recovery/'):
        return 'P0', 'Review durability scenarios now; port invariants to ctdb crash harness, not PostgreSQL WAL machinery.'
    if path.startswith(('src/bin/pg_dump/', 'src/bin/pgbench/')):
        return 'P1', 'Logical migration/workload adapter required; retain original command/protocol expectations.'
    return 'P2', 'Requires suite-specific adaptation or PostgreSQL server/client/extension infrastructure; unreviewed.'


def build_inventory():
    provenance = json.loads((VENDOR / 'SOURCE_TREE.json').read_text())
    expected = provenance['files']
    actual = {p.relative_to(SOURCE).as_posix() for p in SOURCE.rglob('*') if p.is_file()}
    if actual != set(expected):
        raise ValueError(f'Source tree changed: missing={sorted(set(expected)-actual)}, extra={sorted(actual-set(expected))}')
    for path, digest in expected.items():
        if hashlib.sha256((SOURCE / path).read_bytes()).hexdigest() != digest:
            raise ValueError(f'Upstream checksum changed: {path}')
    paths = sorted(expected)
    assets = [p for p in paths if is_test_asset(p)]
    schedules = []
    scheduled_by = defaultdict(list)
    for path in assets:
        if kind(path) != 'schedule':
            continue
        for line_number, line in enumerate((SOURCE/path).read_text(errors='replace').splitlines(), 1):
            match = re.match(r'\s*test:\s*(.*)', line)
            if not match:
                continue
            for name in match[1].split('#', 1)[0].split():
                owner = str(Path(path).parent)
                candidates = [f'{owner}/sql/{name}.sql', f'{owner}/specs/{name}.spec', f'{owner}/input/{name}.source', f'{owner}/{name}.pgc', f'{owner}/{name}.c']
                resolved = [p for p in candidates if p in expected]
                schedules.append(dict(schedule=path, line=line_number, name=name, sources=resolved))
                for source in resolved:
                    scheduled_by[source].append(dict(path=path, line=line_number))
    cases = json.loads(MANIFEST.read_text())['cases']
    adopted = defaultdict(list)
    for case in cases:
        source = case['source']
        path = 'src/test/regress/sql/' + source['file']
        original = '\n'.join((SOURCE/path).read_text().splitlines()[source['first_line']-1:source['last_line']])
        if original != source['sql']:
            raise ValueError(f'Case provenance mismatch: {case["id"]}')
        adopted[path].append(dict(id=case['id'], status=case['status'], first_line=source['first_line'],
                                 last_line=source['last_line'], expected_sqlstate=case.get('expected_error','00000'), sql_adapted=case.get('sql',original)!=original, sql_adaptation=case['sql_adaptation']))
    outputs_by_family = defaultdict(list)
    for path in assets:
        if kind(path) == 'expected_output':
            outputs_by_family[family(path)].append(path)
    units = []
    unit_kinds = {'sql_script', 'sql_template', 'isolation_spec', 'tap_script', 'ecpg_program', 'client_program'}
    for path in assets:
        asset_kind = kind(path)
        if asset_kind not in unit_kinds:
            continue
        priority, reason = triage(path, asset_kind)
        owner = family(path)
        stem = Path(path).stem
        expected_outputs = [p for p in outputs_by_family[owner] if (Path(p).stem==stem or re.fullmatch(re.escape(stem)+r'_\d+',Path(p).stem))]
        units.append(dict(path=path, family=owner, kind=asset_kind, priority=priority,
                          review='selected_excerpts_only' if path in adopted else 'unreviewed',
                          rationale=reason, expected_outputs=expected_outputs,
                          schedules=scheduled_by[path], adopted_cases=adopted[path]))
    counts = Counter(kind(p) for p in assets)
    return dict(format=1, version=provenance['version'], archive_sha256=provenance['archive_sha256'],
                scope='Complete source-release file census; test units are scripts/programs, not individual assertions or proven supported SQL statements.',
                source_files=len(paths), test_assets=len(assets), asset_kinds=dict(sorted(counts.items())),
                whole_scripts=json.loads((ROOT / "tests/upstream/whole_scripts.json").read_text())["scripts"],
                unit_count=len(units), adopted_case_status=dict(sorted(Counter(c['status'] for c in cases).items())),
                sql_adaptations=dict(sorted(Counter(c['sql_adaptation'] for c in cases if c['status']=='supported').items())),
                blocked_sql_adaptations=dict(sorted(Counter(c['sql_adaptation'] for c in cases if c['status']=='blocked').items())),
                units=units, schedules=schedules,
                support_assets=[p for p in assets if kind(p) not in unit_kinds])


def markdown(data):
    lines = ['# PostgreSQL 18.3 test inventory', '',
             'Generated by `python3 tools/inventory_postgres.py`; verify with `--check`.', '',
             f'The complete pinned source release is local: **{data["source_files"]:,} files**. '
             f'The structural census identifies **{data["test_assets"]:,} test assets**, including '
             f'**{data["unit_count"]:,} SQL scripts/templates, isolation specifications, TAP scripts and client programs**.', '',
             '**These are file counts, not SQL-statement/assertion counts or a compatibility percentage.** '
             'A file can contain setup, many assertions, expected errors, psql commands and unsupported features. '
             'Unreviewed never means supported. Whole scripts have separate complete logical coverage with recorded adaptations; no unchanged pg_regress transcript pass is claimed.', '',
             'All source files are preserved and hashed, including files outside recognized test directories. '
             'Test discovery uses directory names (`test`, `tests`, `t`, `sql`, `expected`, `specs`, `regress`); '
             'inline tests outside these directories remain available in the full source tree but are not counted as separate test units. '
             'Build files and fixture dependencies remain alongside their suites. Explicit schedules are indexed; '
             'Make/Meson conditionals and dependencies are not interpreted as a universal runnable schedule.', '',
             'See [the adoption/risk plan](POSTGRESQL_TEST_ADOPTION.md) and '
             '[machine-readable inventory](../tests/upstream/inventory.json). '
             '[cases.json](../tests/upstream/cases.json) records excerpt adaptations; [whole_scripts.json](../tests/upstream/whole_scripts.json) records complete logical scripts.', '',
             '## Counts', '', '| Asset kind | Files |', '|---|---:|']
    lines += [f'| {key} | {value:,} |' for key,value in data['asset_kinds'].items()]
    lines += ['', '## Complete logical scripts', '', '| Script | SQL statements | Adaptations |', '|---|---:|---|']
    lines += [f'| {script["source_root"]}/sql/{script["file"]}.sql | {sum(step["kind"] not in ("display","schema_contract") for step in script["steps"])} | {"; ".join(script["adaptations"])} |' for script in data['whole_scripts']]
    lines += ['', '## Adopted SQL fidelity', '',
              'These categories count supported excerpts only and describe SQL text, not fixture fidelity. Blocked entries are excluded and retained separately in the JSON. Even unchanged SQL uses the recorded bounded fixtures. The separate whole-script manifest covers every statement sequentially with explicit adaptations.', '',
              '| SQL adaptation | Statements |', '|---|---:|']
    lines += [f'| {key} | {value} |' for key,value in data['sql_adaptations'].items()]
    lines += ['', 'Naming-only adaptations are no longer necessary. Source rewrites retain expressions while replacing unsupported source syntax; statement extraction omits surrounding DDL, EXPLAIN or inheritance. Reduced coverage changes part of the original operation. Details remain in each manifest entry.', '']
    lines += ['', '## Suite index' , '', '| Suite | Units | P0 review | P1 review | Adopted excerpts |', '|---|---:|---:|---:|---:|']
    families = defaultdict(list)
    for unit in data['units']:
        families[unit['family']].append(unit)
    for name, units in sorted(families.items()):
        count = Counter(u['priority'] for u in units)
        adopted = sum(sum(c['status']=='supported' for c in u['adopted_cases']) for u in units)
        lines.append(f'| `{name}` | {len(units)} | {count["P0"]} | {count["P1"]} | {adopted} |')
    lines += ['', '## Complete test-unit index', '',
              'P0: review existing behavior/durability now. P1: common feature or concurrency/migration backlog. '
              'P2: broader compatibility and infrastructure. Priorities are triage, not support verdicts. '
              'Expected-output links and schedule line references are recorded in the JSON.', '']
    for name, units in sorted(families.items()):
        lines += [f'### {name}', '', '| Local upstream source | Kind | Priority | Review |', '|---|---|---|---|']
        for unit in units:
            path = unit['path']
            adopted = ', '.join(c['id']+': '+c['status'] for c in unit['adopted_cases'])
            lines.append(f'| [{path.removeprefix(name+"/")}](../3rd_party/postgresql/source/{path}) | {unit["kind"]} | {unit["priority"]} | {adopted or "unreviewed"} |')
        lines += ['']
    unresolved = [s for s in data['schedules'] if not s['sources']]
    lines += ['## Schedule resolution', '', f'{len(data["schedules"])} schedule entries; {len(unresolved)} have no direct SQL/spec/template match.', '',
              'Unresolved entries are retained in the JSON and require build-rule/dependency review; they are not silently dropped.', '']
    return '\n'.join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    data = build_inventory()
    outputs = {JSON_OUTPUT:json.dumps(data,indent=2)+'\n', REPORT:markdown(data)}
    for path, content in outputs.items():
        if args.check:
            if not path.exists() or path.read_text()!=content:
                raise ValueError(f'Stale inventory: {path.relative_to(ROOT)}; run python3 tools/inventory_postgres.py')
        else:
            path.write_text(content)
    print(f'{data["source_files"]} verified source files; {data["test_assets"]} test assets; {data["unit_count"]} test units; adopted cases {data["adopted_case_status"]}')


if __name__=='__main__':
    main()
