#!/usr/bin/env python3
"""Classify BOTH_FAIL fixtures by the neospice error, which names the construct
that stops the deck. usage: bothfail_classify.py bothfail.jsonl[.gz] > summary.json"""
import json, sys, gzip, re, collections
FAMILIES = [
    ('timeout', None),
    ('xspice_refused', r'XSPICE A device .* is not supported'),
    ('binary_library_text', None),  # transil_ST.lib: decided by file, see below
    ('dialect_syntax', r'unknown parameter \((rser|rpar|tbl)\)|ASRC expression: unexpected character|missing .* in V\(\)|has invalid (gm|gain)|no left paren after POLY|not a POLY card|unknown function|B element requires|LTspiceControlLibrary'),
    ('library_structure', r'Mismatch of \.subckt|Too (few|many) parameters for subcircuit|formal but|card requires name|uses defective input|unknown subckt|insufficient tokens|No model type'),
    ('missing_definition', r'Unknown model|unable to find definition of model|Undefined parameter|cannot be evaluated|unrecognized value|references unknown model|unknown parameter'),
    ('operating_point', r'operating point failed|topology ERROR|singular|converge'),
]
def family(r):
    if 'timeout' in (r['neo_class'], r['ng_class']): return 'timeout'
    if (r['file'] or '').endswith('transil_ST.lib'): return 'binary_library_text'
    for name, rx in FAMILIES:
        if rx and re.search(rx, r['neo_err']): return name
    return 'other'
op = gzip.open if sys.argv[1].endswith('.gz') else open
recs = [json.loads(l) for l in op(sys.argv[1], 'rt')]
out = {}
for v in ('primary', 'isolated_driven'):
    rs = [r for r in recs if r['variant'] == v]
    c = collections.Counter(family(r) for r in rs)
    libs = collections.defaultdict(set)
    for r in rs: libs[family(r)].add(r['file'])
    ex = {}
    for r in rs:
        f = family(r)
        if f not in ex: ex[f] = {'file': r['file'], 'name': r['name'], 'neo_err': r['neo_err'][:160], 'ng_err': r['ng_err'][:160]}
    out[v] = {'total': len(rs), 'families': {k: {'fixtures': n, 'libraries': len(libs[k]), 'example': ex[k]} for k, n in c.most_common()}}
print(json.dumps(out, indent=1))
