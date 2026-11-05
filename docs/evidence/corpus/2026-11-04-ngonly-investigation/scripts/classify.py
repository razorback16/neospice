#!/usr/bin/env python3
"""Classify every fixture whose status changed between checkpoint 36 and the
2026-10-28 main run, and every fixture that is NG_ONLY in either run.

Inputs are compact ledgers made by extract_run.py from each run directory, plus
an optional rerun ledger (same format). Output: a CSV table and a JSON summary.

Usage: classify.py CK36.jsonl.gz MAIN1028.jsonl.gz [RERUN.jsonl.gz] OUT_PREFIX
"""
import csv
import gzip
import json
import re
import sys
from collections import Counter, defaultdict


def load(path):
    return {(r['case_id'], r['variant']): r for r in (json.loads(l) for l in gzip.open(path, 'rt'))}


def kind(message):
    if message is None:
        return ''
    message = re.sub(r"'[^']*'", "'X'", message)
    message = re.sub(r'\([^)]*\)+', '(..)', message)
    message = re.sub(r'[Ll]ine \d+', 'line N', message)
    return message[:140]


def engine(row, name):
    e = row[name] or {}
    return e.get('failure_class'), e.get('message'), e.get('elapsed_seconds')


DIGITAL = ('digital primitive', 'digital interface device')


def cause(o, n):
    """(task class, specific cause) for one fixture's change between runs."""
    on_cls, on_msg, _ = engine(o, 'neospice')
    nn_cls, nn_msg, _ = engine(n, 'neospice')
    or_cls, _, _ = engine(o, 'reference')
    nr_cls, _, _ = engine(n, 'reference')
    reasons = []
    if or_cls != nr_cls:
        if nr_cls == 'timeout' and or_cls is None:
            reasons.append(('ngspice changed', 'reference_timeout_at_10s_under_load'))
        else:
            reasons.append(('ngspice changed', 'reference_outcome_%s_to_%s' % (or_cls, nr_cls)))
    if on_cls != nn_cls or (on_cls and kind(on_msg) != kind(nn_msg)):
        if nn_msg and any(d in nn_msg for d in DIGITAL):
            reasons.append(('neospice errored', 'digital_primitive_rejection_a7deb42'))
        elif nn_cls == 'timeout':
            reasons.append(('neospice timed out', 'neospice_timeout_at_10s'))
        elif on_cls == 'parse_error' and nn_cls is None:
            reasons.append(('neospice fixed', 'parse_fix:' + kind(on_msg)))
        elif on_cls and nn_cls is None:
            reasons.append(('neospice fixed', '%s_fixed' % on_cls))
        elif nn_cls == 'analysis_error':
            reasons.append(('neospice errored', 'nonconvergence_or_analysis_error'))
        elif nn_cls:
            reasons.append(('neospice errored', '%s:%s' % (nn_cls, kind(nn_msg))))
    if o['fixture_id'] != n['fixture_id']:
        reasons.append(('harness or fixture', 'fixture_bytes_differ'))
    if not reasons:
        if o['status'] != n['status']:
            reasons.append(('harness or fixture', 'status_changed_with_same_engine_outcomes'))
        else:
            reasons.append(('unchanged', 'unchanged_failure:%s:%s' % (nn_cls, kind(nn_msg))))
    return reasons


def main():
    old, new = load(sys.argv[1]), load(sys.argv[2])
    rerun = load(sys.argv[3]) if len(sys.argv) > 4 else {}
    prefix = sys.argv[-1]
    rows = []
    for key in sorted(new):
        o, n = old[key], new[key]
        if o['status'] == n['status'] and 'NG_ONLY' not in (o['status'], n['status']):
            continue
        reasons = cause(o, n)
        r = rerun.get(key)
        row = dict(case_id=key[0], variant=key[1], file=n['identity']['file'], name=n['identity']['name'],
                   status_ck36=o['status'], status_1028=n['status'],
                   neo_ck36=engine(o, 'neospice')[0] or 'ok', neo_1028=engine(n, 'neospice')[0] or 'ok',
                   ref_ck36=engine(o, 'reference')[0] or 'ok', ref_1028=engine(n, 'reference')[0] or 'ok',
                   neo_message_1028=kind(engine(n, 'neospice')[1]),
                   task_class=';'.join(sorted({c for c, _ in reasons})),
                   cause=';'.join(sorted({s for _, s in reasons})),
                   status_rerun=r['status'] if r else '',
                   neo_rerun=(engine(r, 'neospice')[0] or 'ok') if r else '',
                   ref_rerun=(engine(r, 'reference')[0] or 'ok') if r else '',
                   neo_seconds_rerun=round(engine(r, 'neospice')[2], 3) if r and engine(r, 'neospice')[2] is not None else '',
                   ref_seconds_rerun=round(engine(r, 'reference')[2], 3) if r and engine(r, 'reference')[2] is not None else '')
        rows.append(row)
    with open(prefix + '.csv', 'w', newline='') as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0]))
        w.writeheader()
        w.writerows(rows)
    summary = dict(
        joined_fixtures=len(new),
        identical_fixture_ids=sum(old[k]['fixture_id'] == new[k]['fixture_id'] for k in new),
        rows=len(rows),
        transitions=Counter('%s %s->%s' % (r['variant'], r['status_ck36'], r['status_1028']) for r in rows),
        transitions_by_cause=defaultdict(Counter),
        ng_only_1028_by_cause=defaultdict(Counter),
        ng_only_1028_rerun_status=defaultdict(Counter),
    )
    for r in rows:
        t = '%s %s->%s' % (r['variant'], r['status_ck36'], r['status_1028'])
        summary['transitions_by_cause'][t][r['cause']] += 1
        if r['status_1028'] == 'NG_ONLY':
            origin = 'persisting' if r['status_ck36'] == 'NG_ONLY' else 'new'
            summary['ng_only_1028_by_cause'][r['variant']]['%s:%s' % (origin, r['cause'])] += 1
            if r['status_rerun']:
                summary['ng_only_1028_rerun_status'][r['variant']]['%s:%s->%s (neo %s)' % (
                    origin, r['cause'], r['status_rerun'], r['neo_rerun'])] += 1
    with open(prefix + '-summary.json', 'w') as f:
        json.dump(summary, f, indent=1, sort_keys=True)
    print(json.dumps(summary, indent=1, sort_keys=True))


if __name__ == '__main__':
    main()
