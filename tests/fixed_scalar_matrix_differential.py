"""Runtime input boundaries beyond the three unchanged upstream scripts."""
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
    oid=['',' ','+','-','0','00','01','08','09','077','0xFF','0Xff','0x','0b10','1_0','-0','-1','-2147483648','-2147483649','4294967295','4294967296','18446744073709551615','18446744073709551616','-18446744073709551615','-18446744073709551616','4294967296junk','18446744073709551616junk','123junk','0x1junk','0x100000000','+ 1','- 1']
    for value in oid:
        for pad in ('',' ','\t\n'):
            pairs.append(('oid',pad+value+pad))
    for value in ('',' ','01 01XYZ','01 9999999999','1\t2','1+2','1-2','0xFF 077 -1','0x','4294967296junk','1,2','1\n2','1_0','-2147483649','18446744073709551616junk'):
        pairs.append(('oidvector',value))
    rng=random.Random(20261007)
    for _ in range(24):
        six=[rng.randrange(256) for _ in range(6)];eight=[rng.randrange(256) for _ in range(8)]
        for data in (six,eight):
            text=''.join(f'{x:02x}' for x in data)
            formats=[text,':'.join(f'{x:02x}' for x in data),'-'.join(f'{x:02x}' for x in data),'.'.join(text[i:i+4] for i in range(0,len(text),4)),text[:6]+':'+text[6:],text[:6]+'-'+text[6:],text[:8]+':'+text[8:]]
            for value in formats:
                for type in ('macaddr','macaddr8'):pairs.append((type,value))
    malformed=['','x','00','0:1:2:3:4:5','1:2:3:4:5:6','00:00:00:00:00:256','0x08:00:2b:01:02:03','-0:00:00:00:00:00','-1:00:00:00:00:00','100:00:00:00:00:00','ff:ff:ff:ff:ff:ff','08:00-2b:01:02:03','0800:2b01:0203','08:00:2b:01:02:03z','08:00:2b:01:02:03zz','08:00:2b:01:02:03:','08:00:2b:01:02:03:04:05z','08:00:2b:01:02:03:04:05:', '08:00:2b:01:02:03  junk','08:00:2b:01:02:03\t',' 08:00:2b:01:02:03 ','08:00:2b:01:02:03:04:05:06','08:00:2b:01:02:ZZ','08:00:2b:01:02:\x01','00:00:00:00:00:00\u00e9']
    for octet in ('0x','0X','+0x','-0x','00000000000008','100000008','100000000','-100000000','-ffffffff','ffffffffffffffff','10000000000000000'):
        malformed.append(octet+':00:2b:01:02:03')
    for suffix in ('z ','z\t','z\n',': ','::',' .','  z','\t:','\u00e9'):
        malformed.append('08:00:2b:01:02:03'+suffix)
    for value in malformed:
        for type in ('macaddr','macaddr8'):pairs.append((type,value))
    return list(dict.fromkeys(pairs))

def main():
    parser=argparse.ArgumentParser()
    for name in ('executable','initdb','pg-ctl'):parser.add_argument('--'+name,required=True)
    args=parser.parse_args()
    if os.geteuid()==0:return 77
    queries=matrix()
    actual=subprocess.run([args.executable,'--input-matrix'],input=''.join(type+'\t'+value.encode().hex()+'\n' for type,value in queries),text=True,check=True,capture_output=True,timeout=60).stdout.splitlines()
    if len(actual)!=len(queries):raise AssertionError('Matrix output count differs')
    failures=[]
    with connected_cluster(args.initdb,args.pg_ctl,Connection,prefix='ctdb-fixed-matrix-',port=55443) as (_, pg):
        for (type,value),result in zip(queries,actual,strict=True):
            literal="'"+value.replace("'","''")+"'"
            if type=='oidvector':
                code=pg.execute(f"SELECT coalesce((pg_input_error_info({literal},'{type}')).sql_error_code,'00000')")[0][0][1];expected=code+'|'
            else:
                sql=f'SELECT {literal}::{type}'
                raw=pg.lib.PQexec(pg.conn,sql.encode());code=pg.lib.PQresultErrorField(raw,ord('C'));pg.lib.PQclear(raw)
                expected=code.decode()+'|' if code else '00000|'+pg.execute(sql)[0][0][1]
            if result!=expected:failures.append((type,value,result,expected))

    if failures:raise AssertionError(f'{len(failures)} mismatches: {failures[:30]!r}')
    print(f'{len(queries)} OID/OIDVECTOR/MACADDR/MACADDR8 inputs match PostgreSQL, including SQLSTATE and canonical output')
    return 0
if __name__=='__main__':raise SystemExit(main())
