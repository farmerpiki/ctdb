"""Boundary checks: disabled SQL must never become an executable statement."""
from pathlib import Path
import unittest
import json
from whole_script import load, literal, statements, generate, copy_parts, loop_query, identifier_queries, floating_fixture, floating_queries, generated_units, generated_byproducts, temporal_fixture, explain_query
import tempfile


class ScriptBoundaries(unittest.TestCase):
    def test_temporal_settings_and_plan_contracts_are_narrow(self):
        self.assertEqual(temporal_fixture("SET datestyle TO dmy;", "mdy"), "dmy")
        self.assertEqual(temporal_fixture("SET datestyle TO iso;", "dmy"), "dmy")
        self.assertEqual(temporal_fixture("RESET datestyle;", "dmy"), "mdy")
        for sql in ("SET datestyle TO sql;", "SET TIME ZONE 'UTC';", "SET datestyle TO dmy; SELECT 1;"):
            with self.assertRaises(ValueError):temporal_fixture(sql, "mdy")
        self.assertEqual(explain_query("EXPLAIN (COSTS OFF) SELECT 1;"), "SELECT 1;")
        for sql in ("EXPLAIN ANALYZE SELECT 1;", "EXPLAIN (COSTS ON) SELECT 1;", "EXPLAIN (COSTS OFF) SELECT 1; SELECT 2;", "EXPLAIN (COSTS OFF) DELETE FROM t;"):
            with self.assertRaises(ValueError):explain_query(sql)

    def test_date_and_lsn_preserve_whole_sources_and_policies(self):
        for name,count in (("date",271),("pg_lsn",31)):
            spec,sql=load(name);self.assertEqual(len(sql),count)
            with tempfile.TemporaryDirectory(dir='/tmp') as directory:
                output=Path(directory)/'whole.cpp';generate(output,name)
                combined='\n'.join(path.read_text() for path in [output]+generated_units(output,spec)+generated_byproducts(output,spec))
                combined+='\n'+'\n'.join(error['source'] for error in json.loads(output.with_suffix('.errors.json').read_text()))
                for text in sql:self.assertIn(text,combined)
                self.assertIn('require(db.compact())',combined)
                if name=='date':
                    for order in ('mdy','dmy','ymd'):self.assertIn('ctdb::date_order::'+order,combined)
                else:self.assertIn('constexpr std::string_view explain_sql=',combined)

    def test_split_scripts_keep_one_database_per_catalog_and_every_statement(self):
        for name in ('float4','float8'):
            with self.subTest(script=name),tempfile.TemporaryDirectory(dir='/tmp') as directory:
                output=Path(directory)/'whole.cpp';spec,sql=load(name);generate(output,name)
                units=generated_units(output,spec);byproducts=generated_byproducts(output,spec)
                self.assertTrue(all(path.exists() for path in units+byproducts))
                drivers=[path for path in [output]+units if '_part' not in path.stem]
                catalogs=2 if 'restore_at' in spec else 1
                self.assertEqual(sum(path.read_text().count(' db(ctdb::wal_options') for path in drivers),catalogs)
                combined='\n'.join(path.read_text() for path in [output]+units+byproducts if path.suffix!='.json')
                for statement in sql:self.assertIn(statement,combined)
                for part in (path for path in units if '_part' in path.stem):
                    self.assertIn('Database& db',part.read_text())
                    self.assertNotIn(' db(ctdb::wal_options',part.read_text())

    def test_name_money_contracts_preserve_all_sources(self):
        for name,count in (('name',40),('money',109)):
            spec,sql=load(name);self.assertEqual(len(sql),count)
            with tempfile.TemporaryDirectory(dir='/tmp') as directory:
                output=Path(directory)/'whole.cpp';generate(output,name)
                combined='\n'.join(path.read_text() for path in [output]+generated_units(output,spec)+generated_byproducts(output,spec))
                for text in sql:self.assertIn(text,combined)
        spec,sql=load('name');body=sql[22]
        self.assertEqual(len(identifier_queries(body)),2)
        for changed in (body.replace('r[2]','r[3]'),body.replace("'%I.%I'","'%s'"),body.replace('END;','SELECT 1; END;')):
            with self.assertRaises(ValueError):identifier_queries(changed)
        self.assertEqual(floating_queries('SELECT * FROM money_data;',{'fixture_projection':{'table':'money_data','columns':['m']}}),['SELECT m FROM money_data;'])
        for table in ('money_data; SELECT 1','missing'):
            with self.assertRaises(ValueError):floating_queries('SELECT * FROM money_data;',{'fixture_projection':{'table':table,'columns':['m']}})

    def test_dollar_quotes_require_opt_in_and_keep_body_opaque(self):
        for delimiter in ('$$','$body$'):
            text=f"DO {delimiter}SELECT ';'; -- $1 /* unfinished\n{delimiter}; SELECT 2;"
            with self.subTest(delimiter=delimiter):
                with self.assertRaises(ValueError):statements(text)
                chunks=statements(text,allow_dollar=True)
                self.assertEqual(len(chunks),2)
                self.assertEqual(''.join(chunks),text)
                with self.assertRaises(ValueError):statements(f'DO {delimiter}unclosed;',allow_dollar=True)

    def test_parameters_are_preserved_for_compiler_validation(self):
        for parameter in ('$1','$1a','$2147483648','$0_1'):
            text=f'PREPARE p1 AS SELECT {parameter};'
            self.assertEqual(statements(text),[text])

    def test_numerology_preserves_fixtures_and_rejected_sources(self):
        spec,sql=load('numerology')
        self.assertEqual(len(sql),89)
        self.assertEqual(spec['seed_sql'],spec['fixture_sql'][1::2])
        with tempfile.TemporaryDirectory(dir='/tmp') as directory:
            output=Path(directory)/'whole.cpp';generate(output,'numerology')
            source=output.read_text();errors=json.loads(output.with_suffix('.errors.json').read_text())
            for i,(step,text) in enumerate(zip(spec['steps'],sql,strict=True)):
                if step['kind']=='drop':continue
                if step['kind']=='error':
                    probe=next(error['source'] for error in errors if error['index']==i)
                    self.assertIn(text,probe)
                    self.assertIn(step.get('probe_sql',text),probe)
                else:self.assertIn(text,source)
            for text in spec['fixture_sql']:self.assertIn(text,source)

    def test_procedural_contract_rejects_unrecorded_bodies(self):
        spec,sql=load('numerology')
        text=next(text for step,text in zip(spec['steps'],sql,strict=True) if step['kind']=='loop_contract')
        self.assertIn('generate_series(1_001, 1_003)',loop_query(text))
        for changed in (text.replace('NOTICE','WARNING'),text.replace('END LOOP;','SELECT 99; END LOOP;'),text.replace('i int','i text')):
            with self.assertRaises(ValueError):loop_query(changed)

    def test_copy_payload_preserves_delimiters_and_disabled_sql(self):
        text="-- header ; punctuation\nCOPY t FROM stdin;\na;'/* comment $ \\!\tb\n\\.\nSELECT 2;"
        with self.assertRaises(ValueError):statements(text)
        chunks=statements(text,allow_copy=True)
        self.assertEqual(len(chunks),2)
        self.assertEqual(''.join(chunks),text)
        header,payload,end=copy_parts(chunks[0])
        self.assertTrue(header.endswith('stdin;'))
        self.assertEqual(payload,"a;'/* comment $ \\!\tb\n")
        self.assertEqual(end,len(chunks[0]))

    def test_copy_requires_delimited_terminator_and_supported_header(self):
        for text in ("COPY t FROM stdin;\na\n", "COPY t FROM stdin;\na\n\\. junk\n", "COPY t FROM stdin;value\n\\.\n", "COPY t FROM '/etc/passwd';", "COPY t FROM stdin WITH CSV;\nx\n\\.\n"):
            with self.subTest(text=text),self.assertRaises(ValueError):statements(text,allow_copy=True)

    def test_schema_display_requires_named_contract_opt_in(self):
        text="\\d bit_defaults\nSELECT 1;"
        with self.assertRaises(ValueError):statements(text,allow_psql_display=True)
        self.assertEqual(''.join(statements(text,allow_psql_display=True,schema_displays=('bit_defaults',))),text)
        with self.assertRaises(ValueError):statements("\\d wrong\n",allow_psql_display=True,schema_displays=('bit_defaults',))

    def test_catalog_phases_preserve_all_sql_and_lifecycle(self):
        spec,sql=load('bit')
        with tempfile.TemporaryDirectory(dir='/tmp') as directory:
            output=Path(directory)/'whole.cpp';generate(output,'bit')
            source=output.read_text()
            for step,statement in zip(spec['steps'],sql,strict=True):
                if step['kind'] not in ('drop',):self.assertIn(statement,source)
            for scope in spec['phases']:
                for seed in scope.get('seed_steps',[]):self.assertIn(sql[seed],source)
            for field,value in (('begin',1),('end',len(sql)+1)):
                invalid=json.loads(json.dumps(spec));invalid['phases'][0][field]=value
                with self.assertRaises(ValueError):generate(output,'bit',invalid,sql)

    def test_complete_sources_are_preserved(self):
        scripts=json.loads(Path(__file__).with_name('whole_scripts.json').read_text())['scripts']
        for entry in scripts:
            name=entry['name']
            with self.subTest(script=name):
                spec, chunks=load(name)
                source=Path(__file__).resolve().parents[2]/'3rd_party/postgresql/source'/spec['source_root']/'sql'/f'{spec["file"]}.sql'
                self.assertEqual(''.join(chunks), source.read_bytes().decode('utf-8'))
                self.assertEqual(len(chunks), len(spec['steps']))

    def test_restored_scope_preserves_both_schemas_and_fixture(self):
        for name in ('varchar','char'):
            spec,sql=load(name)
            with tempfile.TemporaryDirectory(dir='/tmp') as directory:
                output=Path(directory)/'whole.cpp';generate(output,name)
                source=output.read_text()
                self.assertIn('definition.temporary==true',source)
                self.assertIn('definition.temporary==false',source)
                for step,statement in zip(spec['steps'],sql,strict=True):
                    if step['kind']!='drop':self.assertIn(statement,source)
                for statement in spec['fixture_sql']:self.assertIn(statement,source)
                self.assertIn(f"{spec['restore_at']-1}/state",source)
                for boundary in (0,len(sql),1):
                    invalid=spec|{'restore_at':boundary}
                    with self.assertRaises(ValueError):generate(output,name,invalid,sql)

    def test_fixture_only_script_preserves_setup_and_sql(self):
        for name in ('int4','int2','text'):
            with self.subTest(name=name),tempfile.TemporaryDirectory(dir='/tmp') as directory:
                spec,sql=load(name)
                output=Path(directory)/'whole.cpp';generate(output,name)
                source=output.read_text()
                errors=json.loads(output.with_suffix('.errors.json').read_text())
                for step,statement in zip(spec['steps'],sql,strict=True):
                    if step['kind']=='error':
                        self.assertTrue(any(statement in error['source'] for error in errors))
                    else:self.assertIn(statement,source)
                for statement in spec['fixture_sql']:self.assertIn(statement,source)
                self.assertIn(f'0/state/{name}_tbl',source)

    def test_display_command_is_explicit_and_preserves_source(self):
        text="SELECT NULL;\n-- display only\n\\pset null '(null)'\nSELECT NULL;"
        with self.assertRaises(ValueError):statements(text)
        chunks=statements(text,allow_psql_display=True)
        self.assertEqual(len(chunks),3)
        self.assertEqual(''.join(chunks),text)

    def test_display_opt_in_does_not_enable_other_commands(self):
        for text in ("\\! touch /tmp/should-not-exist\n", "\\pset null 'other'\n", "SELECT 1\n\\pset null '(null)'\n;"):
            with self.subTest(text=text),self.assertRaises(ValueError):
                statements(text,allow_psql_display=True)

    def test_comments_cannot_execute_sql(self):
        text="/* SELECT 'disabled'; /* ' unmatched quote; */ */ SELECT 1; -- SELECT 2;\n/* SELECT 3; */"
        self.assertEqual(statements(text), [text])

    def test_quotes_hide_comment_and_statement_delimiters(self):
        first="""SELECT 'a; /* -- ''b' AS "x;""/*--";"""
        second=' SELECT 2;'
        self.assertEqual(statements(first+second), [first,second])

    def test_index_adaptation_preserves_source_and_checks_metadata(self):
        for name in ('macaddr','macaddr8'):
            spec,sql=load(name)
            with self.subTest(script=name),tempfile.TemporaryDirectory(dir='/tmp') as directory:
                output=Path(directory)/'whole.cpp';generate(output,name)
                source=output.read_text()
                self.assertIn('verify_index_contract<',source)
                for at,step in enumerate(spec['steps']):
                    if step['kind']!='index_contract':continue
                    self.assertIn(sql[at],source)
                    for field,bad in (('column','missing'),('method','gin'),('table','missing')):
                        changed=json.loads(json.dumps(spec));changed['steps'][at][field]=bad
                        with self.assertRaises((ValueError,KeyError)):
                            generate(output,name,changed,sql)

    def test_backslashes_are_data_in_standard_strings(self):
        text="SELECT '\\'; SELECT 2;"
        self.assertEqual(statements(text), ["SELECT '\\';", ' SELECT 2;'])

    def test_comment_only_sources(self):
        for text in ('', ' \t\n', '-- SELECT 1;', "/* SELECT 'x'; /* nested */ */"):
            with self.subTest(text=text):self.assertEqual(statements(text), [])

    def test_line_endings(self):
        for newline in ('\n', '\r', '\r\n'):
            with self.subTest(newline=newline):
                first='SELECT 1;'
                second='-- SELECT 99;'+newline+'SELECT 2;'
                self.assertEqual(statements(first+second), [first,second])

    def test_rejects_incomplete_input(self):
        for text in ("SELECT 'x", 'SELECT "x', 'SELECT 1', 'SELECT 1; /* open',
                     'SELECT /* /* nested */ 1;', 'SELECT 1; SELECT 2 -- missing terminator', '\u00a0'):
            with self.subTest(text=text), self.assertRaises(ValueError):statements(text)

    def test_escape_strings_preserve_delimiters(self):
        text=r"SELECT E'a\'; /* ; */'; SELECT E'\\';"
        chunks=statements(text)
        self.assertEqual(len(chunks),2)
        self.assertEqual(''.join(chunks),text)
        with self.assertRaises(ValueError):statements("SELECT E'a"+chr(92))

    def test_rejects_unsupported_lexical_modes(self):
        for text in ('SELECT $$a;b$$;', '\\echo SELECT 1;', ';'):
            with self.subTest(text=text), self.assertRaises(ValueError):statements(text)

    def test_floating_adapter_preserves_every_bit_pattern(self):
        import re
        for name in ('float4','float8'):
            spec,sql=load(name)
            for step,text in zip(spec['steps'],sql,strict=True):
                if step['kind']=='float_fixture':floating_fixture(text)
                if not step.get('floating_bits'):continue
                chunks=floating_queries(text,step)
                original=re.findall(r"x'[0-9a-f]+'",text,re.I)
                actual=[v for chunk in chunks for v in re.findall(r"x'[0-9a-f]+'",chunk,re.I)]
                self.assertEqual(original,actual)
                self.assertTrue(all(len(re.findall(r"x'[0-9a-f]+'",chunk,re.I))<=96 for chunk in chunks))
        text="SELECT * FROM pg_input_error_info('1e400','float4');"
        self.assertEqual(floating_queries(text,{'floating_table':True}),[text])
        with self.assertRaises(ValueError):floating_fixture('CREATE FUNCTION arbitrary() RETURNS INTEGER;')
        with self.assertRaises(ValueError):floating_fixture("create function xfloat4in(cstring) returns xfloat4 immutable strict language internal as 'int8in';")
        for cast in ('xfloat4 as float8','bigint as xfloat4','integer as xfloat8'):
            with self.subTest(cast=cast),self.assertRaises(ValueError):floating_fixture(f'create cast ({cast}) without function;')

    def test_raw_cpp_literal_delimiter_collision(self):
        text="SELECT ')ctdb0\"; /* literal */';"
        self.assertEqual(literal(text),'R"ctdb1('+text+')ctdb1"')


if __name__=='__main__':unittest.main()
