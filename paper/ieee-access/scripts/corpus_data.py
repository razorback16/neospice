"""Corpus outcome counts shared by fig_corpus.py and tab_corpus.py.

Source: the checkpoint-36 full KiCad corpus run against the checksum-pinned
ngspice 47 (docs/evidence/joss/2026-09-11-checkpoint36-*). This is the most
recent full-corpus run with archived per-fixture records in the repository,
and docs/corpus-mismatch-triage.md classifies its mismatches.

Counts are recomputed from the per-fixture ledger (records.json.gz, 67,359
rows) and must equal the run's summary.json; the script stops otherwise.
The primary-mismatch triage classes are parsed from the table in
docs/corpus-mismatch-triage.md and must sum to the ledger's primary MISMATCH
count.
"""
import gzip
import json
import re
from collections import Counter

import common

VARIANTS = ["primary", "isolated_driven"]
VARIANT_LABEL = {"primary": "Primary", "isolated_driven": "Isolated, driven"}
# Display order and meaning. NEO_TRIVIAL is the subset of "neospice succeeds,
# ngspice fails" whose neospice solution is trivial (all node voltages below
# the historical threshold), see tools/run_kicad_experiment.py.
STATUSES = ["MATCH", "MISMATCH", "NEO_ONLY", "NEO_TRIVIAL", "NG_ONLY", "BOTH_FAIL"]
# MATCH is split for display into MATCH_NONTRIVIAL and MATCH_TRIVIAL, using the
# run's own `both_trivial_matches` metric (both engines return an all-node
# voltage solution below the historical triviality threshold).
DISPLAY = ["MATCH_NONTRIVIAL", "MATCH_TRIVIAL", "MISMATCH", "NEO_ONLY", "NEO_TRIVIAL", "NG_ONLY", "BOTH_FAIL"]
STATUS_LABEL = {
    "MATCH": "Match",
    "MATCH_NONTRIVIAL": "Match",
    "MATCH_TRIVIAL": "Match (both trivial)",
    "MISMATCH": "Mismatch",
    "NEO_ONLY": "neospice only",
    "NEO_TRIVIAL": "neospice only (trivial sol.)",
    "NG_ONLY": "ngspice only",
    "BOTH_FAIL": "Both fail",
}


ALT_RUN = common.IEEE_EVIDENCE / "2026-11-03-corpus-amdlu-regression/summary.json"
ALT_KEY = "main"  # the b394d70 binary; its src/ equals the release revision 368e4eb


def load(run="checkpoint36"):
    if run != "checkpoint36":
        return load_alt()
    summary = json.load(open(common.log_input(common.CORPUS_SUMMARY)))
    records = json.load(gzip.open(common.log_input(common.CORPUS_RECORDS)))
    assert summary["complete"] is True
    outcomes = records["fixture_outcomes"]
    counts = {v: Counter() for v in VARIANTS}
    cases = {v: set() for v in VARIANTS}
    for r in outcomes:
        counts[r["variant"]][r["status"]] += 1
        cases[r["variant"]].add(r["case_id"])
    for v in VARIANTS:
        assert dict(counts[v]) == summary["counts_by_variant"][v], v
    assert sum(sum(c.values()) for c in counts.values()) == summary["fixture_records"] == len(outcomes)
    n_cases = len(cases["primary"])
    assert cases["isolated_driven"] <= cases["primary"]
    reference = records["preflight"]["reference_version"]["stdout"]
    assert "ngspice-47" in reference
    display = {}
    for v in VARIANTS:
        trivial = summary["metrics"][v]["both_trivial_matches"]
        assert 0 <= trivial <= counts[v]["MATCH"]
        display[v] = Counter(counts[v])
        display[v]["MATCH_TRIVIAL"] = trivial
        display[v]["MATCH_NONTRIVIAL"] = counts[v]["MATCH"] - trivial
        del display[v]["MATCH"]
    return dict(counts=counts, display=display, display_order=DISPLAY, metrics=summary["metrics"], n_cases=n_cases,
                n_fixtures=len(outcomes), failure_classes=summary["failure_classes"])


def triage_classes(primary_mismatch):
    """Rows of the 'Primary-variant mismatches by class' table."""
    text = open(common.log_input(common.CORPUS_TRIAGE)).read()
    section = text.split("## Primary-variant mismatches by class", 1)[1].split("\n## ", 1)[0]
    rows = []
    for line in section.splitlines():
        m = re.match(r"\|\s*([^|]+?)\s*\|\s*(\d[\d,]*)\s*\|\s*([^|]*?)\s*\|\s*([^|]*?)\s*\|", line)
        if m and m.group(1) not in ("Class",):
            rows.append(dict(cls=m.group(1).strip(), count=int(m.group(2).replace(",", "")),
                             driven=m.group(3).strip(), reading=m.group(4).strip()))
    assert sum(r["count"] for r in rows) == primary_mismatch, rows
    return rows


def load_alt():
    """Full corpus run of 2026-10-28 (summary counts only, archived by I3).

    Only per-variant counts are archived for this run: there is no
    per-fixture ledger in the repository and no trivial-match metric, so MATCH
    is not split and no triage classes exist for it.
    """
    summary = json.load(open(common.log_input(ALT_RUN)))[ALT_KEY]
    assert summary["complete"] is True and summary["reference_version_matches"] is True
    assert "ngspice-47" in summary["reference_version"]["stdout"]
    counts = {v: Counter(summary["counts_by_variant"][v]) for v in VARIANTS}
    n = sum(sum(c.values()) for c in counts.values())
    assert n == summary["completed_fixtures"]
    return dict(counts=counts, display={v: Counter(counts[v]) for v in VARIANTS}, metrics=None,
                n_cases=sum(counts["primary"].values()), n_fixtures=n, failure_classes=None,
                display_order=[s for s in STATUSES], timeout_s=summary["timeout_seconds"],
                jobs=summary["jobs"])
