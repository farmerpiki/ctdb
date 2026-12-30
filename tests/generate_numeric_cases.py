"""Regenerate the allocation-free C++ test's independent exact-integer oracle."""
from pathlib import Path
import random

rng = random.Random(139)
pairs = [(0, 0), (2**127 - 1, 1), (-2**127, -1),
         (2**127, -2**127), (10**144 - 1, 0)]
for _ in range(100):
    a = rng.randrange(-10**rng.randrange(1, 143), 10**rng.randrange(1, 143))
    b = rng.randrange(-10**rng.randrange(1, 143), 10**rng.randrange(1, 143))
    pairs.append((a, b))
# Differences also serve as the sign oracle for ordering.
pairs = [(a, b) for a, b in pairs if abs(a - b) < 10**144]
lines = ['// Python arbitrary-precision integer oracle; deterministic seed 139.\n']
for a, b in pairs:
    values = (a, b, a + b, a - b, a * b)
    fields = [f'"{value}"' if abs(value) < 10**144 else '""' for value in values]
    lines.append('{' + ','.join(fields) + '},\n')
Path(__file__).with_name('numeric_cases.inc').write_text(''.join(lines))
