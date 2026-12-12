#!/usr/bin/env python3
"""Text goldens of the digital reference set (ngspice 47 text oracles).

Second invocation per case, without `-n`, so that the per-case `.spiceinit`
is read:

    HOME=<run dir> ngspice -p -D ngbehavior=psa      (commands on stdin)

    .spiceinit:  set ngbehavior=psa / set ps_ports_and_pins=2 / set auto_bridge=3
    stdin:       source in.cir / listing expand / run op.raw / quit

Why this form. `-b` with the same `.spiceinit` also prints `TRANS_OUT` and the
auto-bridge deck, but it cannot print `listing expand` (no command follows the
batch run) and its stdout is block-buffered, so a segfault after a port-count
error (exit -11) loses the already printed `TRANS_OUT` text. Pipe mode (`-p`)
is line-buffered, runs the same `source` path (inpcom.c / subckt.c), and
`run op.raw` writes the same raw plot as `-r op.raw`; the OP columns of every
case are compared with the comparison run (`op_matches_reference`).

Goldens per case and variant (a stage that was not reached has no golden):
  trans_out.txt   the `TRANS_OUT` lines (replaced subcircuits only)
  autobridge.txt  the auto-bridge sub-deck lines printed while sourcing
  expand.txt      the `listing expand` output
They are stored once per distinct text (`blobs/<sha256>.txt.gz`; many cases
include the same library) and `index.jsonl` maps each case to its blobs.
`materialize` writes the per-case text files.
"""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import gzip
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import digital_reference_set as drs  # noqa: E402
import run_kicad_experiment as rke  # noqa: E402
from compare_kicad_models import parse_raw_plots  # noqa: E402

SPICEINIT = 'set ngbehavior=psa\nset ps_ports_and_pins=2\nset auto_bridge=3\n'
COMMANDS = 'source in.cir\nlisting expand\nrun op.raw\nquit\n'
CLI_ARGS = ['-p', '-D', 'ngbehavior=psa']
PROMPT = re.compile(r'ngspice \d+ -> ')
AUTOBRIDGE = re.compile(r'^99999\d{4}: ')
LADDER = ['launch', 'read', 'translate', 'expand', 'bind', 'bridge', 'op']
KINDS = ('trans_out', 'autobridge', 'expand')


def split_segments(stdout):
    """Text before the first prompt, then the output of each command."""
    parts = PROMPT.split(stdout)
    return parts[0], parts[1:]


def circuit_printed(stdout):
    """True when the `Circuit: <title>` line of a finished read was printed."""
    _, segments = split_segments(stdout)
    return bool(segments) and any(l.startswith('Circuit:') for l in segments[0].split('\n'))


def extract(stdout):
    """(trans_out, autobridge, expand) text; `expand` is None if nothing listed."""
    _, segments = split_segments(stdout)
    source = segments[0] if segments else ''
    lines = source.split('\n')
    trans = ''.join(l + '\n' for l in lines if l.startswith('TRANS_OUT'))
    bridge = ''.join(l + '\n' for l in lines if AUTOBRIDGE.match(l))
    listing = segments[1] if len(segments) > 1 else ''
    listing = listing.replace('\r', '')
    if listing.strip() == '' or 'no circuit loaded' in listing:
        listing = None
    return trans, bridge, listing


def scrub(text, corpus, assets, run_dir):
    return (text.replace(str(corpus), '<corpus>').replace(str(assets), '<assets>')
            .replace(str(run_dir), '<run>'))


def run_goldens(case, cli, work, corpus, assets, timeout):
    directory = work / drs.safe_id(drs.case_key(case))
    if directory.exists():
        shutil.rmtree(directory)
    directory.mkdir(parents=True)
    (directory / 'in.cir').write_bytes(case['text'])
    (directory / '.spiceinit').write_text(SPICEINIT)
    env = {k: v for k, v in os.environ.items() if k != drs.TRACE_ENV}
    env['HOME'] = str(directory)
    timed_out = False
    try:
        proc = subprocess.run([str(cli)] + CLI_ARGS, cwd=directory, env=env,
                              input=COMMANDS.encode(), capture_output=True, timeout=timeout)
        status, out, err = proc.returncode, proc.stdout, proc.stderr
    except subprocess.TimeoutExpired as exc:
        status, out, err, timed_out = None, exc.stdout or b'', exc.stderr or b'', True
    stdout = scrub(out.decode('utf-8', 'replace'), corpus, assets, directory)
    stderr = scrub(err.decode('utf-8', 'replace'), corpus, assets, directory)
    trans, bridge, listing = extract(stdout)
    circuit = circuit_printed(stdout)
    plots = parse_raw_plots(directory / 'op.raw') if (directory / 'op.raw').exists() else None
    op = plots['operating_point'] if plots else None
    columns = ([(c['name'], drs.hexfloat(c['value'])) for c in op['columns']]
               if op and plots['plot_complete'] else None)
    stage = rke.infer_last_stage(False, timed_out, bool(plots and plots['plot_complete']),
                                 stdout + '\n' + stderr)
    shutil.rmtree(directory)
    return dict(texts=dict(trans_out=trans, autobridge=bridge, expand=listing),
                exit_status=status, timed_out=timed_out, stage_from_text=stage,
                columns=columns, circuit=circuit, port_count=drs.port_count_failure(stdout, stderr))


def reference_columns(rec):
    cols = rec.get('op_columns')
    return [(c['name'], c['value']) for c in cols] if cols and rec['completed_op'] else None


def stage_from_goldens(texts, completed, harness_stage, circuit):
    """Last stage reached, from what the run printed.

    `Circuit:` is printed when reading and PSpice translation (inp_readall)
    have finished. Without it the run stopped while reading (`read`) or, if
    `TRANS_OUT` text exists, while translating (`translate`). With it but
    without a `listing expand` output the run stopped in expansion
    (`expand`, e.g. the port-count errors). With the listing, expansion
    finished and the harness's message-based stage (`bind`, `op`) stands, but
    never earlier than `bind`. A complete OP plot is `op`.
    """
    if completed:
        return 'op'
    if texts['expand'] is not None:
        later = harness_stage if LADDER.index(harness_stage) > LADDER.index('expand') else 'bind'
        return later
    if circuit:
        return 'expand'
    return 'translate' if texts['trans_out'] else 'read'


def write_blob(out, text):
    sha = drs.sha256(text.encode())
    path = out / 'blobs' / (sha + '.txt.gz')
    if not path.exists():
        path.parent.mkdir(parents=True, exist_ok=True)
        with open(path, 'wb') as fh, gzip.GzipFile(filename='', mode='wb', fileobj=fh,
                                                   mtime=0, compresslevel=9) as gz:
            gz.write(text.encode())
    return sha


def read_blob(out, sha):
    with gzip.open(out / 'blobs' / (sha + '.txt.gz'), 'rb') as fh:
        return fh.read().decode()


def index_entry(case, ref, res, out):
    """Index record. A golden exists exactly for the stages the run printed,
    so a case that stops earlier has no later-stage golden."""
    texts = res['texts']
    stage = stage_from_goldens(texts, ref['completed_op'], ref['last_stage'], res['circuit'])
    entry = dict(case_id=case['case_id'], variant=case['variant'],
                 deck_sha256=case['deck_sha256'],
                 last_stage=stage, harness_last_stage=ref['last_stage'],
                 stage_from_text=res['stage_from_text'],
                 exit_status=res['exit_status'], timed_out=res['timed_out'],
                 op_matches_reference=(res['columns'] == reference_columns(ref)),
                 port_count_matches_reference=(
                     (res['port_count'] or {}).get('message') == (ref['port_count'] or {}).get('message')))
    for kind in KINDS:
        entry[kind] = write_blob(out, texts[kind]) if texts[kind] else None
    return entry


def materialize(out, key, dest):
    """Write trans_out.txt, autobridge.txt and expand.txt of one case."""
    for line in open(out / 'index.jsonl'):
        entry = json.loads(line)
        if f"{entry['case_id']}.{entry['variant']}" == key:
            dest.mkdir(parents=True, exist_ok=True)
            for kind in KINDS:
                if entry[kind]:
                    (dest / (kind + '.txt')).write_text(read_blob(out, entry[kind]))
            return entry
    raise SystemExit(f'no case {key}')


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest='cmd', required=True)
    run = sub.add_parser('run')
    run.add_argument('--manifest', type=Path, required=True)
    run.add_argument('--corpus', type=Path, required=True)
    run.add_argument('--scope', type=Path, required=True)
    run.add_argument('--reference', type=Path, required=True, help='reference.jsonl')
    run.add_argument('--cli', type=Path, required=True)
    run.add_argument('--out', type=Path, required=True)
    run.add_argument('--work', type=Path, required=True)
    run.add_argument('--jobs', type=int, default=12)
    run.add_argument('--timeout', type=float, default=60.0)
    mat = sub.add_parser('materialize')
    mat.add_argument('--out', type=Path, required=True)
    mat.add_argument('--case', required=True, help='<case_id>.<variant>')
    mat.add_argument('--dest', type=Path, required=True)
    args = parser.parse_args()
    if args.cmd == 'materialize':
        print(json.dumps(materialize(args.out, args.case, args.dest), indent=1))
        return
    if args.jobs > 12:
        parser.error('at most 12 jobs')
    refs = {}
    for line in open(args.reference):
        rec = json.loads(line)
        refs[f"{rec['case_id']}.{rec['variant']}"] = rec
    cases, _ = drs.build_cases(args.manifest, args.corpus, args.scope, verify_inputs=False)
    cases = [c for c in cases if drs.case_key(c) in refs]
    corpus = args.corpus.resolve()
    assets = args.manifest.resolve().parent / 'assets'
    work, cli = args.work.resolve(), args.cli.resolve()
    work.mkdir(parents=True, exist_ok=True)
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        results = list(pool.map(lambda c: run_goldens(c, cli, work, corpus, assets,
                                                      args.timeout), cases))
    args.out.mkdir(parents=True, exist_ok=True)
    entries = [index_entry(c, refs[drs.case_key(c)], r, args.out)
               for c, r in zip(cases, results)]
    with open(args.out / 'index.jsonl', 'w') as fh:
        for entry in entries:
            fh.write(json.dumps(entry, sort_keys=True) + '\n')
    summary = dict(
        cases=len(entries), invocation=dict(args=CLI_ARGS, spiceinit=SPICEINIT, stdin=COMMANDS),
        op_matches_reference=Counter(e['op_matches_reference'] for e in entries),
        port_count_matches_reference=Counter(e['port_count_matches_reference'] for e in entries),
        harness_vs_golden_stage=Counter(
            f"{e['harness_last_stage']}|{e['last_stage']}" for e in entries),
        with_trans_out=sum(bool(e['trans_out']) for e in entries),
        with_autobridge=sum(bool(e['autobridge']) for e in entries),
        with_expand=sum(bool(e['expand']) for e in entries),
        distinct_blobs=len(list((args.out / 'blobs').glob('*.gz'))))
    summary = json.loads(json.dumps(summary, default=dict))
    (args.out / 'summary.json').write_text(json.dumps(summary, indent=1, sort_keys=True) + '\n')
    print(json.dumps(summary, indent=1, sort_keys=True))


if __name__ == '__main__':
    main()
