#!/usr/bin/env python3
"""Collect neospice and ngspice 47 first error lines for every BOTH_FAIL fixture of a corpus run.
usage: bothfail_scan.py RUN_CASES_DIR OUT.jsonl"""
import json, os, sys, glob
root, out = sys.argv[1], sys.argv[2]
def first_err(path):
    try: txt = open(path, errors='replace').read()
    except OSError: return ''
    keys = ('error', 'Error', 'ERROR', 'unable', 'Unsupported', 'not supported', 'fail', 'Fail', 'singular', 'convergence', 'Timestep', 'timestep', 'abort', 'Abort', 'unknown', 'Unknown', 'undefined', 'Undefined', 'Fatal', 'fatal', 'too few', 'syntax')
    lines = [l.strip() for l in txt.splitlines() if l.strip()]
    for l in lines:
        if not l.startswith('Warning') and 'error' in l.lower(): return l[:300]
    for l in lines:
        if any(k in l for k in keys): return l[:300]
    return lines[-1][:300] if lines else ''
n = 0
with open(out, 'w') as o:
    for cmp in glob.iglob(os.path.join(root, '*', '*', 'comparison.json')):
        c = json.load(open(cmp))
        if c.get('status') != 'BOTH_FAIL': continue
        d = os.path.dirname(cmp)
        rec = {'variant': c['variant'], 'file': c['identity'].get('file'), 'name': c['identity'].get('name'),
               'kind': c['identity'].get('kind'),
               'neo_class': c['neospice'].get('failure_class'), 'ng_class': c['reference'].get('failure_class'),
               'neo_err': first_err(os.path.join(d, 'neospice.stderr')) or first_err(os.path.join(d, 'neospice.stdout')),
               'ng_err': first_err(os.path.join(d, 'reference.stderr')) + ' || ' + first_err(os.path.join(d, 'reference.stdout'))}
        o.write(json.dumps(rec) + '\n'); n += 1
print('both_fail', n)
