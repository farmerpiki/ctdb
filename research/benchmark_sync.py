"""Compare sync syscall latency after growing a regular file; no engine changes."""
import argparse
import os
from pathlib import Path
import statistics
import tempfile
import time

parser = argparse.ArgumentParser()
parser.add_argument("directory", type=Path)
args = parser.parse_args()
with tempfile.TemporaryDirectory(prefix="ctdb-sync-", dir=args.directory) as root:
    fd = os.open(Path(root) / "append.bin", os.O_RDWR | os.O_CREAT | os.O_EXCL, 0o600)
    try:
        for length in (128, 4096):
            timings = {"fsync": [], "fdatasync": []}
            payload = bytes(length)
            for trial in range(-20, 301):
                methods = (("fsync", os.fsync), ("fdatasync", os.fdatasync))
                if trial % 2:
                    methods = methods[::-1]
                for name, sync in methods:
                    assert os.write(fd, payload) == length
                    start = time.perf_counter_ns()
                    sync(fd)
                    duration = (time.perf_counter_ns() - start) / 1000
                    if trial >= 0:
                        timings[name].append(duration)
            for name, samples in timings.items():
                print(f"{length}-byte append {name}: median={statistics.median(samples):.3f} us "
                      f"p95={sorted(samples)[285]:.3f} us n={len(samples)}")
    finally:
        os.close(fd)
