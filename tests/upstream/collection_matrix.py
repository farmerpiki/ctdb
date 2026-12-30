"""Compare array, collection-aggregate and numeric-date contracts with PostgreSQL."""
import argparse
import json
import os
from pathlib import Path
from run import Connection,run
from pg_cluster import connected_cluster

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for arg in ('executable','initdb','pg-ctl'):parser.add_argument('--'+arg,required=True)
    args=parser.parse_args()
    if os.geteuid()==0:return 77
    cases=[json.loads(line) for line in run([args.executable,'--collection-matrix']).splitlines()]
    if len(cases)<100:raise AssertionError('Incomplete collection/date matrix')
    with connected_cluster(args.initdb,args.pg_ctl,Connection,prefix='ctdb-collection-matrix-',port=55443) as (_, pg):
        pg.execute('CREATE TABLE t(id INTEGER PRIMARY KEY,g INTEGER NOT NULL,v TEXT,delimiter TEXT)')
        pg.execute("INSERT INTO t VALUES (1,1,'a','-'),(2,1,NULL,':'),(3,1,'b',NULL),(4,2,'c','|'),(5,2,'d','!')")
        for sql,actual_state,actual_rows,actual_types in cases:
            expected=pg.execute(sql,None if actual_state=='00000' else actual_state)
            if actual_state=='00000' and actual_types!=pg.last_types:raise AssertionError(f'Type/name mismatch for {sql}: ctdb={actual_types!r}, PostgreSQL={pg.last_types!r}')
            if actual_rows!=expected:raise AssertionError(f'Collection/date mismatch for {sql}: ctdb={actual_rows!r}, PostgreSQL={expected!r}')
        print(f'{len(cases)} array, collection-aggregate and numeric-date contracts match PostgreSQL')

    return 0
if __name__=='__main__':raise SystemExit(main())
