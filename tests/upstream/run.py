"""Compare generated upstream fixtures with an isolated PostgreSQL reference."""
import argparse
from collections import defaultdict
import ctypes as C
import ctypes.util
import json
from itertools import groupby
import os
from pathlib import Path
import subprocess
from generate import load, ddl, tables, state_key

from pg_cluster import run, connected_cluster

def canonical(rows):
    return sorted(json.dumps(row,sort_keys=True) for row in rows)


def same_rows(actual,expected,ordered=False,order_keys=()):
    if not ordered:
        return canonical(actual)==canonical(expected)
    if not order_keys:
        return actual==expected
    def groups(rows):
        return [(key,canonical(peers)) for key,peers in
                groupby(rows,key=lambda row:tuple(row[i][1] for i in order_keys))]
    return groups(actual)==groups(expected)


class Connection:
    def __init__(self, info):
        self.lib=C.CDLL(ctypes.util.find_library('pq'))
        for name,restype,args in [
            ('PQconnectdb',C.c_void_p,[C.c_char_p]),('PQstatus',C.c_int,[C.c_void_p]),
            ('PQexec',C.c_void_p,[C.c_void_p,C.c_char_p]),('PQresultStatus',C.c_int,[C.c_void_p]),
            ('PQerrorMessage',C.c_char_p,[C.c_void_p]),('PQresultErrorField',C.c_char_p,[C.c_void_p,C.c_int]),('PQntuples',C.c_int,[C.c_void_p]),('PQnfields',C.c_int,[C.c_void_p]),
            ('PQfname',C.c_char_p,[C.c_void_p,C.c_int]),('PQftype',C.c_uint,[C.c_void_p,C.c_int]),
            ('PQgetisnull',C.c_int,[C.c_void_p,C.c_int,C.c_int]),('PQgetvalue',C.c_char_p,[C.c_void_p,C.c_int,C.c_int]),
            ('PQputCopyData',C.c_int,[C.c_void_p,C.c_char_p,C.c_int]),('PQputCopyEnd',C.c_int,[C.c_void_p,C.c_char_p]),('PQgetResult',C.c_void_p,[C.c_void_p]),
            ('PQsetNoticeReceiver',C.c_void_p,[C.c_void_p,C.c_void_p,C.c_void_p]),
            ('PQcmdTuples',C.c_char_p,[C.c_void_p]),('PQclear',None,[C.c_void_p]),('PQfinish',None,[C.c_void_p])]:
            f=getattr(self.lib,name);f.restype=restype;f.argtypes=args
        self.conn=self.lib.PQconnectdb(info.encode())
        if not self.conn or self.lib.PQstatus(self.conn)!=0:
            message=self.lib.PQerrorMessage(self.conn)
            if self.conn:self.lib.PQfinish(self.conn)
            self.conn=None
            raise RuntimeError(message)
        self.notices=[]
        self._notice_receiver=C.CFUNCTYPE(None,C.c_void_p,C.c_void_p)(
            lambda context,result:self.notices.append(self.lib.PQresultErrorField(result,ord('M')).decode()))
        self.lib.PQsetNoticeReceiver(self.conn,self._notice_receiver,None)
    def execute(self,sql,expected_error=None):
        self.notices=[]
        lib=self.lib
        import re
        copy=None
        if re.match(r'COPY\b',re.sub(r'--[^\r\n]*(?:\r\n?|\n|$)|/\*.*?\*/',' ',sql,flags=re.S).strip(),re.I):
            from whole_script import copy_parts
            header,payload,end=copy_parts(sql)
            if sql[end:].strip():raise ValueError('Unexpected trailing COPY input')
            copy=payload.encode();sql=header
        r=lib.PQexec(self.conn,sql.encode())
        if copy is not None and r and lib.PQresultStatus(r)==4:
            lib.PQclear(r);r=None
            if lib.PQputCopyData(self.conn,copy,len(copy))!=1 or lib.PQputCopyEnd(self.conn,None)!=1:raise RuntimeError(lib.PQerrorMessage(self.conn).decode())
            r=lib.PQgetResult(self.conn)
        try:
            if expected_error is not None:
                actual=lib.PQresultErrorField(r,ord('C')) if r else None
                if not r or lib.PQresultStatus(r)!=7 or actual!=expected_error.encode():
                    raise AssertionError(f'Expected SQLSTATE {expected_error}, got {actual}: {sql}')
                return []
            if not r or lib.PQresultStatus(r) not in (1,2):
                code=lib.PQresultErrorField(r,ord('C')) if r else None
                self.last_sqlstate=code.decode() if code else None
                raise RuntimeError(lib.PQerrorMessage(self.conn).decode())
            self.last_affected=lib.PQcmdTuples(r).decode()
            self.last_types=[[lib.PQfname(r,j).decode(),lib.PQftype(r,j)] for j in range(lib.PQnfields(r))]
            rows=[]
            for i in range(lib.PQntuples(r)):
                row=[]
                for j in range(lib.PQnfields(r)):
                    name=lib.PQfname(r,j).decode();oid=lib.PQftype(r,j)
                    value=None if lib.PQgetisnull(r,i,j) else lib.PQgetvalue(r,i,j).decode()
                    if value is not None:
                        if oid in (20,21,23):value=int(value)
                        elif oid==16:value=value=='t'
                        elif oid not in (17,18,19,25,26,3220,790,1003,700,701,774,829,1042,1043,1082,1083,1114,1184,1560,1562,1700,1000,1005,1007,1016,1009,1021,1022,1231,1182,1183,1115,1014,1015):raise ValueError(f'Unsupported oracle result type: {oid}')
                    row.append([name,value])
                rows.append(row)
            return rows
        finally:
            if r:lib.PQclear(r)
            if copy is not None:
                while extra:=lib.PQgetResult(self.conn):lib.PQclear(extra)
    def close(self):
        if self.conn:self.lib.PQfinish(self.conn);self.conn=None

def literal(v):
    if v is None:return 'NULL'
    if isinstance(v,str):return "'"+v.replace("'","''")+"'"
    if isinstance(v,bool):return 'true' if v else 'false'
    return str(v)

def main():
    parser=argparse.ArgumentParser()
    for name in ('executable','initdb','pg-ctl'):parser.add_argument('--'+name,required=True)
    parser.add_argument("--case-prefix",help="Compare a focused batch from the same audited manifest")
    args=parser.parse_args();cases=load()
    if args.case_prefix is not None:
        cases=[c for c in cases if c["id"].startswith(args.case_prefix)]
        if not cases:raise ValueError("No cases match prefix: "+args.case_prefix)
    supported=[c for c in cases if c['status']=='supported']
    if os.geteuid()==0:return 77
    if not ctypes.util.find_library('pq'):return 77
    with connected_cluster(args.initdb,args.pg_ctl,Connection,prefix='ctdb-upstream-') as (server,pg):
        root=server.root
        expected={}
        for c in supported:
            for t in tables(c):
                pg.execute(ddl(t))
                if t['rows']:pg.execute(f'INSERT INTO {t["table"]} VALUES '+','.join('('+','.join(map(literal,row))+')' for row in t['rows']))
            expected[c['id']+'/result']=pg.execute(c['sql'],c.get('expected_error'))
            if 'expected_error' not in c:expected[c['id']+'/result_types']=[pg.last_types]
            for i,t in enumerate(tables(c)):
                expected[state_key(c,i,'state')]=pg.execute(f'SELECT * FROM {t["table"]}')
                expected[state_key(c,i,'state_types')]=[pg.last_types]
            for t in reversed(tables(c)):pg.execute(f'DROP TABLE {t["table"]}')
        for layout in ('append','preallocated'):
            actual=defaultdict(list)
            for line in run([args.executable,root,layout]).splitlines():
                key,row=json.loads(line)
                if key not in expected:raise AssertionError(f'Unexpected result {key}')
                actual[key].append(row)
            for c in supported:
                keys=[c['id']+'/result']
                if 'expected_error' not in c:keys.append(c['id']+'/result_types')
                keys += [state_key(c,i,kind) for i,_ in enumerate(tables(c)) for kind in ('state','state_types')]
                for key in keys:
                    a=actual[key];b=expected[key]
                    ordered=key==c['id']+'/result' and c['ordered']
                    equal=same_rows(a,b,ordered,c.get('order_key_indexes',()))
                    if not equal:raise AssertionError(f'{layout} {key}: ctdb={a}, PostgreSQL={b}')
            print(f'{layout}: {len(supported)} selected cases match PostgreSQL, including final state')
        for c in cases:
            if c['status']=='blocked':print(f'BLOCKED {c["id"]}: '+', '.join(c['requires']))
        print(f'Selected manifest: {len(supported)} passing cases, {len(cases)-len(supported)} blocked; not whole-suite coverage')

    return 0
if __name__=='__main__':
    try:raise SystemExit(main())
    except subprocess.CalledProcessError as e:
        print(e.stdout);print(e.stderr);raise
