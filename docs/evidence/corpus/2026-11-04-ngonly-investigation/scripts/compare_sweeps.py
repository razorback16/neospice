#!/usr/bin/env python3
"""Compare two neospice-only sweeps fixture by fixture (outcome and values).

A side is either a neo_sweep.py ledger (.jsonl.gz) or a run directory, whose
cases/*/*/neospice.json are read. For fixtures where the new side succeeds, the
status against the retained ngspice reference.json is recomputed with
run_kicad_experiment.compare_outcomes, so status changes can be attributed.

Usage: compare_sweeps.py TOOLS RUN_DIR OLD NEW OUT.json
"""
import gzip
import json
import math
import sys
from collections import Counter
from pathlib import Path

sys.path.insert(0, sys.argv[1])
import run_kicad_experiment as runner  # noqa: E402

run = Path(sys.argv[2])


def load(side):
    p = Path(side)
    if p.is_dir():
        out = {}
        for f in p.glob('cases/*/*/neospice.json'):
            d = json.loads(f.read_text())
            out[(f.parent.parent.name, f.parent.name)] = dict(ok=d['ok'], failure_class=d['failure_class'], values=d['values'] if d['ok'] else None)
        return out
    return {(r['case_id'], r['variant']): r for r in (json.loads(l) for l in gzip.open(p, 'rt'))}


old, new = load(sys.argv[3]), load(sys.argv[4])
changes = Counter()
examples = {}
status_changes = Counter()
status_examples = {}
max_rel = []
for key in sorted(new):
    o, n = old[key], new[key]
    if (o['ok'], o['failure_class']) != (n['ok'], n['failure_class']):
        label = '%s -> %s' % (o['failure_class'] or 'ok', n['failure_class'] or 'ok')
    elif n['ok']:
        ov, nv = o['values'], n['values']
        if set(ov) != set(nv):
            label = 'ok, signal set changed'
        else:
            rel = max((abs(nv[s] - ov[s]) / max(abs(ov[s]), abs(nv[s]), 1e-30) for s in ov), default=0.0)
            if rel == 0.0:
                continue
            max_rel.append((rel, key))
            label = 'ok, values changed'
    else:
        continue
    changes[(key[1], label)] += 1
    examples.setdefault((key[1], label), []).append(key[0])
    comp = json.loads((run / 'cases' / key[0] / key[1] / 'comparison.json').read_text())
    ref = comp['reference']

    def status(e):
        if e['ok'] and ref['ok']:
            return runner.compare_outcomes(dict(ok=True, values=e['values']), ref, comp['required_signals'])['status']
        return runner.compare_outcomes(dict(ok=e['ok'], values=e['values']), ref, comp['required_signals'])['status']
    s = '%s %s -> %s' % (key[1], status(o), status(n))
    status_changes[s] += 1
    status_examples.setdefault(s, []).append('%s::%s' % (comp['identity']['file'], comp['identity']['name']))
max_rel.sort(reverse=True)
result = dict(fixtures=len(new),
              outcome_or_value_changes={'%s | %s' % k: v for k, v in sorted(changes.items())},
              status_changes_vs_reference=dict(sorted(status_changes.items())),
              status_change_examples={k: v[:12] for k, v in sorted(status_examples.items())},
              largest_relative_value_changes=[dict(rel=r, case_id=k[0], variant=k[1]) for r, k in max_rel[:10]])
Path(sys.argv[5]).write_text(json.dumps(result, indent=1) + '\n')
print(json.dumps({k: result[k] for k in ('fixtures', 'outcome_or_value_changes', 'status_changes_vs_reference')}, indent=1))
