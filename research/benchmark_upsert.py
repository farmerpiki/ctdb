"""Preallocated WAL upsert/sequence comparison; private PostgreSQL clusters only."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
ENV = {k: v for k, v in os.environ.items() if not k.startswith('PG')}

def run(argv, **kwargs):
    return subprocess.run(list(map(str, argv)), check=True, text=True,
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                          env=ENV, timeout=180, **kwargs).stdout

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--output', default=str(ROOT / 'research/results/upsert-comparison-2026-09-20.txt'))
    parser.add_argument('--repetitions', type=int, default=3)
    parser.add_argument('--filesystems', nargs='+', choices=['volatile', 'tmpfs', 'ext4', 'virtiofs'],
                        default=['volatile', 'tmpfs', 'ext4', 'virtiofs'])
    args = parser.parse_args()
    if args.repetitions < 1:
        parser.error('--repetitions must be positive')
    binary = ROOT / 'build/release/ctdb_upsert_benchmark'
    flags = run(['pkg-config', '--cflags', '--libs', 'libpq', 'liburing']).split()
    run(['g++-16', '-std=c++26', '-freflection', '-O3', '-DNDEBUG', '-Wall', '-Wextra',
         '-I' + str(ROOT / 'include'), ROOT / 'research/benchmark_upsert.cpp', *flags, '-o', binary])
    results = [run(['psql', '--version']).strip(), run(['uname', '-sr']).strip(),
               run(['g++-16', '--version']).splitlines()[0],
               run(['df', '-T', str(ROOT), str(Path.home()), '/dev/shm'])]
    locations = {'volatile': '/dev/shm', 'tmpfs': '/dev/shm', 'ext4': str(Path.home()), 'virtiofs': str(ROOT / 'build')}
    for repetition, filesystem in [(r, fs) for r in range(1, args.repetitions + 1) for fs in args.filesystems]:
        parent = locations[filesystem]
        mode = 'volatile' if filesystem == 'volatile' else 'durable'
        with tempfile.TemporaryDirectory(prefix='ctdb-pg-upsert-', dir=parent) as temporary:
            root = Path(temporary)
            data = root / 'data'
            socket = root / 'socket'
            socket.mkdir(mode=0o700)
            run(['initdb', '-D', data, '--no-locale', '-E', 'UTF8', '-A', 'trust', '--username=ctdb_bench'])
            # TCP disabled, private directory, no connection to an existing cluster.
            settings = f"""
listen_addresses = ''
unix_socket_directories = '{socket}'
port = 55447
shared_buffers = '128MB'
max_connections = 10
max_parallel_workers_per_gather = 0
jit = off
synchronous_commit = on
wal_sync_method = fdatasync
fsync = {'on' if mode == 'durable' else 'off'}
full_page_writes = {'on' if mode == 'durable' else 'off'}
checkpoint_timeout = '1h'
max_wal_size = '1GB'
"""
            with (data / 'postgresql.conf').open('a') as config:
                config.write(settings)
            started = False
            try:
                run(['pg_ctl', '-D', data, '-l', root / 'server.log', '-w', 'start'])
                started = True
                connection = f'host={socket} port=55447 dbname=postgres user=ctdb_bench'
                actual = run(['psql', connection, '-XAt', '-c',
                    "SELECT name || '=' || setting FROM pg_settings WHERE name IN "
                    "('fsync','full_page_writes','synchronous_commit','wal_sync_method','shared_buffers',"
                    "'autovacuum','jit','max_parallel_workers_per_gather','data_checksums') ORDER BY name"])
                output = run([binary, connection, root, mode])
                results += [f'MODE {filesystem} REPETITION {repetition}', actual, output]
                print(f'{filesystem} repetition {repetition}: completed and correctness checks passed', flush=True)
            finally:
                if started:
                    run(['pg_ctl', '-D', data, '-m', 'fast', '-w', 'stop'])
    Path(args.output).write_text('\n'.join(results))
    print(f'Results saved to {args.output}')
    for line in '\n'.join(results).splitlines():
        if line.startswith(('MODE ', 'RESULT ', 'CHECKSUM ', 'SETUP ', 'LIFECYCLE ')):
            print(line)

if __name__ == '__main__':
    try:
        main()
    except subprocess.CalledProcessError as error:
        print(error.stdout)
        print(error.stderr)
        raise
