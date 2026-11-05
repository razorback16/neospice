#!/usr/bin/env python3
"""Copy the compact investigation outputs into the evidence directory.

Usage: assemble.py SCRATCH EVIDENCE_DIR
"""
import gzip
import hashlib
import json
import shutil
import sys
from pathlib import Path

scratch, ev = Path(sys.argv[1]), Path(sys.argv[2])
work = scratch / 'work'
(ev / 'scripts').mkdir(parents=True, exist_ok=True)
(ev / 'data').mkdir(exist_ok=True)


def sha(p):
    h = hashlib.sha256()
    with open(p, 'rb') as f:
        for c in iter(lambda: f.read(1 << 20), b''):
            h.update(c)
    return h.hexdigest()


def gz_copy(src, dst):
    with open(src, 'rb') as a, gzip.GzipFile(dst, 'wb', mtime=0) as b:
        shutil.copyfileobj(a, b)


# Scripts (the scratch copies are the ones that ran).
for name in ('build.sh', 'classify.py', 'compare_sweeps.py', 'extract_run.py', 'hash_inputs.py', 'join.py',
             'make_subset.py', 'manifest_diff.py', 'neo_sweep.py', 'ref_values.py', 'rerun_fixtures.py',
             'rerun.sh', 'select_rerun.py', 'time_one.sh', 'assemble.py'):
    if (work / name).exists():
        shutil.copy2(work / name, ev / 'scripts' / name)

# Compact results.
gz_copy(work / 'classification.csv', ev / 'data' / 'classification.csv.gz')
gz_copy(work / 'rerun-fixtures.json', ev / 'data' / 'rerun-fixtures.json.gz')
for name in ('classification-summary.json', 'manifest-diff.json', 'reference-values-ck36-vs-1028.json',
             'sweep-b394d70-vs-15f1551.json', 'sweep-15f1551-vs-fix1.json'):
    shutil.copy2(work / name, ev / 'data' / name)
for name in ('rerun.jsonl.gz', 'persist-39bc809.jsonl.gz'):
    shutil.copy2(work / name, ev / 'data' / name)

run = json.loads((scratch / 'rerun-main' / 'run.json').read_text())
prov = {k: v for k, v in run.items() if k != 'fixtures'}
prov['fixtures_count'] = len(run['fixtures'])
prov['preflight_inventory'] = json.loads((scratch / 'rerun-main' / 'preflight.json').read_text()).get('inventory')
prov['progress_loads'] = json.loads((scratch / 'rerun-main' / 'progress.json').read_text()).get('loads')
prov['run.json_sha256'] = sha(scratch / 'rerun-main' / 'run.json')
(ev / 'data' / 'rerun-provenance.json').write_text(json.dumps(prov, indent=1) + '\n')

# Hashes of the inputs and of the large ledgers that are not copied.
hashes = json.loads((work / 'input-hashes.json').read_text())
hashes['checkpoint36_ngspice47_cli'] = dict(path='/tmp/neospice-joss-ng47-cli/install/bin/ngspice',
                                           sha256='cc5f68e0f77db433cdaddae4df27f2ce4a8e9805893a0928a6bb3e4cba94ba06',
                                           source='checkpoint 36 preflight.json inventory')
hashes['checkpoint36_neospice'] = dict(sha256='d985059dc2874cfc02589c482a6c5c1147c3a2070c3eb263633d73d6a34ab05d',
                                       source='checkpoint 36 preflight.json inventory')
hashes['run_2026_10_28_neospice_b394d70'] = dict(sha256='4c7abb841e1ec428e535aff1bfd4acf712886e7d90e0abd75c84852c057323bc',
                                                source='2026-10-28 preflight.json inventory')
for name in ('ck36.jsonl.gz', 'main1028.jsonl.gz', 'sweep-15f1551.jsonl.gz', 'sweep-fix1.jsonl.gz'):
    p = work / name
    hashes['ledger_' + name] = dict(sha256=sha(p), bytes=p.stat().st_size, note='not copied; regenerate with the scripts')
for name in ('neospice-15f1551', 'neospice-fix1'):
    p = scratch / 'bin' / name
    hashes['binary_' + name] = dict(sha256=sha(p), bytes=p.stat().st_size)
p = scratch / 'build-39bc809' / 'neospice'
hashes['binary_neospice-39bc809'] = dict(sha256=sha(p), bytes=p.stat().st_size)
(ev / 'data' / 'input-hashes.json').write_text(json.dumps(hashes, indent=1) + '\n')
print(json.dumps({k: v.get('sha256', v.get('cases_tree_sha256')) for k, v in hashes.items()}, indent=1))
