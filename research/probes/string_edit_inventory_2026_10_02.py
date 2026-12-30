"""Retained lexical inventories for the 2026-10-02 scalar function batches.

Regenerates its snapshot from pinned source/expected SQL and current excerpt IDs.
Unassociated expected echoes remain explicit, never support verdicts.
"""
from pathlib import Path
import json,re,hashlib,collections,argparse
root=Path(__file__).resolve().parents[2]
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--script',default='strings',choices=['strings','numeric','float8','text','aggregates','groupingsets'])
args=parser.parse_args()
source=root/f'3rd_party/postgresql/source/src/test/regress/sql/{args.script}.sql'
text=source.read_text();records=[];i=start=0;standard=True;visible=[]
while i<len(text):
 if text.startswith('--',i):
  end=text.find('\n',i);end=len(text) if end<0 else end;visible.append(' '*(end-i));i=end;continue
 if text.startswith('/*',i):
  end=i+2;depth=1
  while depth:
   if text.startswith('/*',end):depth+=1;end+=2
   elif text.startswith('*/',end):depth-=1;end+=2
   else:end+=1
   assert end<=len(text)
  visible.append(' '*(end-i));i=end;continue
 if text[i] in "'\"":
  quote=text[i];unicode=bool(re.search(r"(?<![\w$])[uU]&$",text[max(0,i-3):i]))
  escape=quote=="'" and not unicode and (not standard or bool(re.search(r"(?<![\w$])[eE]$",text[max(0,i-2):i])))
  end=i+1
  while end<len(text):
   if escape and text[end]=='\\':end+=2;continue
   if text[end]==quote:
    end+=1
    if end<len(text) and text[end]==quote:end+=1;continue
    break
   end+=1
  else:raise ValueError(f'Unterminated literal at {i}')
  visible.append(' '*(end-i));i=end;continue
 if text[i]=='\\' and not ''.join(visible).strip():
  end=text.find('\n',i);end=len(text) if end<0 else end+1
  records.append({'unit':len(records)+1,'kind':'display','first_line':text.count('\n',0,i)+1,'last_line':text.count('\n',0,end-1)+1,'sql_sha256':hashlib.sha256(text[start:end].encode()).hexdigest(),'feature_indicators':['psql_display'],'editing_functions':[],'sql':text[i:end].strip()})
  start=i=end;visible=[];continue
 if text[i]=='$':
  tag=re.match(r'\$(?:[A-Za-z_][A-Za-z_0-9]*)?\$',text[i:])
  if tag:
   end=text.find(tag[0],i+len(tag[0]));assert end>=0;end+=len(tag[0]);visible.append(' '*(end-i));i=end;continue
 visible.append(text[i]);i+=1
 if text[i-1]!=';':continue
 mask=''.join(visible);sql=text[start:i];first=len(mask)-len(mask.lstrip())
 code=mask[first:];tags=[]
 for label,pattern in {
  'session_setting':r'^\s*(SET|RESET|SHOW)\b',
  'ddl_lifecycle_storage':r'^\s*(CREATE|ALTER|DROP|VACUUM)\b',
  'mutation':r'^\s*(INSERT|UPDATE|DELETE)\b',
  'unicode_or_escape_lexing':r'\b(U&|E\s*\()',
  'regex_or_similar':r'\b(regexp_\w+|SIMILAR)\b',
  'bytea_functions':r'\b(bytea|encode|decode|get_byte|set_byte|crc32c)\b',
  'format_conversion':r'\b(format|to_char|to_number|to_date)\b',
  'subquery':r'\bSELECT\b.*\bSELECT\b',
  'numeric_math':r'\b(sqrt|power|exp|ln|log|log10|factorial|numeric_inc|width_bucket|random|setseed|generate_series)\b',
  'grouping_sets':r'\b(grouping\s+sets|rollup\s*\(|cube\s*\(|grouping\s*\()',
  'explain_plan':r'^\s*EXPLAIN\b',
  'lateral_sources':r'\bLATERAL\b',
  'set_returning_sources':r'\b(generate_series|unnest|gstest_data)\s*\(',
  'statistical_aggregates':r'\b(var_pop|var_samp|variance|stddev|stddev_pop|stddev_samp)\s*\(',
  'floating_math':r'\b(sin|cos|tan|asin|acos|atan|atan2|sind|cosd|tand|asind|acosd|atand|atan2d|degrees|radians|sinh|cosh|tanh|asinh|acosh|atanh)\b',
  'binary_io_extension':r'\b(float8send|float8recv|xfloat8|float4send|float4recv|xfloat4)\b',
  'procedural_or_prepared':r'^\s*(DO|PREPARE|EXECUTE|DEALLOCATE)\b',
  'arrays_or_windows':r'\b(ARRAY|OVER|VARIADIC)\b',
  'sql_quoting':r'\b(quote_literal|quote_ident|quote_nullable)\b',
 }.items():
  if re.search(pattern,code,re.I|re.S):tags.append(label)
 if re.search(r"(?<![\w])[eE]'|\b[Uu]&['\"]",sql):tags.append('escape_or_unicode_literals')
 funcs=re.findall(r'\b(concat_ws|concat|overlay|replace|translate|reverse|repeat|lpad|rpad|round|trunc|floor|ceil|ceiling|sign|width_bucket|div|mod)\s*\(',code,re.I)
 records.append({'unit':len(records)+1,'kind':'sql','first_line':text.count('\n',0,start+first)+1,'last_line':text.count('\n',0,i-1)+1,'sql_sha256':hashlib.sha256(sql.encode()).hexdigest(),'feature_indicators':sorted(set(tags)),'editing_functions':sorted(set(f.lower() for f in funcs)),'sql':sql[first:].strip()})
 setting=re.match(r'\s*set\s+standard_conforming_strings\s*(?:to|=)\s*(on|off|default)\b',code,re.I)
 if setting:standard=setting[1].lower()!='off'
 if re.match(r'\s*reset\s+standard_conforming_strings\b',code,re.I):standard=True
 if re.match(r'\s*COPY\b.*\bFROM\s+stdin\s*;',code,re.I|re.S):
  data_start=text.find('\n',i)+1
  terminator=re.search(r'(?m)^\\\.[ \t]*$',text[data_start:])
  if data_start<=0 or terminator is None:raise ValueError('Unterminated COPY data')
  end=data_start+terminator.end()
  if end<len(text) and text[end]=='\n':end+=1
  records.append({'unit':len(records)+1,'kind':'copy_data','first_line':text.count('\n',0,data_start)+1,'last_line':text.count('\n',0,end-1)+1,'sql_sha256':hashlib.sha256(text[data_start:end].encode()).hexdigest(),'feature_indicators':['copy_stdin_fixture'],'editing_functions':[],'sql':text[data_start:end].strip()})
  i=end
 start=i;visible=[]
assert not ''.join(visible).strip(),'Unexpected executable trailing input'
expected_path=root/f'3rd_party/postgresql/source/src/test/regress/expected/{args.script}.out';expected=expected_path.read_text();cursor=0;matched=[]
for record in records:
 sql=record.pop('sql');at=expected.find(sql,cursor)
 matched.append(at)
 if at>=0:cursor=at+len(sql)
for n,record in enumerate(records):
 if matched[n]<0:record['expected_errors']=None;continue
 end=next((v for v in matched[n+1:] if v>=0),len(expected))
 record['expected_errors']=[line for line in expected[matched[n]:end].splitlines() if line.startswith('ERROR:')]
cases=json.loads((root/'tests/upstream/cases.json').read_text())['cases']
for record in records:
 record['adopted_excerpt_ids']=[c['id'] for c in cases if c['status']=='supported' and c['source']['file']==args.script+'.sql' and record['first_line']<=c['source']['first_line']<=record['last_line']]
whole_scripts=json.loads((root/'tests/upstream/whole_scripts.json').read_text())['scripts']
whole=next((entry for entry in whole_scripts if entry['source_root']=='src/test/regress' and entry['file']==args.script),None)
adoption='Complete logical script contract with recorded adaptations in whole_scripts.json.' if whole else 'This script is not adopted whole.'
result={'format':1,'source':f'src/test/regress/sql/{args.script}.sql','source_sha256':hashlib.sha256(source.read_bytes()).hexdigest(),'expected_sha256':hashlib.sha256(expected_path.read_bytes()).hexdigest(),'statement_count':sum(r['kind']=='sql' for r in records),'display_count':sum(r['kind']=='display' for r in records),'copy_data_count':sum(r['kind']=='copy_data' for r in records),'expected_echo_matches':sum(v>=0 for v in matched),'expected_error_lines':sum(line.startswith('ERROR:') for line in expected.splitlines()),'scope':'Full lexical statement inventory, including E/U&/dollar literals and changes to standard_conforming_strings. Feature indicators are triage, not support claims. Expected errors follow the pinned echo; null means no echo association. '+adoption,'statements':records}
(root/('tests/upstream/string_edit_inventory.json' if args.script=='strings' else f'tests/upstream/{args.script}_function_inventory.json')).write_text(json.dumps(result,indent=2)+'\n')
print({k:v for k,v in result.items() if k!='statements'})
print('Feature indicators:',dict(collections.Counter(tag for r in records for tag in r['feature_indicators'])))
