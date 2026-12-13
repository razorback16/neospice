#!/usr/bin/env python3
"""Identity gate for the instrumented ngspice 47 CLI (event-trace build).

For every deck:

1. run the unpatched reference CLI twice and require identical normalized
   output (repeatability of the oracle itself);
2. run the patched trace CLI with NGSPICE_EVT_TRACE set and require output
   identical to the first unpatched run.

Compared, after tools/deterministic_output.py normalization: raw payloads in
column order with variable names and plot headers (`Date:` and the build-date
`Command:` line dropped), exit status, stdout and stderr (resource statistics
and timing lines dropped). Every run happens in its own directory with the
deck copied to `in.cir`, so the default invocation
`-n -D ngbehavior=psa -b in.cir -r op.raw` prints the same paths in all runs.

The trace of each deck is stored gzip-compressed (`<case>.trace.jsonl.gz`),
with the `history` records also in `<case>.history.jsonl.gz`.

A deck that contains `__KICAD_MODELS_ROOT__` gets `--corpus` substituted for it, and
`__DECK_DIR__` is replaced by the deck file's directory.

Decks come from positional paths, from `--deck-list` (JSON lines with `id`,
`deck` and optional `args`), or from a frozen KiCad manifest (`--manifest`,
`--corpus`, `--scope`, `--sample`), materialized exactly as the frozen
generator wrote them.

A deck-list entry may carry `args` (full CLI arguments; the default includes
`-n`, which skips startup files) and `spiceinit` (text written to `.spiceinit`
in the run directory, with HOME set there; the args then omit `-n`).
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import gzip
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from deterministic_output import normalize_log, normalize_ngspice_raw  # noqa: E402

DEFAULT_ARGS = ['-n', '-D', 'ngbehavior=psa', '-b', 'in.cir', '-r', 'op.raw']
CORPUS_TOKEN = '__KICAD_MODELS_ROOT__'
ASSET_TOKEN = '__FROZEN_ASSETS_ROOT__'
DECK_DIR_TOKEN = '__DECK_DIR__'
TRACE_ENV = 'NGSPICE_EVT_TRACE'


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def safe_id(text):
    return re.sub(r'[^A-Za-z0-9_.-]+', '_', text)


def run_once(cli, deck_text, args, run_dir, timeout, trace_path=None, spiceinit=None):
    """Run one CLI on one deck in a fresh directory; return normalized output."""
    if run_dir.exists():
        shutil.rmtree(run_dir)
    run_dir.mkdir(parents=True)
    (run_dir / 'in.cir').write_bytes(deck_text)
    env = {k: v for k, v in os.environ.items() if k != TRACE_ENV}
    if spiceinit is not None:
        # A per-deck .spiceinit is read from the working directory; HOME points
        # there too so that no user-level .spiceinit is picked up instead.
        (run_dir / '.spiceinit').write_bytes(spiceinit)
        env['HOME'] = str(run_dir)
    if trace_path is not None:
        env[TRACE_ENV] = str(trace_path)
    try:
        proc = subprocess.run([str(cli)] + args, cwd=run_dir, env=env,
                              stdin=subprocess.DEVNULL, capture_output=True,
                              timeout=timeout)
        status, stdout, stderr = proc.returncode, proc.stdout, proc.stderr
    except subprocess.TimeoutExpired as exc:
        status, stdout, stderr = 'timeout', exc.stdout or b'', exc.stderr or b''
    raw_path = run_dir / 'op.raw'
    raw_error = None
    if raw_path.exists():
        try:
            raw = normalize_ngspice_raw(raw_path)
        except ValueError as exc:
            # A truncated raw file still has to be identical byte for byte.
            raw, raw_error = raw_path.read_bytes(), str(exc)
    else:
        raw = None
    return dict(
        status=status,
        stdout=normalize_log(stdout.decode('utf-8', 'replace'), 'ngspice'),
        stderr=normalize_log(stderr.decode('utf-8', 'replace'), 'ngspice'),
        raw=raw, raw_error=raw_error)


def write_gzip(path, data):
    """Reproducible gzip: no file name and no time stamp in the header."""
    with open(path, 'wb') as fh, gzip.GzipFile(filename='', mode='wb', fileobj=fh,
                                               mtime=0) as gz:
        gz.write(data)


def differences(a, b):
    diff = []
    for key in ('status', 'stdout', 'stderr', 'raw', 'raw_error'):
        if a[key] != b[key]:
            diff.append(key)
    return diff


def first_diff_line(a, b):
    la, lb = a.splitlines(), b.splitlines()
    for i, (x, y) in enumerate(zip(la, lb)):
        if x != y:
            return dict(line=i + 1, first=x, second=y)
    return dict(line=min(len(la), len(lb)) + 1, first_len=len(la), second_len=len(lb))


def check_case(case, opts):
    case_dir = opts.work / safe_id(case['id'])
    deck_text = Path(case['deck']).read_bytes() if 'text' not in case else case['text']
    args = case.get('args') or DEFAULT_ARGS
    spiceinit = case['spiceinit'].encode() if case.get('spiceinit') is not None else None
    run1 = run_once(opts.reference_cli, deck_text, args, case_dir / 'ref1', opts.timeout,
                    spiceinit=spiceinit)
    run2 = run_once(opts.reference_cli, deck_text, args, case_dir / 'ref2', opts.timeout,
                    spiceinit=spiceinit)
    trace_file = (case_dir / 'trace.jsonl').resolve()
    case_dir.mkdir(parents=True, exist_ok=True)
    if trace_file.exists():
        trace_file.unlink()
    run3 = run_once(opts.trace_cli, deck_text, args, case_dir / 'trace', opts.timeout,
                    trace_path=trace_file, spiceinit=spiceinit)
    repeat = differences(run1, run2)
    identity = differences(run1, run3)
    result = dict(id=case['id'], deck=str(case['deck']), args=args,
                  deck_sha256=sha256(deck_text), status=run1['status'],
                  raw_sha256=sha256(run1['raw']) if run1['raw'] is not None else None,
                  repeat_diff=repeat, identity_diff=identity)
    for name, other, keys in (('repeat_detail', run2, repeat), ('identity_detail', run3, identity)):
        detail = {}
        for key in keys:
            if key in ('stdout', 'stderr'):
                detail[key] = first_diff_line(run1[key], other[key])
            else:
                detail[key] = [repr(run1[key])[:200], repr(other[key])[:200]]
        if detail:
            result[name] = detail
    if trace_file.exists():
        data = trace_file.read_bytes()
        lines = data.splitlines(keepends=True)
        history = b''.join(line for line in lines if line.startswith(b'{"r":"history"'))
        counts = {}
        for line in lines:
            kind = line[6:line.index(b'"', 6)].decode()
            counts[kind] = counts.get(kind, 0) + 1
        opts.traces.mkdir(parents=True, exist_ok=True)
        stem = opts.traces / safe_id(case['id'])
        write_gzip(Path(f'{stem}.trace.jsonl.gz'), data)
        write_gzip(Path(f'{stem}.history.jsonl.gz'), history)
        result.update(trace_sha256=sha256(data), trace_records=len(lines),
                      trace_counts=dict(sorted(counts.items())))
        trace_file.unlink()
    else:
        result.update(trace_sha256=None, trace_records=0, trace_counts={})
    if opts.text_goldens:
        opts.text_goldens.mkdir(parents=True, exist_ok=True)
        stem = opts.text_goldens / safe_id(case['id'])
        Path(f'{stem}.stdout').write_text(run1['stdout'])
        Path(f'{stem}.stderr').write_text(run1['stderr'])
        if run1['raw'] is not None:
            Path(f'{stem}.raw').write_bytes(run1['raw'])
        Path(f'{stem}.invocation.json').write_text(json.dumps(
            dict(args=args, exit_status=run1['status'], spiceinit=case.get('spiceinit'),
                 deck_sha256=sha256(deck_text)), indent=1) + '\n')
    result['pass'] = not repeat and not identity
    if result['pass'] and not opts.keep_runs:
        for sub in ('ref1', 'ref2', 'trace'):
            shutil.rmtree(case_dir / sub, ignore_errors=True)
    return result


def kicad_cases(manifest_path, corpus, scope_path, sample, variant):
    """Primary (or chosen variant) fixtures of the scope's excluded cases."""
    manifest_path = manifest_path.resolve()
    manifest = json.loads(manifest_path.read_text())
    excluded = set()
    for group in json.loads(scope_path.read_text())['exclusions']:
        excluded.update(group['case_ids'])
    rows = sorted((c for c in manifest['cases'] if c['case_id'] in excluded),
                  key=lambda c: c['case_id'])
    if sample and sample < len(rows):
        # Deterministic spread: every k-th case in case-ID order.
        step = len(rows) / sample
        rows = [rows[int(i * step)] for i in range(sample)]
    assets_root = manifest_path.parent / 'assets'
    cases = []
    for row in rows:
        for fx in row['fixtures']:
            if fx['variant'] != variant:
                continue
            asset = manifest_path.parent / fx['assets']['netlist']['path']
            raw = asset.read_bytes()
            if sha256(raw) != fx['assets']['netlist']['sha256']:
                raise SystemExit(f'asset hash mismatch: {asset}')
            text = raw.decode().replace(CORPUS_TOKEN, str(corpus.resolve()))
            text = text.replace(ASSET_TOKEN, str(assets_root))
            cases.append(dict(id=f"{row['case_id']}.{variant}", deck=str(asset),
                              text=text.encode(), fixture_id=fx['fixture_id'],
                              file=row['identity']['file'], name=row['declared_name']))
    return cases


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('decks', nargs='*', type=Path)
    parser.add_argument('--deck-list', type=Path, help='JSON lines: id, deck, optional args')
    parser.add_argument('--reference-cli', type=Path, required=True,
                        help='unpatched ngspice 47 CLI ($NGSPICE47_ROOT/cli/bin/ngspice)')
    parser.add_argument('--trace-cli', type=Path, required=True,
                        help='patched CLI (third_party/ngspice47-trace/cli/bin/ngspice)')
    parser.add_argument('--work', type=Path, required=True, help='scratch directory')
    parser.add_argument('--traces', type=Path, help='trace output directory (default WORK/traces)')
    parser.add_argument('--summary', type=Path, help='summary JSON (default WORK/summary.json)')
    parser.add_argument('--manifest', type=Path, help='frozen KiCad manifest.json')
    parser.add_argument('--corpus', type=Path, help='pinned KiCad Models directory')
    parser.add_argument('--scope', type=Path, help='digital scope overlay (exclusion list)')
    parser.add_argument('--sample', type=int, default=0, help='0 = every excluded case')
    parser.add_argument('--variant', default='primary', choices=('primary', 'isolated_driven'))
    parser.add_argument('--text-goldens', type=Path,
                        help='also store the unpatched run\'s normalized raw, stdout, stderr, '
                             'exit status and invocation per case')
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--timeout', type=float, default=300.0)
    parser.add_argument('--keep-runs', action='store_true')
    opts = parser.parse_args()
    opts.work = opts.work.resolve()
    opts.reference_cli = opts.reference_cli.resolve()
    opts.trace_cli = opts.trace_cli.resolve()
    opts.traces = (opts.traces or opts.work / 'traces').resolve()
    opts.summary = opts.summary or opts.work / 'summary.json'

    cases = [dict(id=p.stem, deck=str(p.resolve())) for p in opts.decks]
    if opts.deck_list:
        for line in opts.deck_list.read_text().splitlines():
            if line.strip():
                cases.append(json.loads(line))
    for case in cases:
        # Decks that carry the corpus token get the pinned corpus path (--corpus);
        # `__DECK_DIR__` is the directory of the deck file.
        if 'text' not in case:
            raw = Path(case['deck']).read_bytes()
            if opts.corpus:
                raw = raw.replace(CORPUS_TOKEN.encode(), str(opts.corpus.resolve()).encode())
            raw = raw.replace(DECK_DIR_TOKEN.encode(), str(Path(case['deck']).resolve().parent).encode())
            if raw != Path(case['deck']).read_bytes():
                case['text'] = raw
    if opts.manifest:
        if not (opts.corpus and opts.scope):
            parser.error('--manifest needs --corpus and --scope')
        cases += kicad_cases(opts.manifest, opts.corpus, opts.scope, opts.sample, opts.variant)
    if not cases:
        parser.error('no decks')
    ids = [c['id'] for c in cases]
    if len(set(map(safe_id, ids))) != len(ids):
        parser.error('duplicate deck ids')

    opts.work.mkdir(parents=True, exist_ok=True)
    with ThreadPoolExecutor(max_workers=opts.jobs) as pool:
        results = list(pool.map(lambda c: check_case(c, opts), cases))
    for case, result in zip(cases, results):
        for key in ('fixture_id', 'file', 'name'):
            if key in case:
                result[key] = case[key]
    summary = dict(reference_cli=str(opts.reference_cli), trace_cli=str(opts.trace_cli),
                   cases=len(results), passed=sum(r['pass'] for r in results),
                   repeat_failures=[r['id'] for r in results if r['repeat_diff']],
                   identity_failures=[r['id'] for r in results if r['identity_diff']],
                   results=results)
    opts.summary.write_text(json.dumps(summary, indent=1) + '\n')
    for r in results:
        mark = 'PASS' if r['pass'] else 'FAIL'
        extra = '' if r['pass'] else f" repeat={r['repeat_diff']} identity={r['identity_diff']}"
        print(f"{mark} {r['id']} status={r['status']} records={r['trace_records']}{extra}")
    print(f"{summary['passed']}/{summary['cases']} passed; "
          f"{len(summary['repeat_failures'])} not repeatable, "
          f"{len(summary['identity_failures'])} trace build differs")
    return 0 if summary['passed'] == summary['cases'] else 1


if __name__ == '__main__':
    sys.exit(main())
