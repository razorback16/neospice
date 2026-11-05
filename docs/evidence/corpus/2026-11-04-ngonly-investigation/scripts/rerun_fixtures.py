#!/usr/bin/env python3
"""Rerun an exact list of frozen (case_id, variant) fixtures with run_kicad_experiment.py's
own preflight, fixture runner and comparison, and record provenance.

Unlike `run_kicad_experiment.py --case-id`, which runs every planned variant of a
case, this runs only the listed fixtures. Everything else (manifest verification,
preflight probes, deck materialization, simulator commands, failure classes,
comparison) is the runner's code, imported unchanged.

Usage:
  rerun_fixtures.py --tools DIR --inputs DIR --corpus DIR --output NEW_DIR
                    --neospice BIN --ngspice BIN --spinit FILE --select FIXTURES_JSON
                    [--neospice-source DIR] [--ngspice-source PATH]
                    [--jobs N] [--timeout S]
"""
import argparse
import json
import subprocess
import sys
import time
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path


def uptime():
    return subprocess.run(['uptime'], capture_output=True, text=True).stdout.strip()


def main():
    p = argparse.ArgumentParser()
    for name in ('tools', 'inputs', 'corpus', 'output', 'neospice', 'ngspice', 'spinit', 'select'):
        p.add_argument('--' + name, type=Path, required=True)
    p.add_argument('--neospice-source', type=Path)
    p.add_argument('--ngspice-source', type=Path)
    p.add_argument('--jobs', type=int, default=2)
    p.add_argument('--timeout', type=float, default=120.0)
    a = p.parse_args()
    sys.path.insert(0, str(a.tools.resolve()))
    import run_kicad_experiment as runner
    from kicad_experiment import verify

    inputs, corpus, output = a.inputs.resolve(), a.corpus.resolve(), a.output.resolve()
    neo, ref = a.neospice.resolve(), a.ngspice.resolve()
    if output.exists():
        raise SystemExit('output exists')
    manifest = verify(corpus, inputs)
    rows = {c['case_id']: c for c in manifest['cases']}
    wanted = json.loads(a.select.read_text())['fixtures']
    work = []
    for item in wanted:
        row = rows[item['case_id']]
        [fixture] = [f for f in row['fixtures'] if f['variant'] == item['variant']]
        work.append((row, fixture))
    output.mkdir(parents=True)
    plan = dict(input_manifest=runner.file_record(inputs / 'manifest.json'),
                selection=runner.file_record(a.select),
                fixtures=[dict(case_id=r['case_id'], variant=f['variant'], fixture_id=f['fixture_id']) for r, f in work],
                jobs=a.jobs, timeout_seconds=a.timeout,
                source_revisions=runner.run_source_revisions(neo, a.neospice_source, a.ngspice_source),
                uptime_start=uptime(), started_utc=time.strftime('%Y-%m-%dT%H:%M:%SZ', time.gmtime()),
                complete=False,
                note='Exact-fixture rerun using run_kicad_experiment.py preflight/run_fixture/compare_outcomes')
    runner.write_json(output / 'run.json', plan)
    env = runner.runtime_environment(a.spinit)
    pre = runner.preflight(output, neo, ref, a.spinit, env, a.timeout)
    counts = Counter()
    loads = []
    t0 = time.time()

    def execute(job):
        row, fixture = job
        return runner.run_fixture(row, fixture, inputs, corpus, output, neo, ref, env, a.timeout)

    done = 0
    with ThreadPoolExecutor(max_workers=a.jobs) as pool:
        for result in pool.map(execute, work):
            counts[(result['variant'], result['status'])] += 1
            done += 1
            if done % 100 == 0:
                loads.append(dict(completed=done, elapsed_s=round(time.time() - t0, 1), uptime=uptime()))
                runner.write_json(output / 'progress.json', dict(completed=done, total=len(work), loads=loads))
    if runner.runtime_inventory(neo, ref, a.spinit) != pre['inventory']:
        raise SystemExit('runtime changed during execution')
    plan.update(complete=True, completed_fixtures=done, wall_seconds=round(time.time() - t0, 1),
                uptime_end=uptime(), periodic_load=loads,
                source_revisions_at_completion=runner.run_source_revisions(neo, a.neospice_source, a.ngspice_source),
                counts={'%s/%s' % k: v for k, v in sorted(counts.items())})
    runner.write_json(output / 'run.json', plan)
    print(json.dumps(plan['counts'], indent=1))


if __name__ == '__main__':
    main()
