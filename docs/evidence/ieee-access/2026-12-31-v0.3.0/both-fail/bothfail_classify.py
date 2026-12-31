#!/usr/bin/env python3
"""Group BOTH_FAIL fixtures by the first neospice error line.
usage: bothfail_classify.py bothfail-raw.jsonl > summary.json
The input comes from ../../2026-11-11-both-fail/bothfail_scan.py and quotes vendor
text, so it is not committed."""
import collections, json, re, sys
FAMILIES = [
    ('text_encoding', r'UTF-\d+ syntax error'),
    ('dialect_syntax', r'unknown parameter \((rser|rpar|tbl)\)|ASRC expression|missing .* in V\(\)|has invalid (gm|gain)|no left paren after POLY|not a POLY card|unknown function|B element requires|LTspiceControlLibrary'),
    ('digital_translation', r'expect_token|logicexp|MIF-ERROR'),
    ('library_structure', r'Mismatch of \.subckt|[Tt]oo (few|many) (parameters for subcircuit|nodes)|formal but|card requires name|uses defective input|unknown subckt|insufficient tokens|No model type|already exists|nesting depth'),
    ('missing_definition', r'Unknown model|unable to find definition of model|Undefined parameter|cannot be evaluated|unrecognized value|references unknown model|unknown parameter|model name is not found|Cannot compute substitute|subcircuit parameter value'),
    ('operating_point', r'operating point failed|Transient op failed|topology ERROR|singular|converge'),
]
def family(r):
    if 'timeout' in (r['neo_class'], r['ng_class']): return 'timeout'
    return next((n for n, rx in FAMILIES if re.search(rx, r['neo_err'])), 'other')
recs = [json.loads(l) for l in open(sys.argv[1])]
out = {}
for v in ('primary', 'isolated_driven'):
    n, libs = collections.Counter(), collections.defaultdict(set)
    for r in recs:
        if r['variant'] == v: f = family(r); n[f] += 1; libs[f].add(r['file'])
    out[v] = {'total': sum(n.values()), 'families': {k: {'fixtures': c, 'libraries': len(libs[k])} for k, c in n.most_common()}}
print(json.dumps(out, indent=1))
