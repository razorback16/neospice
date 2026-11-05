#!/usr/bin/env python3
"""neospice-only sweep over the retained decks of a run directory.

Runs a neospice binary on every cases/*/*/fixture.cir of RUN_DIR with the same
command and failure classification as run_kicad_experiment.py, and writes one
JSON line per fixture: case_id, variant, ok, failure_class, message, values.
Values are compared to another sweep or to the run's own neospice.json.

Usage: neo_sweep.py TOOLS_DIR RUN_DIR NEOSPICE OUT.jsonl.gz [JOBS] [TIMEOUT]
"""
import gzip
import json
import os
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, sys.argv[1])
import run_kicad_experiment as runner  # noqa: E402
from compare_kicad_models import parse_raw_file  # noqa: E402

run, binary, out = Path(sys.argv[2]), sys.argv[3], sys.argv[4]
jobs = int(sys.argv[5]) if len(sys.argv) > 5 else 4
timeout = float(sys.argv[6]) if len(sys.argv) > 6 else 120.0
env = dict(os.environ, OPENBLAS_NUM_THREADS='1', OMP_NUM_THREADS='1', LC_ALL='C')
scratch = Path(tempfile.mkdtemp(prefix='neosweep-', dir=str(Path(out).resolve().parent)))


def one(deck):
    case, variant = deck.parent.parent.name, deck.parent.name
    raw = scratch / f'{case}-{variant}.raw'
    t0 = time.perf_counter()
    try:
        p = subprocess.run([binary, str(deck), '-D', 'ngbehavior=psa', '-o', str(raw)],
                           cwd=scratch, env=env, capture_output=True, timeout=timeout)
        so, se, code, failure = p.stdout.decode(errors='replace'), p.stderr.decode(errors='replace'), p.returncode, None
    except subprocess.TimeoutExpired:
        so, se, code, failure = '', '', None, 'timeout'
    elapsed = time.perf_counter() - t0
    values = parse_raw_file(raw, require_operating_point=True) if raw.exists() else None
    if raw.exists():
        raw.unlink()
    if failure is None:
        failure = runner.classify_failure(code, so, se, values)
    msg = None
    if failure:
        for line in (se + '\n' + so).splitlines():
            if line.strip() and not line.lower().startswith('warning'):
                msg = line.strip()[:300]
                break
    return dict(case_id=case, variant=variant, ok=failure is None, failure_class=failure,
                message=msg, elapsed_seconds=round(elapsed, 4), values=values if failure is None else None)


decks = sorted(run.glob('cases/*/*/fixture.cir'))
with gzip.open(out, 'wt') as stream, ThreadPoolExecutor(jobs) as pool:
    for row in pool.map(one, decks, chunksize=16):
        stream.write(json.dumps(row, sort_keys=True) + '\n')
os.rmdir(scratch)
print(len(decks), 'decks')
