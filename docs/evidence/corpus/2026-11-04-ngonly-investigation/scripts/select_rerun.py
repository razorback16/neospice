#!/usr/bin/env python3
"""Select the rerun cohort: every fixture that is NG_ONLY in the 2026-10-28 main run,
every fixture where either engine timed out in either run, and a seeded stratified
random sample of the other status changes. Writes the case-ID list and the fixture
selection with reasons.

Usage: select_rerun.py CK36.jsonl.gz MAIN1028.jsonl.gz OUT_PREFIX
"""
import gzip
import json
import random
import sys
from collections import defaultdict

SAMPLE_PER_TRANSITION = 25
SEED = 20261104


def load(path):
    return {(r['case_id'], r['variant']): r for r in (json.loads(l) for l in gzip.open(path, 'rt'))}


old, new = load(sys.argv[1]), load(sys.argv[2])
prefix = sys.argv[3]
reasons = defaultdict(set)
others = defaultdict(list)
for key in sorted(new):
    o, n = old[key], new[key]
    timed_out = any((r[e] or {}).get('failure_class') == 'timeout' for r in (o, n) for e in ('neospice', 'reference'))
    if n['status'] == 'NG_ONLY':
        reasons[key].add('newly_ng_only' if o['status'] != 'NG_ONLY' else 'persisting_ng_only')
    if o['status'] == 'NG_ONLY' and n['status'] != 'NG_ONLY':
        reasons[key].add('left_ng_only')
    if timed_out:
        reasons[key].add('timeout_in_either_run')
    if o['status'] != n['status'] and n['status'] != 'NG_ONLY' and key not in reasons:
        others[(o['status'], n['status'])].append(key)
rng = random.Random(SEED)
# Reference timeouts where neospice succeeds cannot become NG_ONLY with a longer
# limit: only MATCH/MISMATCH. Most are fairchild_NMOS.lib, which ngspice 47 does
# not finish parsing within 150 s (probe, 2026-11-04). Each costs the full limit,
# so keep a seeded sample of ten. Every reference timeout where neospice fails
# (which a longer limit could turn into NG_ONLY) is kept.
REF_TIMEOUT_SAMPLE = 10
hang = sorted(k for k, r in reasons.items()
              if r == {'timeout_in_either_run'} and new[k]['neospice']['ok']
              and new[k]['reference']['failure_class'] == 'timeout')
keep = set(rng.sample(hang, min(REF_TIMEOUT_SAMPLE, len(hang))))
for key in hang:
    if key in keep:
        reasons[key] = {'timeout_in_either_run', 'sample:reference_timeout_neospice_ok'}
    else:
        del reasons[key]
print('reference-timeout fixtures with neospice ok: %d, sampled %d' % (len(hang), len(keep)))
for transition in sorted(others):
    pool = others[transition]
    for key in rng.sample(pool, min(SAMPLE_PER_TRANSITION, len(pool))):
        reasons[key].add('sample:%s->%s' % transition)
cases = sorted({k[0] for k in reasons})
with open(prefix + '-cases.txt', 'w') as f:
    f.write('\n'.join(cases) + '\n')
with open(prefix + '-fixtures.json', 'w') as f:
    json.dump(dict(seed=SEED, sample_per_transition=SAMPLE_PER_TRANSITION,
                   other_transition_pool_sizes={'%s->%s' % t: len(v) for t, v in sorted(others.items())},
                   fixtures=[dict(case_id=k[0], variant=k[1], reasons=sorted(r)) for k, r in sorted(reasons.items())]),
              f, indent=1)
counts = defaultdict(int)
for r in reasons.values():
    for x in r:
        counts[x] += 1
print(len(reasons), 'fixtures selected over', len(cases), 'cases')
for k, v in sorted(counts.items()):
    print('  ', v, k)
