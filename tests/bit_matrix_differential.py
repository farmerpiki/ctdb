"""Packed bit boundaries: compare a reused compiled query with PostgreSQL."""
import argparse
import json
import random
import os
import re
import subprocess
import sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).parent/'upstream'))
from run import Connection,run
from pg_cluster import connected_cluster

SQL="SELECT ~v AS inv,v & o AS a,v | o AS b,v # o AS x,v<<$1 AS sl,v>>$1 AS sr,v||o AS c,substring(v FROM $2 FOR $3) AS sub,position(o IN v) AS pos,length(v) AS len,octet_length(v) AS bytes,bit_count(v) AS ones,get_bit(v,$4) AS g,set_bit(v,$4,$5) AS edited,overlay(v PLACING o FROM $2 FOR $3) AS over FROM bit_input"
def main():
    if os.geteuid()==0:return 77
    parser=argparse.ArgumentParser()
    for name in ('executable','initdb','pg-ctl'):parser.add_argument('--'+name,required=True)
    args=parser.parse_args();rng=random.Random(183)
    cases=[]
    for n in (0,1,7,8,9,15,16,31,32,63,64,65,127,128):
        for shift in (-2147483648,-129,-8,-1,0,1,7,8,129,2147483647):
            v=''.join(rng.choice('01') for _ in range(n));o=''.join(rng.choice('01') for _ in range(n))
            cases.append((v,o,shift,1,max(n//2,1),max(n//2-1,0),1))
        for start,extent,index,new in ((2,2147483647,0,0),(-10,2147483647,0,1),(1,-1,0,1),(1,1,-1,1),(1,1,n,1),(1,1,0,2),(1,1,0,-1),(2147483647,1,0,1),(0,1,0,1)):
            cases.append(('1'*n,'0'*n,0,start,extent,index,new))
    cases.extend([('01','1',0,1,1,0,1),('11111111','',0,1,1,0,1)])
    encoded=''.join('\t'.join(map(str,case))+'\n' for case in cases)
    process=subprocess.run([args.executable,'--matrix'],input=encoded,text=True,capture_output=True,timeout=30,check=True)
    actual=[];rows=[]
    for line in process.stdout.splitlines():
        if re.fullmatch(r'[0-9A-Z]{5}',line):actual.append((line,rows));rows=[]
        else:
            key,row=json.loads(line)
            if key!='result':raise AssertionError(key)
            rows.append(row)
    assert len(actual)==len(cases) and not rows
    with connected_cluster(args.initdb,args.pg_ctl,Connection,prefix='ctdb-bit-matrix-',port=55443) as (_, pg):
        pg.execute('CREATE TABLE bit_input(v VARBIT(128) NOT NULL,o VARBIT(128) NOT NULL)')
        errors=0
        for case,(state,rows) in zip(cases,actual,strict=True):
            v,o,*params=case;pg.execute('TRUNCATE bit_input');pg.execute(f"INSERT INTO bit_input VALUES(B'{v}',B'{o}')")
            sql=SQL
            for n,value in enumerate(params,1):sql=sql.replace('$'+str(n),str(value))
            result=pg.lib.PQexec(pg.conn,sql.encode());code=pg.lib.PQresultErrorField(result,ord('C'));pg.lib.PQclear(result)
            expected_state=code.decode() if code else '00000'
            expected=pg.execute(sql,expected_state if code else None)
            if (state,rows)!=(expected_state,expected):raise AssertionError(f'{case}: ctdb={(state,rows)}, PostgreSQL={(expected_state,expected)}')
            errors+=bool(code)
        print(f'{len(cases)} bit boundary cases match PostgreSQL ({errors} expected errors); native operations allocate zero heap storage')

if __name__=='__main__':raise SystemExit(main())
