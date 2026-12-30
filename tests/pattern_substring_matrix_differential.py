"""Deterministic SQL pattern SUBSTRING grammar matrix against isolated PostgreSQL.

Each native probe also asserts zero C/C++ allocations, including error paths.
These generated combinations are additional checks, not adopted upstream cases.
"""
import argparse
import ctypes.util
import itertools
import json
import os
from pathlib import Path
import subprocess
import sys

ROOT=Path(__file__).resolve().parent
sys.path.insert(0,str(ROOT/'upstream'))
from run import Connection,run
from pg_cluster import connected_cluster

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ('executable','initdb','pg_ctl'):
        parser.add_argument('--'+name.replace('_','-'),required=True)
    args=parser.parse_args()
    if os.geteuid()==0 or not ctypes.util.find_library('pq'):
        print('SKIP: PostgreSQL requires a non-root user and libpq')
        return 77
    parts=['','%','_','a','a*','a*?','(a|aa)*','a|b','a?','[ab]*','[^b]*','é','🙂','[é🙂]*']
    patterns=['#"'.join(parts) for parts in itertools.product(parts,repeat=3)]
    patterns+=['%','a%','a#"%','a#"%#"b#"x','[','a{300}','a**','%#"a*?#"%','[#"]*#"%#"%',None]
    subjects=['','a','b','ab','aa','aba','abba','aaaa','abc','aé🙂b','é🙂','🙂é',None]
    escapes=['#','',None,'xx']
    cases=list(itertools.product(subjects,patterns,escapes))
    output=subprocess.run([args.executable,'--pattern-probe'],input=''.join('\t'.join('\\N' if value is None else value for value in case)+'\n' for case in cases),text=True,capture_output=True,check=True,timeout=150).stdout.splitlines()
    if len(output)!=len(cases):raise AssertionError(f'Expected {len(cases)} native answers, got {len(output)}')
    mismatches=[]
    with connected_cluster(args.initdb,args.pg_ctl,Connection,prefix='ctdb-capture-matrix-',port=55440) as (_, connection):
        lib=connection.lib
        def literal(value):return 'NULL' if value is None else "'"+value.replace("'","''")+"'"
        for case,actual in zip(cases,output,strict=True):
            subject,pattern,escape=case
            sql='SELECT substring('+literal(subject)+' SIMILAR '+literal(pattern)+' ESCAPE '+literal(escape)+')'
            result=lib.PQexec(connection.conn,sql.encode())
            if not result:raise RuntimeError(lib.PQerrorMessage(connection.conn).decode())
            try:
                status=lib.PQresultStatus(result)
                if status==2:expected='N' if lib.PQgetisnull(result,0,0) else 'V'+lib.PQgetvalue(result,0,0).decode()
                elif status==7:expected=lib.PQresultErrorField(result,ord('C')).decode()
                else:raise AssertionError(f'Unexpected PostgreSQL status {status}')
            finally:lib.PQclear(result)
            if actual!=expected:mismatches.append({'case':case,'actual':actual,'expected':expected})

    if mismatches:raise AssertionError(f'{len(mismatches)} SQL pattern SUBSTRING mismatches:\n'+json.dumps(mismatches[:20],ensure_ascii=False,indent=2))
    print(f'{len(cases)} SQL pattern SUBSTRING combinations match PostgreSQL, including errors and allocation checks')
    return 0

if __name__=='__main__':raise SystemExit(main())
