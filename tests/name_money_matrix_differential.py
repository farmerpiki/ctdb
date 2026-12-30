"""Runtime boundaries outside the unchanged NAME/MONEY upstream statements."""
import argparse
import os
from pathlib import Path
import random
import subprocess
import sys
sys.path.insert(0,str(Path(__file__).with_name('upstream')))
from run import Connection,run
from pg_cluster import connected_cluster


def matrix():
    pairs=[]
    values=['',' ','.','$','(',')','1,2,3','1.2,3','1.235','-1.235',
            '($123,456.78)','123-','123+','$ - 123','$+123','123 $',
            '92233720368547758.07','92233720368547758.08',
            '-92233720368547758.08','-92233720368547758.09',
            '92233720368547758.075','-92233720368547758.085',
            '1.00000000000000000001','1.23.4','nan','inf','1e2','1_0',
            '1\x01','é','+ 123.456','123.999','-0.005','123456789012345678junk']
    rng=random.Random(20261007)
    for _ in range(100):
        magnitude=rng.randrange(1<<63)
        value=f'{magnitude//100}.{magnitude%100:02}'
        values.append(('-' if rng.randrange(2) else '')+value)
    for value in values:
        for pad in ('',' \t'):
            pairs.append(('money',pad+value+pad,''))
    identifiers=['',' ','.','x.','x..y','x.$','123','10.20','x.%','""',
                 '"unclosed','"a""b".C','FOO.BAr','_x.$y','foo[]',
                 ' first . " second " . Third ', 'é.É_x','"quoted.dot".x',
                 'x\v.y','x\r.y','"x\ny".z','"'+('é'*40)+'".'+('X'*100)]
    pairs.extend(('ident',value,'') for value in identifiers)
    patterns=['','a','.','.*','a|b','(a|b)+','^a','a$','^a$','^(a|b)+$',
              '[[:alpha:].]','[[:digit:]_]','[^a]','[]a]','[a-z]+',
              'a{1,3}','a?','a+','_','%',r'\.',r'\%',r'\_',r'\"',
              r'\d+',r'\s+',r'\w+',r'\D',r'\S',r'\W',r'\^',r'\$',
              r'a\$','(', '[', 'a{3,1}', 'a**','\\']
    subjects=['','a','b','aba','abc','x.a','_','%','123',' \n','a"b','é']
    pairs.extend(('regular',pattern,subject) for pattern in patterns for subject in subjects)
    return list(dict.fromkeys(pairs))


def main():
    parser=argparse.ArgumentParser()
    for name in ('executable','initdb','pg-ctl'):parser.add_argument('--'+name,required=True)
    args=parser.parse_args()
    if os.geteuid()==0:return 77
    queries=matrix()
    inputs=''.join(mode+'\t'+value.encode().hex()+('\t'+subject.encode().hex() if mode=='regular' else '')+'\n' for mode,value,subject in queries)
    actual=subprocess.run([args.executable,'--input-matrix'],input=inputs,text=True,check=True,capture_output=True,timeout=60).stdout.splitlines()
    if len(actual)!=len(queries):raise AssertionError('Matrix output count differs')
    failures=[]
    with connected_cluster(args.initdb,args.pg_ctl,Connection,prefix='ctdb-name-money-matrix-',port=55443) as (_, pg):
        for (mode,value,subject),result in zip(queries,actual,strict=True):
            def literal(text):return "'"+text.replace("'","''")+"'"
            if mode=='money':sql=f'SELECT {literal(value)}::money'
            elif mode=='ident':sql=f'SELECT parse_ident({literal(value)})'
            else:sql=f'SELECT {literal(subject)} ~ {literal(value)}'
            raw=pg.lib.PQexec(pg.conn,sql.encode());code=pg.lib.PQresultErrorField(raw,ord('C'));pg.lib.PQclear(raw)
            if code:expected=code.decode()+'|'
            else:
                answer=pg.execute(sql)[0][0][1]
                expected='00000|'+(str(answer).lower() if isinstance(answer,bool) else answer.encode().hex() if mode=='ident' else answer)
            if result!=expected:failures.append((mode,value,subject,result,expected))

    if failures:raise AssertionError(f'{len(failures)} mismatches: {failures[:20]!r}')
    print(f'{len(queries)} MONEY inputs, identifier inputs and regular-expression pairs match PostgreSQL, including SQLSTATE and canonical output')
    return 0
if __name__=='__main__':raise SystemExit(main())
