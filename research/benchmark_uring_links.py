"""Compare sequential and linked ring commits on the same request trace."""
import argparse
from pathlib import Path
import subprocess
from benchmark_postgres import ROOT,run

def main():
    p=argparse.ArgumentParser();p.add_argument('--repetitions',type=int,default=3);p.add_argument('--output',type=Path,default=ROOT/'build/uring-links.txt');args=p.parse_args()
    if args.repetitions<1:p.error('repetitions must be positive')
    binary=ROOT/'build/release/ctdb_uring_links'
    run(['g++-16','-std=c++26','-freflection','-O3','-DNDEBUG','-I'+str(ROOT/'include'),ROOT/'research/benchmark_uring_links.cpp','-luring','-o',binary])
    lines=[run(['uname','-sr']),run(['df','-T',ROOT,Path.home(),'/dev/shm'])]
    for repetition in range(1,args.repetitions+1):
        for name,path in [('tmpfs','/dev/shm'),('ext4',Path.home()),('virtiofs',ROOT/'build')]:
            line=f'{name} repetition={repetition} '+run([binary,path]).strip();lines.append(line);print(line,flush=True)
    args.output.write_text('\n'.join(lines)+'\n')
if __name__=='__main__':
    try:main()
    except subprocess.CalledProcessError as e:
        print(e.stdout);print(e.stderr);raise
