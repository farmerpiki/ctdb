"""Compare dynamic-format contracts and quoting keywords with PostgreSQL."""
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
    cases=[json.loads(line) for line in run([args.executable,'--format-matrix']).splitlines()]
    if len(cases)<170:raise AssertionError('Incomplete dynamic-format/keyword matrix')
    with connected_cluster(args.initdb,args.pg_ctl,Connection,prefix='ctdb-format-matrix-',port=55443) as (_, pg):
        for sql,actual_state,actual_rows in cases:
            expected=pg.execute(sql,None if actual_state=='00000' else actual_state)
            if actual_rows!=expected:raise AssertionError(f'Format mismatch for {sql}: ctdb={actual_rows!r}, PostgreSQL={expected!r}')
        print(f'{len(cases)} dynamic-format and identifier-keyword contracts match PostgreSQL')

    return 0
if __name__=='__main__':raise SystemExit(main())
