"""Corpus outcome counts shared by fig_corpus.py and tab_corpus.py.

Source: the checkpoint-36 full KiCad corpus run against the checksum-pinned
ngspice 47 (docs/evidence/joss/2026-09-11-checkpoint36-*). This is the most
recent full-corpus run with archived per-fixture records in the repository,
and docs/evidence/joss/2026-09-11-checkpoint36-triage.md classifies its mismatches.

Declared scope. Cases that use PSpice digital primitives are out of scope
(docs/evidence/corpus/2026-11-04-digital-scope/). The excluded case IDs come
from the versioned scope overlay scope-digital-v1.json, which a static scan
of the input netlists produces. No simulator outcome is used. Excluded
fixtures are reported as one separate "out of scope" count and never as an
outcome class.

Counts are recomputed from the per-fixture ledger (records.json.gz, 67,359
rows). The unscoped counts must equal the run's summary.json, and the scoped
counts must equal the archived scoped-summary.json; the script stops
otherwise. The trivial-match split under the scope comes from
scoped-summary.json, which derived it from the hash-checked case tree. The
primary-mismatch triage classes are parsed from the table in
docs/evidence/joss/2026-09-11-checkpoint36-triage.md and must sum to the scoped primary MISMATCH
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
OUT_OF_SCOPE_LABEL = "out of scope: digital primitives"


ALT_RUN = common.IEEE_EVIDENCE / "2026-11-03-corpus-amdlu-regression/summary.json"
ALT_KEY = "main"  # the b394d70 binary; its src/ equals the release revision 368e4eb


def load_scope():
    """Excluded case IDs and the scope record, checked against the scoped summary."""
    scope = json.load(open(common.log_input(common.CORPUS_SCOPE)))
    scoped = json.load(open(common.log_input(common.CORPUS_SCOPED_SUMMARY)))
    assert scope["schema"] == "neospice-kicad-scope-v1"
    (exclusion,) = scope["exclusions"]
    assert exclusion["label"] == OUT_OF_SCOPE_LABEL
    assert scoped["inputs"]["scope"]["sha256"] == common.sha256(common.CORPUS_SCOPE)
    ids = set(exclusion["case_ids"])
    assert len(ids) == exclusion["excluded_cases"] == scoped["excluded_cases"]
    return ids, exclusion, scoped


def load(run="checkpoint36"):
    if run != "checkpoint36":
        return load_alt()
    summary = json.load(open(common.log_input(common.CORPUS_SUMMARY)))
    records = json.load(gzip.open(common.log_input(common.CORPUS_RECORDS)))
    excluded, exclusion, scoped = load_scope()
    assert summary["complete"] is True
    assert scoped["inputs"]["ck36_records"]["sha256"] == common.sha256(common.CORPUS_RECORDS)
    outcomes = records["fixture_outcomes"]
    unscoped = {v: Counter() for v in VARIANTS}
    counts = {v: Counter() for v in VARIANTS}
    out_of_scope = Counter()
    cases = {v: set() for v in VARIANTS}
    for r in outcomes:
        unscoped[r["variant"]][r["status"]] += 1
        if r["case_id"] in excluded:
            out_of_scope[r["variant"]] += 1
            continue
        counts[r["variant"]][r["status"]] += 1
        cases[r["variant"]].add(r["case_id"])
    for v in VARIANTS:
        assert dict(unscoped[v]) == summary["counts_by_variant"][v], v
        assert dict(counts[v]) == scoped["checkpoint36"]["counts_by_variant"][v], v
        assert out_of_scope[v] == exclusion["excluded_fixtures_by_variant"][v], v
    assert sum(sum(c.values()) for c in unscoped.values()) == summary["fixture_records"] == len(outcomes)
    n_cases = len(cases["primary"])
    assert cases["isolated_driven"] <= cases["primary"]
    assert n_cases + len(excluded) == len({r["case_id"] for r in outcomes})
    reference = records["preflight"]["reference_version"]["stdout"]
    assert "ngspice-47" in reference
    metrics = scoped["checkpoint36"]["metrics"]
    display = {}
    for v in VARIANTS:
        trivial = metrics[v]["both_trivial_matches"]
        assert 0 <= trivial <= counts[v]["MATCH"]
        display[v] = Counter(counts[v])
        display[v]["MATCH_TRIVIAL"] = trivial
        display[v]["MATCH_NONTRIVIAL"] = counts[v]["MATCH"] - trivial
        del display[v]["MATCH"]
    return dict(counts=counts, display=display, display_order=DISPLAY, metrics=metrics, n_cases=n_cases,
                n_fixtures=sum(sum(c.values()) for c in counts.values()), failure_classes=summary["failure_classes"],
                excluded_cases=len(excluded), out_of_scope=dict(out_of_scope),
                n_cases_unscoped=n_cases + len(excluded), n_fixtures_unscoped=len(outcomes))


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
    """Full corpus run of 2026-10-28 (summary counts archived by I3).

    The per-fixture ledger of this run is not in the repository. The scoped
    counts come from scoped-summary.json, which recomputed them from the
    hash-identified ledger; here they must add back, with the out-of-scope
    fixtures, to the archived unscoped summary. There is no trivial-match
    metric, so MATCH is not split and no triage classes exist for it.
    """
    summary = json.load(open(common.log_input(ALT_RUN)))[ALT_KEY]
    excluded, exclusion, scoped = load_scope()
    assert summary["complete"] is True and summary["reference_version_matches"] is True
    assert "ngspice-47" in summary["reference_version"]["stdout"]
    run = scoped["run_2026_10_28"]
    counts = {v: Counter(run["counts_by_variant"][v]) for v in VARIANTS}
    out_of_scope = {}
    for v in VARIANTS:
        prior = Counter(run["out_of_scope_prior_status_by_variant"][v])
        assert counts[v] + prior == Counter(summary["counts_by_variant"][v]), v
        out_of_scope[v] = sum(prior.values())
        assert out_of_scope[v] == exclusion["excluded_fixtures_by_variant"][v]
    n = sum(sum(c.values()) for c in counts.values())
    assert n + sum(out_of_scope.values()) == summary["completed_fixtures"]
    return dict(counts=counts, display={v: Counter(counts[v]) for v in VARIANTS}, metrics=None,
                n_cases=sum(counts["primary"].values()), n_fixtures=n, failure_classes=None,
                display_order=[s for s in STATUSES], timeout_s=summary["timeout_seconds"],
                jobs=summary["jobs"], excluded_cases=len(excluded), out_of_scope=out_of_scope,
                n_cases_unscoped=sum(counts["primary"].values()) + len(excluded),
                n_fixtures_unscoped=summary["completed_fixtures"])
