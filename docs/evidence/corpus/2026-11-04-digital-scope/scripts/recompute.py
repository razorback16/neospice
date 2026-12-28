#!/usr/bin/env python3
"""Recompute archived corpus results under the digital-primitive scope.

No simulator is run. Inputs (paths are arguments; hashes are checked):

  --scope     ../scope-digital-v1.json (this directory)
  --manifest  frozen input manifest c2c94732 (case and fixture IDs)
  --ck36      docs/evidence/joss/2026-09-11-checkpoint36-corpus-run47-records.json.gz
  --ck36-tree extracted checkpoint 36 case tree (for the trivial-match split only)
  --run1028   per-fixture ledger of the 2026-10-28 run, built by
              ../../2026-11-04-ngonly-investigation/scripts/extract_run.py
  --out       output data directory

The checkpoint 36 per-fixture records and its summary must agree before the
scope is applied, and the 2026-10-28 ledger must agree with its archived
summary.json. Primary and isolated-driven counts are never pooled.
"""
import argparse
import csv
import gzip
import hashlib
import io
import json
import re
import sys
from collections import Counter
from pathlib import Path

REPO = Path(__file__).resolve().parents[5]
sys.path.insert(0, str(REPO / 'tools'))
from kicad_experiment import apply_scope, scope_case_ids, load_scope  # noqa: E402
from compare_kicad_models import is_trivial_solution  # noqa: E402

EXPECTED = {
    'manifest': 'c2c947323373b3c61604f8bdef1931cb0baff0f04e88b1c35d58a65a1b2ea542',
    'ck36': '8572c8f05e40acbd8a15a8dd8018627b2b04bbd58b5a15c8bbff82501a3d00bf',
    'run1028': '8f70802004c55102c0ceaa244704ebfb15bbc9f69ca07c622555fe1c165e7b39',
}
CK36_SUMMARY = REPO / 'docs/evidence/joss/2026-09-11-checkpoint36-corpus-run47-summary.json'
RUN1028_SUMMARY = REPO / 'docs/evidence/ieee-access/2026-11-03-corpus-amdlu-regression/summary.json'
VARIANTS = ('primary', 'isolated_driven')
# The triage page's digital class: PSpice digital .model types anywhere in the
# included library (docs/evidence/joss/2026-09-11-checkpoint36-triage.md). Reproduced here only to
# reconcile that class with the hierarchy-based criterion.
LIBRARY_DIGITAL = re.compile(r'(?im)^\s*\.model\s+\S+\s+(ugate|ueff|utgate|ugff|uio|dinput|doutput|upld)\b')


def sha256(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for chunk in iter(lambda: f.read(1 << 20), b''):
            h.update(chunk)
    return h.hexdigest()


def record(path, label):
    digest = sha256(path)
    if label in EXPECTED and digest != EXPECTED[label]:
        raise SystemExit(f'{label}: sha256 {digest} != {EXPECTED[label]}')
    return dict(path=str(path), sha256=digest, bytes=Path(path).stat().st_size)


def plain(counter_by_variant):
    return {v: dict(sorted(counter_by_variant[v].items())) for v in VARIANTS if v in counter_by_variant}


def metrics(counts, trivial):
    out = {}
    for v in VARIANTS:
        c = counts[v]
        total, both = sum(c.values()), c.get('MATCH', 0) + c.get('MISMATCH', 0)
        out[v] = dict(total=total, both_successful=both,
                      matched_fraction_all=c.get('MATCH', 0) / total,
                      conditional_match_fraction=c.get('MATCH', 0) / both,
                      both_trivial_matches=trivial[v])
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    for name in ('scope', 'manifest', 'ck36', 'ck36-tree', 'run1028', 'run1028-tree', 'out', 'corpus'):
        ap.add_argument('--' + name, type=Path, required=True)
    args = ap.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    inputs = dict(scope=record(args.scope, 'scope'), manifest=record(args.manifest, 'manifest'),
                  ck36_records=record(args.ck36, 'ck36'), run1028_ledger=record(args.run1028, 'run1028'),
                  ck36_summary=record(CK36_SUMMARY, 'ck36_summary'),
                  run1028_summary=record(RUN1028_SUMMARY, 'run1028_summary'))

    scope = load_scope(args.scope)
    assert scope['base_manifest']['sha256'] == inputs['manifest']['sha256']
    excluded = scope_case_ids(scope)
    exclusion = scope['exclusions'][0]
    evidence = {c['case_id']: c for c in exclusion['cases']}

    manifest = json.load(open(args.manifest))
    fixture_ids = {(c['case_id'], f['variant']): f['fixture_id'] for c in manifest['cases'] for f in c['fixtures']}

    # --- checkpoint 36 -------------------------------------------------------
    ck = json.load(gzip.open(args.ck36))
    ck_rows = ck['fixture_outcomes']
    ck_summary = json.load(open(CK36_SUMMARY))
    assert {(r['case_id'], r['variant']): r['fixture_id'] for r in ck_rows} == fixture_ids
    before = {v: Counter() for v in VARIANTS}
    for r in ck_rows:
        before[r['variant']][r['status']] += 1
    assert plain(before) == {v: dict(sorted(ck_summary['counts_by_variant'][v].items())) for v in VARIANTS}
    ck_scoped = apply_scope(ck_rows, excluded)

    # Trivial-match split: the summary's both_trivial_matches minus the
    # excluded MATCH fixtures whose two solutions are both trivial. Each
    # comparison.json read is checked against the archived artifact hash.
    excluded_trivial = Counter()
    for r in ck_rows:
        if r['status'] == 'MATCH' and r['case_id'] in excluded:
            path = args.ck36_tree / r['record']
            assert sha256(path) == ck['artifact_sha256'][r['record']], path
            data = json.loads(path.read_text())
            if is_trivial_solution(data['neospice']['values']) and is_trivial_solution(data['reference']['values']):
                excluded_trivial[r['variant']] += 1
    trivial = {v: ck_summary['metrics'][v]['both_trivial_matches'] - excluded_trivial[v] for v in VARIANTS}
    ck_scoped['metrics'] = metrics({v: Counter(ck_scoped['counts_by_variant'][v]) for v in VARIANTS}, trivial)
    ck_scoped['excluded_both_trivial_matches'] = dict(excluded_trivial)

    # Reconcile the triage page's library-based digital class.
    library_cache = {}

    def library_digital(rel):
        if rel not in library_cache:
            library_cache[rel] = bool(LIBRARY_DIGITAL.search((args.corpus / rel).read_text(errors='replace')))
        return library_cache[rel]
    triage = {}
    by_case = {(r['case_id'], r['variant']): r for r in ck_rows}
    for v in VARIANTS:
        table = Counter()
        for r in ck_rows:
            if r['variant'] == v and r['status'] == 'MISMATCH':
                table[f"library_digital={library_digital(r['identity']['file'])},excluded={r['case_id'] in excluded}"] += 1
        triage[v + '_mismatch'] = dict(sorted(table.items()))
    remaining = [r for r in ck_rows if r['variant'] == 'primary' and r['status'] == 'MISMATCH'
                 and r['case_id'] not in excluded and library_digital(r['identity']['file'])]
    triage['library_digital_in_scope_primary_mismatch'] = dict(
        count=len(remaining),
        files=dict(Counter(r['identity']['file'] for r in remaining)),
        driven_status=dict(Counter(by_case[(r['case_id'], 'isolated_driven')]['status']
                                   if (r['case_id'], 'isolated_driven') in by_case else 'absent'
                                   for r in remaining)))
    ck_scoped['triage_reconciliation'] = triage

    # --- 2026-10-28 run ------------------------------------------------------
    rows = [json.loads(l) for l in gzip.open(args.run1028, 'rt')]
    alt = json.load(open(RUN1028_SUMMARY))['main']
    assert {(r['case_id'], r['variant']): r['fixture_id'] for r in rows} == fixture_ids
    before1028 = {v: Counter() for v in VARIANTS}
    for r in rows:
        before1028[r['variant']][r['status']] += 1
    assert plain(before1028) == {v: dict(sorted(alt['counts_by_variant'][v].items())) for v in VARIANTS}
    run_scoped = apply_scope(rows, excluded)

    # Validation against what neospice b394d70 actually reported. This is a
    # consistency check of the static scan, not part of the criterion.
    def neo_digital(r):
        msg = (r['neospice'] or {}).get('message') or ''
        return 'digital primitive' in msg or 'digital interface device' in msg
    validation = Counter()
    for r in rows:
        validation[f"{r['variant']}:static={r['case_id'] in excluded},neospice_digital_error={neo_digital(r)}"] += 1
    run_scoped['validation_against_neospice_messages'] = dict(sorted(validation.items()))
    # Flagged fixtures where neospice reported no digital error: why not?
    port = re.compile(r"Subcircuit '([^']+)' expects (\d+) port\(s\) but got (\d+)")
    unexplained = Counter()
    for r in rows:
        if r['case_id'] not in excluded or neo_digital(r):
            continue
        if r['neospice']['ok']:
            stderr = (args.run1028_tree / 'cases' / r['case_id'] / r['variant'] / 'neospice.stderr').read_text(errors='replace')
            m = port.search(stderr)
            reason = ('X instance of the case subcircuit skipped for a port-count mismatch'
                      if m and m.group(1).lower() == r['identity']['name'] else 'unexplained')
        else:
            reason = 'neospice failed earlier: ' + r['neospice']['failure_class']
        unexplained[f"{r['variant']}:{r['status']}:{reason}"] += 1
    run_scoped['flagged_without_neospice_digital_error'] = dict(sorted(unexplained.items()))

    # --- per-fixture table of excluded fixtures --------------------------------
    by1028 = {(r['case_id'], r['variant']): r for r in rows}
    buf = io.StringIO()
    w = csv.writer(buf, lineterminator='\n')
    w.writerow(['case_id', 'variant', 'file', 'name', 'evidence_kind', 'evidence_source', 'evidence_line',
                'evidence_card', 'status_ck36', 'status_2026_10_28', 'neospice_message_2026_10_28'])
    for (case, variant), r in sorted(by_case.items()):
        if case not in excluded:
            continue
        e = evidence[case]
        n = by1028[(case, variant)]
        w.writerow([case, variant, e['file'], e['name'], e['evidence']['kind'], e['evidence']['source'],
                    e['evidence']['line'], e['evidence']['card'], r['status'], n['status'],
                    (n['neospice'] or {}).get('message') or ''])
    (args.out / 'excluded-fixtures.csv.gz').write_bytes(gzip.compress(buf.getvalue().encode(), mtime=0))

    summary = dict(
        criterion_id=exclusion['criterion_id'], criterion=exclusion['criterion'],
        implementation=exclusion['implementation'], label=exclusion['label'],
        excluded_cases=exclusion['excluded_cases'],
        excluded_fixtures_by_variant=exclusion['excluded_fixtures_by_variant'],
        inputs=inputs,
        checkpoint36=dict(unscoped_counts_by_variant=plain(before), **ck_scoped),
        run_2026_10_28=dict(unscoped_counts_by_variant=plain(before1028), timeout_seconds=alt['timeout_seconds'],
                            jobs=alt['jobs'], **run_scoped),
        note='Out-of-scope fixtures are not a comparison status. out_of_scope_prior_status_by_variant '
             'records what the unscoped runs called them, for disclosure only.')
    (args.out / 'scoped-summary.json').write_text(json.dumps(summary, indent=1, sort_keys=True) + '\n')
    print(json.dumps({k: summary[k] for k in ('excluded_cases', 'excluded_fixtures_by_variant')}, indent=1))
    for run in ('checkpoint36', 'run_2026_10_28'):
        print(run, json.dumps(summary[run]['counts_by_variant']))
        print(run, 'out', json.dumps(summary[run]['out_of_scope_prior_status_by_variant']))


if __name__ == '__main__':
    main()
