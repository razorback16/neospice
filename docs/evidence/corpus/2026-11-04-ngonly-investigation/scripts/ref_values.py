#!/usr/bin/env python3
"""Compare the ngspice reference values of two run directories fixture by fixture.

Usage: ref_values.py OLD_RUN NEW_RUN OUT.json
"""
import json
import sys
from collections import Counter
from pathlib import Path

old, new = Path(sys.argv[1]), Path(sys.argv[2])
c = Counter()
worst = []
for f in sorted(new.glob('cases/*/*/reference.json')):
    rel = f.relative_to(new)
    g = old / rel
    a, b = json.loads(g.read_text()), json.loads(f.read_text())
    if not (a['ok'] and b['ok']):
        c['not both ok'] += 1
        continue
    if set(a['values']) != set(b['values']):
        c['signal set differs'] += 1
        continue
    d = max((abs(a['values'][k] - b['values'][k]) / max(abs(a['values'][k]), abs(b['values'][k]), 1e-30)
             for k in a['values']), default=0.0)
    if d == 0.0:
        c['bit-identical'] += 1
    else:
        c['values differ'] += 1
        worst.append((d, str(rel.parent)))
worst.sort(reverse=True)
out = dict(counts=dict(c), largest_relative_differences=worst[:15])
Path(sys.argv[3]).write_text(json.dumps(out, indent=1) + '\n')
print(json.dumps(out, indent=1))
