"""Identical inserts; vary the outstanding request window, not transaction size."""
import argparse
from pathlib import Path
from benchmark_postgres import ROOT, run
p=argparse.ArgumentParser()
p.add_argument('--growth-strategies',action='store_true')
p.add_argument('--repetitions',type=int,default=3)
p.add_argument('--output',type=Path,default=ROOT/'research/results/group-commit-2026-09-20.txt')
args=p.parse_args()
binary=ROOT/'build/release/ctdb_group_benchmark'
run(['g++-16','-std=c++26','-freflection','-O3','-DNDEBUG','-pthread','-I'+str(ROOT/'include'),ROOT/'research/benchmark_group_commit.cpp','-luring','-o',binary])
lines=[run(['uname','-sr']),run(['df','-T',ROOT,Path.home(),'/dev/shm'])]
for repetition in range(1,args.repetitions+1):
    for name,path in [('tmpfs','/dev/shm'),('ext4',Path.home()),('virtiofs',ROOT/'build')]:
        result=run([binary,path,'growth' if args.growth_strategies else 'reserved',str(repetition-1)])
        for row in result.splitlines():
            line=f'{name} repetition={repetition} {row}'
            lines.append(line);print(line,flush=True)
args.output.write_text('\n'.join(lines)+'\n')
