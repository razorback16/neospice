#!/usr/bin/env python3
"""Extract a compact per-fixture ledger from a run_kicad_experiment.py run directory.

Usage: extract_run.py RUN_DIR OUT.jsonl.gz
One line per fixture: case_id, variant, fixture_id, identity, status, and for each
engine: ok, failure_class, returncode, elapsed_seconds, and the first error line.
"""
import gzip
import json
import re
import sys
from pathlib import Path


def first_error(path, limit=300):
    try:
        text = Path(path).read_text(errors='replace')
    except OSError:
        return None
    lines = [l.strip() for l in text.splitlines() if l.strip()]
    # Prefer explicit error lines; never report a warning when an error exists.
    for line in lines:
        if re.match(r'(?i)(parse error|error|simulation error|fatal|analysis error)\b', line):
            return line[:limit]
    for line in lines:
        low = line.lower()
        if low.startswith('warning'):
            continue
        if any(k in low for k in ('error', 'fail', 'converge', 'timestep', 'abort', 'singular', 'unknown', 'cannot')):
            return line[:limit]
    return None


def engine(record, here):
    if record is None:
        return None
    out = dict(ok=record.get('ok'), failure_class=record.get('failure_class'),
               returncode=record.get('returncode'),
               elapsed_seconds=record.get('elapsed_seconds'))
    if not record.get('ok'):
        msg = None
        for key in ('stderr', 'stdout'):
            rec = record.get(key) or {}
            if rec.get('path'):
                msg = first_error(here / Path(rec['path']).name)
                if msg:
                    break
        out['message'] = msg
    return out


def main():
    root, out = Path(sys.argv[1]), sys.argv[2]
    n = 0
    with gzip.open(out, 'wt') as stream:
        for comp in sorted(root.glob('cases/*/*/comparison.json')):
            data = json.loads(comp.read_text())
            row = dict(case_id=data['case_id'], variant=data['variant'],
                       fixture_id=data['fixture_id'], identity=data['identity'],
                       status=data['status'], neospice=engine(data.get('neospice'), comp.parent),
                       reference=engine(data.get('reference'), comp.parent))
            stream.write(json.dumps(row, sort_keys=True) + '\n')
            n += 1
    print(n, 'fixtures')


if __name__ == '__main__':
    main()
