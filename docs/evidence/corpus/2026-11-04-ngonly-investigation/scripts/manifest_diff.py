#!/usr/bin/env python3
"""Explain how two freeze manifests differ: top-level fields and per-case records.

Usage: manifest_diff.py OLD_MANIFEST(.json|.json.gz) NEW_MANIFEST OUT.json
"""
import gzip
import json
import sys
from collections import Counter


def load(path):
    opener = gzip.open if path.endswith('.gz') else open
    with opener(path, 'rt') as f:
        return json.load(f)


a, b = load(sys.argv[1]), load(sys.argv[2])
report = dict(top_level_keys_only_old=sorted(set(a) - set(b)), top_level_keys_only_new=sorted(set(b) - set(a)),
              top_level_changed={}, cases_old=len(a['cases']), cases_new=len(b['cases']))
for k in sorted(set(a) & set(b)):
    if k != 'cases' and a[k] != b[k]:
        sa, sb = json.dumps(a[k], sort_keys=True), json.dumps(b[k], sort_keys=True)
        report['top_level_changed'][k] = dict(old=sa[:600], new=sb[:600])
ca = {c['case_id']: c for c in a['cases']}
cb = {c['case_id']: c for c in b['cases']}
report['same_case_ids'] = set(ca) == set(cb)
field_changes = Counter()
fixture_id_changes = 0
for cid in ca.keys() & cb.keys():
    x, y = ca[cid], cb[cid]
    for k in set(x) | set(y):
        if x.get(k) != y.get(k):
            field_changes[k] += 1
    fx = {f['variant']: f['fixture_id'] for f in x['fixtures']}
    fy = {f['variant']: f['fixture_id'] for f in y['fixtures']}
    fixture_id_changes += fx != fy
report['per_case_field_changes'] = dict(field_changes)
report['cases_with_fixture_id_changes'] = fixture_id_changes
json.dump(report, open(sys.argv[3], 'w'), indent=1)
print(json.dumps(report, indent=1)[:4000])
