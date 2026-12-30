"""Read-only pgbench-derived workload; separate matched-trace and pgbench runs."""
import argparse
from pathlib import Path
import tempfile
import subprocess
from benchmark_postgres import ROOT,run

def main():
    p=argparse.ArgumentParser();p.add_argument('--repetitions',type=int,default=3);p.add_argument('--output',type=Path,default=ROOT/'build/pgbench-select.txt');args=p.parse_args()
    if args.repetitions<1:p.error('repetitions must be positive')
    binary=ROOT/'build/release/ctdb_pgbench_select'
    run(['g++-16','-std=c++26','-freflection','-O3','-DNDEBUG','-I'+str(ROOT/'include'),ROOT/'research/benchmark_pgbench_select.cpp',*run(['pkg-config','--cflags','--libs','libpq']).split(),'-o',binary])
    output=[run(['pgbench','--version']),run(['uname','-sr']),run(['g++-16','--version']).splitlines()[0]]
    for repetition in range(1,args.repetitions+1):
        with tempfile.TemporaryDirectory(prefix='ctdb-pgbench-',dir='/dev/shm') as temp:
            root=Path(temp);data=root/'data';socket=root/'socket';socket.mkdir();started=False
            run(['initdb','-D',data,'--no-locale','-E','UTF8','-A','trust','--username=ctdb_bench'])
            try:
                run(['pg_ctl','-D',data,'-l',root/'server.log','-o',f"-F -h '' -k {socket} -p 55445 -c jit=off -c max_parallel_workers_per_gather=0 -c shared_buffers=128MB",'-w','start']);started=True
                connection=f'host={socket} port=55445 dbname=postgres user=ctdb_bench'
                for scale in (4096,100000):
                    matched=run([binary,connection,str(scale)])
                    stock=run(['pgbench','-n','-c','1','-j','1','-t','2000','-M','prepared','--random-seed=12345','-D',f'accounts={scale}','-f',ROOT/'research/workloads/pgbench-select.sql',connection])
                    output += [f'REPETITION {repetition} ROWS {scale}',matched,'PGBENCH_CUSTOM_SEPARATE_TRACE',stock]
                    print(f'run {repetition}, rows {scale}: matched-trace checks and pgbench complete',flush=True)
            finally:
                if started:run(['pg_ctl','-D',data,'-m','fast','-w','stop'])
    args.output.parent.mkdir(parents=True,exist_ok=True);args.output.write_text('\n'.join(output));print(args.output)
    for line in '\n'.join(output).splitlines():
        if line.startswith(('LOOKUP ','CHECKSUM ')):print(line)
if __name__=='__main__':
    try:main()
    except subprocess.CalledProcessError as e:
        print(e.stdout);print(e.stderr);raise
