"""Diagnostic only: fdatasync after file growth versus writes inside existing length.

Not a database benchmark and not a safe WAL preallocation implementation.
Run separately from database benchmarks to avoid I/O interference.
"""
import argparse
import os
from pathlib import Path
import statistics
import tempfile
import time

parser = argparse.ArgumentParser()
parser.add_argument('directory', type=Path)
args = parser.parse_args()
with tempfile.TemporaryDirectory(prefix='ctdb-wal-layout-', dir=args.directory) as root:
    handles = {}
    samples = {}
    for name in ('append128', 'overwrite128', 'overwrite8192'):
        fd = os.open(Path(root) / name, os.O_CREAT | os.O_EXCL | os.O_RDWR, 0o600)
        # Allocate and initialize every byte, so overwrites don't extend length.
        block = bytes(1024 * 1024)
        for _ in range(16):
            offset = 0
            while offset < len(block):
                offset += os.write(fd, block[offset:])
        os.fdatasync(fd)
        if name != 'append128':
            os.lseek(fd, 0, os.SEEK_SET)
        handles[name] = fd
        samples[name] = []
    try:
        for trial in range(-10, 201):
            names = list(handles)
            rotation = trial % len(names)
            for name in names[rotation:] + names[:rotation]:
                data = b'x' * (8192 if name == 'overwrite8192' else 128)
                start = time.perf_counter_ns()
                sent = 0
                while sent < len(data):
                    sent += os.write(handles[name], data[sent:])
                os.fdatasync(handles[name])
                elapsed = (time.perf_counter_ns() - start) / 1000
                if trial >= 0:
                    samples[name].append(elapsed)
        for name, values in samples.items():
            print(f'{name} write+fdatasync median_us={statistics.median(values):.3f} '
                  f'p95_us={sorted(values)[190]:.3f} n={len(values)}')
    finally:
        for fd in handles.values():
            os.close(fd)
