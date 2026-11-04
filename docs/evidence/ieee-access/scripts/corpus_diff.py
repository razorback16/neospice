"""Compare two run_kicad_experiment outputs fixture by fixture.

Copied from the 2026-10-27 session scratch script (corpus_diff.py) used for
the 3fd9ca3-vs-b394d70 corpus comparison; only the output path became an
argument. Usage: corpus_diff.py MAIN_RUN BRANCH_RUN OUT.json

Reports status transitions and, for fixtures where neospice succeeded in
both runs, whether its values are bit-identical.
"""
import collections
import json
import math
import os
import sys

a_dir, b_dir, out_json = sys.argv[1], sys.argv[2], sys.argv[3]  # main, branch, output


def records(root):
    out = {}
    cases = os.path.join(root, "cases")
    for case in os.listdir(cases):
        for variant in os.listdir(os.path.join(cases, case)):
            p = os.path.join(cases, case, variant, "comparison.json")
            if os.path.exists(p):
                out[(case, variant)] = p
    return out


ra, rb = records(a_dir), records(b_dir)
print("fixtures main", len(ra), "branch", len(rb), "common", len(ra.keys() & rb.keys()))

transitions = collections.Counter()
changed_values = []
identical = 0
neo_fail_changes = []
for key in sorted(ra.keys() & rb.keys()):
    a = json.load(open(ra[key]))
    b = json.load(open(rb[key]))
    if a["status"] != b["status"]:
        transitions[(key[1], a["status"], b["status"])] += 1
    na, nb = a["neospice"], b["neospice"]
    if na["ok"] != nb["ok"] or na.get("failure_class") != nb.get("failure_class"):
        neo_fail_changes.append((key, na.get("failure_class"), nb.get("failure_class"),
                                 a["identity"], a["status"], b["status"]))
        continue
    if not na["ok"]:
        continue
    va, vb = na.get("values") or {}, nb.get("values") or {}
    if va == vb:
        identical += 1
        continue
    worst = 0.0
    worst_sig = None
    for s in va.keys() | vb.keys():
        x, y = va.get(s), vb.get(s)
        if x is None or y is None:
            worst, worst_sig = math.inf, s
            break
        d = abs(x - y) / max(abs(x), abs(y), 1e-12)
        if d > worst:
            worst, worst_sig = d, s
    changed_values.append((worst, worst_sig, key, a["identity"], a["status"], b["status"]))

print("neospice values bit-identical:", identical)
print("neospice values changed:", len(changed_values))
print("neospice success/failure-class changes:", len(neo_fail_changes))
print("status transitions (variant, main -> branch):")
for (v, s1, s2), n in sorted(transitions.items()):
    print(f"  {v:16} {s1:12} -> {s2:12} {n}")
changed_values.sort(key=lambda t: -t[0])
print("largest value changes (relative):")
for w, sig, key, ident, s1, s2 in changed_values[:40]:
    print(f"  {w:9.2e} {sig:24} {key[1]:16} {s1}->{s2} {ident['file']}::{ident['name']}")
print("neospice failure changes:")
for key, fa, fb, ident, s1, s2 in neo_fail_changes[:40]:
    print(f"  {key[1]:16} {fa} -> {fb}  {s1}->{s2} {ident['file']}::{ident['name']}")
json.dump({"changed_values": [(w, s, k, i, s1, s2) for w, s, k, i, s1, s2 in changed_values],
           "neo_fail_changes": neo_fail_changes},
          open(out_json, "w"),
          default=str)
