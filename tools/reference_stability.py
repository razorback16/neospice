#!/usr/bin/env python3
"""Reference stability check for a finished corpus run.

For every fixture where ngspice 47 produced an operating point, rerun ngspice 47
(the same binary, startup file and options as the corpus run) on two perturbed
copies of the deck and compare each result with the corpus reference result.

The perturbations change only the top-level deck, never simulator options:
  resistors  every top-level R card with a plain numeric value is scaled by 1+1e-6
  sources    every top-level independent V/I source with a plain numeric DC value
             is scaled by 1+1e-6
A well-conditioned operating point moves by about 1e-6 relative under these
changes, far inside the corpus tolerance. A fixture is UNSTABLE when any
perturbed reference result disagrees with the unperturbed one under the corpus
comparison rule (compare_values, applied in both directions over the signals the
corpus compared), or when ngspice 47 fails on a perturbed deck. The rule is fixed
here and is applied to every fixture in the same way, whatever neospice returned.

A control guards the UNSTABLE result: the unperturbed deck, run in the same place
and way, must reproduce the corpus reference. When it does not, the state is
CONTROL_FAILED, which says nothing about the fixture, and the tool exits with 1.
"""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import re
import subprocess
import sys

from compare_kicad_models import compare_values, is_internal_var, parse_raw_file
from run_kicad_experiment import bounded_results, runtime_environment, write_json

FACTOR = 1 + 1e-6
SCALE = {'t': 1e12, 'g': 1e9, 'meg': 1e6, 'k': 1e3, 'mil': 25.4e-6, 'm': 1e-3,
         'u': 1e-6, 'n': 1e-9, 'p': 1e-12, 'f': 1e-15, 'a': 1e-18}
NUMBER = re.compile(r'^([+-]?(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?)(meg|mil|[tgkmunpfa])?([a-z]*)$', re.IGNORECASE)


def spice_number(token):
    """Value of a plain SPICE number token (scale suffix and trailing unit letters), else None."""
    m = NUMBER.match(token)
    if not m:
        return None
    unit = m[3].lower()
    if unit and not re.fullmatch(r'(ohms?|v|a|s|hz)?', unit):
        return None
    return float(m[1]) * SCALE.get((m[2] or '').lower(), 1.0)


def scale_token(tokens, index):
    value = spice_number(tokens[index]) if index < len(tokens) else None
    if value is None or value == 0:
        return False
    tokens[index] = repr(value * FACTOR)
    return True


def perturb(text, kind):
    """Return (perturbed deck text, number of cards changed)."""
    out, depth, changed = [], 0, 0
    for line in text.splitlines():
        stripped = line.strip()
        lower = stripped.lower()
        if lower.startswith('.subckt'):
            depth += 1
        elif lower.startswith('.ends'):
            depth = max(0, depth - 1)
        elif depth == 0 and stripped and stripped[0].lower() in ('r', 'v', 'i'):
            tokens = stripped.split()
            letter = tokens[0][0].lower()
            done = False
            if kind == 'resistors' and letter == 'r' and len(tokens) >= 4:
                done = scale_token(tokens, 3)
            elif kind == 'sources' and letter in 'vi' and len(tokens) >= 4:
                index = 4 if tokens[3].lower() == 'dc' else 3
                done = scale_token(tokens, index)
            if done:
                line = ' '.join(tokens)
                changed += 1
        out.append(line)
    return '\n'.join(out) + '\n', changed


def compared(values, required):
    return {k: v for k, v in values.items() if k in required or not is_internal_var(k)}


def agrees(values, base):
    """The corpus comparison in both directions, and the details of the first."""
    forward, details = compare_values(values, base)
    backward, _ = compare_values(base, values)
    return forward and backward, details


def simulate(work, name, deck_text, ngspice, env, timeout):
    """Run ngspice 47 on the deck text; return (operating point or None, return code)."""
    deck = work / f'{name}.cir'
    raw = work / f'{name}.raw'
    deck.write_text(deck_text)
    raw.unlink(missing_ok=True)
    try:
        proc = subprocess.run([str(ngspice), '-n', '-D', 'ngbehavior=psa', '-b', str(deck), '-r', str(raw)],
                              cwd=work, env=env, capture_output=True, timeout=timeout)
    except subprocess.TimeoutExpired:
        return None, 'timeout'
    return (parse_raw_file(raw, require_operating_point=True) if raw.exists() else None), proc.returncode


def check_fixture(comparison_path, output, ngspice, env, timeout):
    case_dir = comparison_path.parent
    record = json.loads(comparison_path.read_text())
    reference = record['reference']
    row = dict(case_id=record['case_id'], variant=record['variant'], corpus_status=record['status'],
               identity=record.get('identity'), perturbations={})
    if not reference['ok']:
        row['state'] = 'NO_REFERENCE'
        return row
    required = set(record.get('required_signals') or [])
    base = compared(reference['values'], required)
    text = (case_dir / 'fixture.cir').read_text()
    work = output / 'cases' / record['case_id'] / record['variant']
    work.mkdir(parents=True, exist_ok=True)
    unstable = False
    for kind in ('resistors', 'sources'):
        deck_text, changed = perturb(text, kind)
        entry = dict(cards_changed=changed)
        row['perturbations'][kind] = entry
        if not changed:
            entry['state'] = 'NOT_APPLICABLE'
            continue
        values, entry['returncode'] = simulate(work, kind, deck_text, ngspice, env, timeout)
        if not values:
            entry['state'] = 'REFERENCE_FAILED'
            unstable = True
            continue
        same, details = agrees(compared(values, required), base)
        entry['state'] = 'STABLE' if same else 'MOVED'
        if entry['state'] == 'MOVED':
            unstable = True
            entry['worst'] = [d for d in details if not d['ok']][:5]
    if unstable:
        values, returncode = simulate(work, 'control', text, ngspice, env, timeout)
        reproduced = bool(values) and agrees(compared(values, required), base)[0]
        row['control'] = dict(returncode=returncode, reproduced=reproduced)
        if not reproduced:
            row['state'] = 'CONTROL_FAILED'
            return row
    probed = any(p['state'] != 'NOT_APPLICABLE' for p in row['perturbations'].values())
    row['state'] = 'UNSTABLE' if unstable else 'STABLE' if probed else 'NOT_PROBED'
    return row


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('run', type=Path, help='finished corpus run directory (contains cases/)')
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--ngspice', type=Path, required=True)
    parser.add_argument('--spinit', type=Path, required=True)
    parser.add_argument('--jobs', type=int, default=8)
    parser.add_argument('--timeout', type=float, default=120)
    args = parser.parse_args()
    # ngspice runs in each fixture's own directory.
    args.output, args.ngspice = args.output.resolve(), args.ngspice.resolve()
    env = runtime_environment(args.spinit.resolve())
    args.output.mkdir(parents=True, exist_ok=False)
    paths = sorted(args.run.resolve().glob('cases/*/*/comparison.json'))
    counts = Counter()
    with (args.output / 'fixtures.jsonl').open('x') as stream, ThreadPoolExecutor(args.jobs) as pool:
        execute = lambda p: check_fixture(p, args.output, args.ngspice, env, args.timeout)
        for n, row in enumerate(bounded_results(pool, execute, paths, 4 * args.jobs), 1):
            stream.write(json.dumps(row, default=str) + '\n')
            counts[(row['variant'], row['state'], row['corpus_status'])] += 1
            if n % 2000 == 0:
                print(f'{n}/{len(paths)}', file=sys.stderr, flush=True)
    summary = dict(run=str(args.run.resolve()), factor=FACTOR, fixtures=len(paths),
                   counts=[dict(variant=v, state=s, corpus_status=c, n=k) for (v, s, c), k in sorted(counts.items())])
    write_json(args.output / 'summary.json', summary)
    for item in summary['counts']:
        print(item['variant'], item['state'], item['corpus_status'], item['n'])
    failed = sum(item['n'] for item in summary['counts'] if item['state'] == 'CONTROL_FAILED')
    if failed:
        sys.exit(f'{failed} fixtures: the unperturbed deck did not reproduce the corpus reference')


if __name__ == '__main__':
    main()
