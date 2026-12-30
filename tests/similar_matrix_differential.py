"""Deterministic SIMILAR TO grammar matrix against isolated PostgreSQL.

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
    patterns=['','a','%','_','a%','a_','a|b','(a|b)*','a*?','ab??','a{2}','a{b}','{foo}','a{,2}','[a-z]+','[[:alpha:]]+','[[:alnum:]]*','[[:space:]]*','[[:digit:]]*','[^a]','[]]','[^]]','[^^]','[%_]','[_[:alpha:]_]','[|a]%','[\\d_]','[a\\-z]','[a-]','[-a]','[a^]','[a[]','[[.a.]]','[[.a.]-[.z.]]','[[=a=]]','[[.é.]]','[[:alpha:]]','[[:bogus:]]','a\\','a#','a#"b#"','a**','a+','a?','(a?)*','(a|aa)*','(a|b','a{3,2}','a{2,3}','a{0}','a{0,3}',r'\0',r'\12',r'\077',r'\777',r'\x41',r'\u0061',r'\U0001F642',r'\B',r'\e']
    subjects=['','a','b','ab','abc','aa','a*','a|b','a{b}','{foo}','0','_','-','[',']','^','%','z','é','🙂','.',chr(92),'1','2','3','4',' ']
    escapes=['\\','','#','%','_','|','^','[',']',':','-','*','🙂','a','l','d','s','n','0','(','.','=','1','2','3','4',',','{','}','?','+']
    cases=list(itertools.product(subjects,patterns,escapes))
    output=subprocess.run([args.executable,'--pattern-probe'],input=''.join('\t'.join(case)+'\n' for case in cases),text=True,capture_output=True,check=True,timeout=90).stdout.splitlines()
    if len(output)!=len(cases):raise AssertionError(f'Expected {len(cases)} native answers, got {len(output)}')
    mismatches=[]
    with connected_cluster(args.initdb,args.pg_ctl,Connection,prefix='ctdb-similar-matrix-',port=55440) as (_, connection):
        lib=connection.lib
        def literal(value):return "'"+value.replace("'","''")+"'"
        for case,actual in zip(cases,output,strict=True):
            subject,pattern,escape=case
            sql='SELECT '+literal(subject)+' SIMILAR TO '+literal(pattern)+' ESCAPE '+literal(escape)
            result=lib.PQexec(connection.conn,sql.encode())
            if not result:raise RuntimeError(lib.PQerrorMessage(connection.conn).decode())
            try:
                status=lib.PQresultStatus(result)
                if status==2:expected=lib.PQgetvalue(result,0,0).decode()
                elif status==7:expected=lib.PQresultErrorField(result,ord('C')).decode()
                else:raise AssertionError(f'Unexpected PostgreSQL status {status}')
            finally:lib.PQclear(result)
            if actual!=expected:mismatches.append({'case':case,'actual':actual,'expected':expected})

    if mismatches:raise AssertionError(f'{len(mismatches)} SIMILAR TO mismatches:\n'+json.dumps(mismatches[:20],ensure_ascii=False,indent=2))
    print(f'{len(cases)} SIMILAR TO combinations match PostgreSQL, including errors and allocation checks')
    return 0

if __name__=='__main__':raise SystemExit(main())
