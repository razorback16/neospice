#!/usr/bin/env python3
"""Classify KiCad-corpus cases where neospice simulates and ngspice 47 cannot.

Input: an extracted run directory of tools/run_kicad_experiment.py, e.g. the
checkpoint 36 archive docs/evidence/joss/2026-09-11-checkpoint36-full-corpus.tar.gz
(extract it to a scratch directory first). Reads run.json and every
cases/<case>/<variant>/{comparison.json,neospice.stderr,reference.stderr}.

The runner's own fixture statuses are used unchanged:
  NEO_ONLY     neospice ok with a non-trivial OP, ngspice failed
  NEO_TRIVIAL  neospice ok but every node |v| < 1e-6 V (unexcited fixture), ngspice failed
  MATCH / MISMATCH / NG_ONLY / BOTH_FAIL as usual.
Only primary fixtures can be NEO_TRIVIAL; isolated_driven fixtures always
carry a 5 V / 1 kOhm stimulus.

Case-level classes (one per declaration case), checked in this order:

  X_timeout        ngspice's failure on the deciding fixture was a timeout
                   (machine-load dependent, never counted as "ngspice cannot").
  A_validated      primary NEO_ONLY (ngspice fails on the vendor library as
                   shipped, neospice gives a non-trivial OP) AND the
                   isolated_driven variant is MATCH (ngspice can simulate the
                   extracted device and agrees with neospice).
  B_ng_fails_both  primary NEO_ONLY or NEO_TRIVIAL AND isolated_driven NEO_ONLY:
                   ngspice fails on both the shipped library and the isolated
                   dependency-closed extraction; neospice gives a non-trivial
                   driven OP. No reference value exists.
  C_primary_only   primary NEO_ONLY, no isolated_driven variant (.model cases
                   and the few subcircuits the helper could not isolate).
  D_disagree       primary NEO_ONLY AND isolated_driven MISMATCH.
  E_other_neo      primary NEO_ONLY AND isolated_driven NG_ONLY or BOTH_FAIL.
  T_trivial_valid  primary NEO_TRIVIAL AND isolated_driven MATCH (ngspice cannot
                   load the shipped library; the primary neospice result is an
                   unexcited ~0 V fixture; the device itself is validated only
                   through the driven extraction).
  T_trivial_other  primary NEO_TRIVIAL with any other driven outcome.
  (cases with neither primary NEO_ONLY nor NEO_TRIVIAL and no driven
   NEO_ONLY are not counted; driven-only NEO_ONLY cases are reported as
   N_driven_only.)

For every counted case, two neospice-side flags come from neospice.stderr of
the deciding fixture(s), and again per variant:
  dropped   neospice reported skipping/ignoring/defaulting something
  topo_err  neospice reported a topology ERROR (e.g. node disconnected from ground)
"driven_clean" = the isolated, dependency-closed deck produced neither flag,
so nothing in the target's own dependency closure was dropped or defaulted.
and the ngspice failure is sub-classified from reference.stderr.

Output: JSON with class counts, flag counts, ngspice failure causes per class,
per-library-file counts, and the full per-case list (for sampling).

Usage: classify_parse_robustness.py RUN_DIR OUT.json
"""
import collections
import json
import os
import re
import sys

DROPPED = re.compile(r"skipp|ignor|defaulting|not supported|unsupported|unknown", re.I)
TOPO_ERR = re.compile(r"\[topology ERROR\]")

# ngspice 47 stderr/stdout patterns -> cause (first match wins)
NG_CAUSES = [
    ("utf8_or_binary_garbage", re.compile(r"UTF-8 syntax error", re.I)),
    ("double_free_or_crash", re.compile(r"double free|corruption|segmentation|core dumped|Abort", re.I)),
    ("unknown_subckt_or_model", re.compile(r"unknown subckt|could not find .*model|unable to find definition of model|no such model|model .* not found|unknown model", re.I)),
    ("undefined_parameter_or_function", re.compile(r"undefined (parameter|function|variable)|unknown (parameter|function)|parameter .* not defined|no value for|could not evaluate|undefined.*identifier", re.I)),
    ("too_few_or_bad_parameters", re.compile(r"too few|too many|wrong number|bad (parameter|syntax)|syntax error|could not parse|expression error|error on line|parse error|\bmismatch\b", re.I)),
    ("unknown_device_or_dialect", re.compile(r"unknown device|unrecognized|not (yet )?supported|unsupported|unknown (element|instance|letter)", re.I)),
    ("singular_or_convergence", re.compile(r"singular matrix|timestep too small|no convergence|gmin stepping failed|source stepping failed|iteration limit", re.I)),
]


def read(path):
    try:
        with open(path, errors="replace") as f:
            return f.read()
    except FileNotFoundError:
        return ""


def ng_cause(fixdir):
    text = read(os.path.join(fixdir, "reference.stderr")) + "\n" + read(os.path.join(fixdir, "reference.stdout"))
    for name, rx in NG_CAUSES:
        if rx.search(text):
            return name
    return "other"


def first_error_line(fixdir):
    text = read(os.path.join(fixdir, "reference.stderr"))
    for line in text.splitlines():
        if re.search(r"error|fatal|unknown|undefined|could not|double free", line, re.I):
            return line.strip()[:200]
    lines = [l for l in text.splitlines() if l.strip()]
    return lines[0][:200] if lines else ""


def main():
    root, out_path = sys.argv[1], sys.argv[2]
    run = json.load(open(os.path.join(root, "run.json")))
    fixtures = collections.defaultdict(dict)
    for f in run["fixtures"]:
        fixtures[f["case_id"]][f["variant"]] = f
    cases = []
    for case_id, variants in fixtures.items():
        info = {"case_id": case_id}
        for v in ("primary", "isolated_driven"):
            if v not in variants:
                continue
            d = os.path.join(root, "cases", case_id, v)
            c = json.load(open(os.path.join(d, "comparison.json")))
            info["identity"] = c["identity"]
            info[v] = {
                "status": c["status"],
                "ng_failure_class": c["reference"]["failure_class"],
                "neo_failure_class": c["neospice"]["failure_class"],
                "dir": d,
            }
        p = info.get("primary", {}).get("status")
        dv = info.get("isolated_driven", {}).get("status")
        if p not in ("NEO_ONLY", "NEO_TRIVIAL") and dv != "NEO_ONLY":
            continue
        if p not in ("NEO_ONLY", "NEO_TRIVIAL"):
            cls = "N_driven_only"
            deciding = ["isolated_driven"]
        elif p == "NEO_ONLY":
            cls = {"MATCH": "A_validated", "NEO_ONLY": "B_ng_fails_both", None: "C_primary_only",
                   "MISMATCH": "D_disagree"}.get(dv, "E_other_neo")
            deciding = ["primary", "isolated_driven"] if cls == "B_ng_fails_both" else ["primary"]
        else:
            cls = {"MATCH": "T_trivial_valid", "NEO_ONLY": "B_ng_fails_both"}.get(dv, "T_trivial_other")
            deciding = ["primary", "isolated_driven"] if cls == "B_ng_fails_both" else ["primary"]
        if any(info[v]["ng_failure_class"] == "timeout" for v in deciding):
            cls = "X_timeout"
        info["class"] = cls
        neo_err = "".join(read(os.path.join(info[v]["dir"], "neospice.stderr")) for v in deciding)
        info["dropped"] = bool(DROPPED.search(neo_err))
        info["topo_err"] = bool(TOPO_ERR.search(neo_err))
        # Per-variant flags. The primary deck includes the whole vendor library,
        # so its warnings may concern unrelated declarations; the isolated
        # driven deck holds only the target and its dependency closure.
        for v in ("primary", "isolated_driven"):
            if v in info:
                t = read(os.path.join(info[v]["dir"], "neospice.stderr"))
                info[v]["neo_dropped"] = bool(DROPPED.search(t))
                info[v]["neo_topo_err"] = bool(TOPO_ERR.search(t))
        info["ng_cause_primary"] = ng_cause(info["primary"]["dir"]) if "primary" in info else None
        info["ng_error_primary"] = first_error_line(info["primary"]["dir"]) if "primary" in info else None
        if "isolated_driven" in info:
            info["ng_cause_driven"] = ng_cause(info["isolated_driven"]["dir"])
            info["ng_error_driven"] = first_error_line(info["isolated_driven"]["dir"])
        cases.append(info)

    by_class = collections.Counter(c["class"] for c in cases)
    flags = {k: {"dropped": sum(c["dropped"] for c in cases if c["class"] == k),
                 "topo_err": sum(c["topo_err"] for c in cases if c["class"] == k),
                 "clean": sum(not c["dropped"] and not c["topo_err"] for c in cases if c["class"] == k)}
             for k in by_class}
    flags_driven = {k: {"driven_clean": sum(1 for c in cases if c["class"] == k and "isolated_driven" in c
                                            and not c["isolated_driven"]["neo_dropped"]
                                            and not c["isolated_driven"]["neo_topo_err"]),
                        "driven_dropped": sum(1 for c in cases if c["class"] == k and "isolated_driven" in c
                                              and c["isolated_driven"]["neo_dropped"])}
                    for k in by_class}
    causes = {k: dict(collections.Counter(c["ng_cause_primary"] for c in cases if c["class"] == k).most_common())
              for k in by_class}
    causes_driven = {k: dict(collections.Counter(c.get("ng_cause_driven") for c in cases if c["class"] == k).most_common())
                     for k in by_class}
    ng_class = {k: dict(collections.Counter(c["primary"]["ng_failure_class"] for c in cases
                                            if c["class"] == k and "primary" in c).most_common())
                for k in by_class}
    files = {k: len({c["identity"]["file"] for c in cases if c["class"] == k}) for k in by_class}
    top_files = {k: collections.Counter(c["identity"]["file"] for c in cases if c["class"] == k).most_common(15)
                 for k in by_class}
    kinds = {k: dict(collections.Counter(c["identity"]["kind"] for c in cases if c["class"] == k))
             for k in by_class}
    report = {
        "run_dir": root, "fixtures_in_plan": len(run["fixtures"]), "cases_in_plan": len(fixtures),
        "counts_by_variant": run.get("counts_by_variant"),
        "class_counts": dict(sorted(by_class.items())),
        "neospice_flags_by_class": flags,
        "neospice_driven_flags_by_class": flags_driven,
        "ngspice_primary_failure_class_by_class": ng_class,
        "ngspice_primary_cause_by_class": causes,
        "ngspice_driven_cause_by_class": causes_driven,
        "distinct_library_files_by_class": files,
        "top_library_files_by_class": top_files,
        "declaration_kind_by_class": kinds,
        "cases": [{k: v for k, v in c.items()} for c in cases],
    }
    for c in report["cases"]:
        for v in ("primary", "isolated_driven"):
            if v in c:
                c[v]["dir"] = os.path.relpath(c[v]["dir"], root)
    json.dump(report, open(out_path, "w"), indent=1)
    print(json.dumps({k: report[k] for k in report if k != "cases"}, indent=1))


if __name__ == "__main__":
    main()
