#!/usr/bin/env python3
"""Make a run-shaped directory of symlinks to the retained decks of selected fixtures.

Usage: make_subset.py LEDGER.jsonl.gz RUN_DIR OUT_DIR MODE
MODE persisting_ng_only: NG_ONLY in the ledger and not a digital-primitive rejection.
"""
import gzip
import json
import sys
from pathlib import Path

ledger, run, out, mode = sys.argv[1], Path(sys.argv[2]), Path(sys.argv[3]), sys.argv[4]
n = 0
for line in gzip.open(ledger, 'rt'):
    r = json.loads(line)
    msg = r['neospice'].get('message') or ''
    if mode == 'persisting_ng_only' and not (r['status'] == 'NG_ONLY' and 'digital' not in msg):
        continue
    d = out / 'cases' / r['case_id'] / r['variant']
    d.mkdir(parents=True, exist_ok=True)
    (d / 'fixture.cir').symlink_to(run / 'cases' / r['case_id'] / r['variant'] / 'fixture.cir')
    n += 1
print(n, 'decks linked')
