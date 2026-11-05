#!/usr/bin/env python3
"""Join checkpoint-36 fixture outcomes with a later run ledger (extract_run.py output)."""
import gzip
import json
import sys
from collections import Counter

old = json.load(gzip.open(sys.argv[1]))['fixture_outcomes']
new = [json.loads(l) for l in gzip.open(sys.argv[2], 'rt')]
okey = {(r['case_id'], r['variant']): r for r in old}
nkey = {(r['case_id'], r['variant']): r for r in new}
print('old', len(okey), 'new', len(nkey), 'common', len(set(okey) & set(nkey)))
same_fixture = sum(okey[k]['fixture_id'] == nkey[k]['fixture_id'] for k in set(okey) & set(nkey))
print('identical fixture_id', same_fixture)
trans = Counter()
for k in okey:
    o, n = okey[k], nkey[k]
    trans[(k[1], o['status'], n['status'])] += 1
for (v, a, b), c in sorted(trans.items()):
    if a != b:
        print(f'{v:16s} {a:12s} -> {b:12s} {c}')
# Newly NG_ONLY breakdown
for variant in ('primary', 'isolated_driven'):
    c = Counter()
    for k in okey:
        if k[1] != variant:
            continue
        o, n = okey[k], nkey[k]
        if n['status'] == 'NG_ONLY' and o['status'] != 'NG_ONLY':
            c[(o['status'], o['neospice_failure'], o['reference_failure'], n['neospice']['failure_class'])] += 1
    print(variant, 'newly NG_ONLY:', sum(c.values()))
    for key, cnt in c.most_common():
        print('   ', cnt, key)
