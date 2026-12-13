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

It may also carry three fields for the analysis fixtures of the mixed-signal
work. A deck that already has a `.control` block is refused when it uses
`warm` or `eprint`; fixtures use cards only.

  data_files  paths relative to the deck's directory; every run copies each to
              the same relative path in its run directory beside `in.cir`.
  warm        true: a second variant of the deck runs with this block inserted
              before `.end`:

                  .control / tran 1n 2n / run / <write each plot after
                  const and tran1 to warm.raw, in run order> / .endc

              so that a transient runs first in the same process, then the
              deck's own analyses; warm.raw holds every plot they produce
              (not the warm-up tran plot). The arguments are the case's without
              `-r <file>`. It is stored as `<id>.warm.trace.jsonl.gz`,
              `<id>.warm.history.jsonl.gz` and `<id>.warm.raw`.
  eprint      list of node names: a third variant runs with
              `.control / run / eprint <nodes> / .endc` before `.end`, without
              `-r`; its normalized output is stored as `<id>.eprint.stdout`,
              `<id>.eprint.stderr` and `<id>.eprint.invocation.json`.

A case with both `warm` and `eprint` runs a fourth variant, the warm eprint:

                  .control / tran 1n 2n / run / eprint <nodes> / .endc

without `-r`, stored as `<id>.warm.eprint.stdout`, `<id>.warm.eprint.stderr`
and `<id>.warm.eprint.invocation.json`. It is the eprint text of the
defect-free run (phase 6 plan D3): the cold run's `.dc` and the analyses after
it call only the first hybrid at most points (evt/evtcall_hybrids.c:79-83),
and every skipped EVTload is missing from the printed `Operating point load
calls` (evt/evtload.c:315-316); after the warm-up transient every hybrid is
called. `run` starts a new job, so eprint prints the deck's last analysis, not
the warm-up transient (evtsetup.c, cktdojob.c:188-205).

Every variant gets the same checks as the main run (two unpatched runs
identical, the trace CLI's output identical to the unpatched run).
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


def run_once(cli, deck_text, args, run_dir, timeout, trace_path=None, spiceinit=None,
             data_files=(), raw_name='op.raw'):
    """Run one CLI on one deck in a fresh directory; return normalized output.

    `data_files` is a sequence of (source path, relative path); each is copied
    to the relative path under the run directory. The raw file read back is
    `raw_name` (None: the run writes none).
    """
    if run_dir.exists():
        shutil.rmtree(run_dir)
    run_dir.mkdir(parents=True)
    (run_dir / 'in.cir').write_bytes(deck_text)
    for source, relative in data_files:
        target = run_dir / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, target)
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
    raw_path = run_dir / raw_name if raw_name else None
    raw_error = None
    if raw_path is not None and raw_path.exists():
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


CONTROL_RE = re.compile(rb'^[ \t]*\.control\b', re.IGNORECASE | re.MULTILINE)
END_RE = re.compile(rb'^[ \t]*\.end[ \t]*\r?$', re.IGNORECASE | re.MULTILINE)
# `run` executes the deck's own analysis cards after the leading `tran`. `write`
# (postcoms.c com_write) writes one plot, so the block walks the plots of the
# run (`$plots`: const, tran1, then the deck's plots in run order) and appends
# every one after the first two to warm.raw (`appendwrite`, com_write). The
# counter lives in the const plot so that the plots written stay untouched;
# `if` takes vector expressions, not string compares.
WARM_BLOCK = (b'.control\ntran 1n 2n\nrun\nsetplot const\nlet warmk = 0\nset appendwrite\n'
              b'foreach warmp $plots\n setplot const\n let warmk = warmk + 1\n if warmk > 2\n'
              b'  setplot $warmp\n  write warm.raw all\n end\nend\n.endc\n')


def strip_raw_args(args):
    """The CLI arguments without `-r <file>` (the variant writes no raw file itself)."""
    out, skip = [], False
    for arg in args:
        if skip:
            skip = False
        elif arg == '-r':
            skip = True
        else:
            out.append(arg)
    return out


def insert_control_block(deck_text, block):
    """Insert `block` before the last `.end` line of the deck (append when none).

    A deck with its own `.control` block is refused: fixtures use cards only.
    """
    if CONTROL_RE.search(deck_text):
        raise ValueError('deck already has a .control block; warm and eprint need cards only')
    ends = list(END_RE.finditer(deck_text))
    if not ends:
        return deck_text + (b'' if deck_text.endswith(b'\n') else b'\n') + block
    at = ends[-1].start()
    return deck_text[:at] + block + deck_text[at:]


def warm_deck(deck_text):
    return insert_control_block(deck_text, WARM_BLOCK)


def _eprint_line(nodes):
    if not nodes or not all(isinstance(n, str) and n.split() == [n] for n in nodes):
        raise ValueError('eprint takes a list of node names')
    return b'eprint ' + ' '.join(nodes).encode() + b'\n'


def eprint_deck(deck_text, nodes):
    return insert_control_block(deck_text, b'.control\nrun\n' + _eprint_line(nodes) + b'.endc\n')


def warm_eprint_deck(deck_text, nodes):
    """The eprint deck of the warm run: the warm-up transient first (D3)."""
    return insert_control_block(deck_text, b'.control\ntran 1n 2n\nrun\n' + _eprint_line(nodes) +
                                b'.endc\n')


def case_variants(case, deck_text, args):
    """The runs of one case: the main run, then `warm` and `eprint` when requested."""
    variants = [dict(name='cold', prefix='', stem='', deck=deck_text, args=args,
                     raw_name='op.raw', trace=True)]
    if case.get('warm'):
        variants.append(dict(name='warm', prefix='warm_', stem='.warm', deck=warm_deck(deck_text),
                             args=strip_raw_args(args), raw_name='warm.raw', trace=True))
    if case.get('eprint'):
        variants.append(dict(name='eprint', prefix='eprint_', stem='.eprint',
                             deck=eprint_deck(deck_text, case['eprint']),
                             args=strip_raw_args(args), raw_name=None, trace=False))
    if case.get('warm') and case.get('eprint'):
        variants.append(dict(name='warm_eprint', prefix='warm_eprint_', stem='.warm.eprint',
                             deck=warm_eprint_deck(deck_text, case['eprint']),
                             args=strip_raw_args(args), raw_name=None, trace=False))
    return variants


def data_file_pairs(case):
    """(source, relative) pairs of the case's `data_files` (relative to the deck)."""
    base = Path(case['deck']).resolve().parent
    pairs = []
    for relative in case.get('data_files') or ():
        rel = Path(relative)
        if rel.is_absolute() or '..' in rel.parts:
            raise ValueError(f'data file path must be relative to the deck: {relative}')
        source = base / rel
        if not source.is_file():
            raise ValueError(f'data file not found: {source}')
        pairs.append((source, str(rel)))
    return pairs


def store_trace(trace_file, stem, opts):
    """Store the gzip trace and history of one run; return its summary fields."""
    data = trace_file.read_bytes()
    lines = data.splitlines(keepends=True)
    history = b''.join(line for line in lines if line.startswith(b'{"r":"history"'))
    counts = {}
    for line in lines:
        kind = line[6:line.index(b'"', 6)].decode()
        counts[kind] = counts.get(kind, 0) + 1
    opts.traces.mkdir(parents=True, exist_ok=True)
    write_gzip(Path(f'{stem}.trace.jsonl.gz'), data)
    write_gzip(Path(f'{stem}.history.jsonl.gz'), history)
    trace_file.unlink()
    return dict(trace_sha256=sha256(data), trace_records=len(lines),
                trace_counts=dict(sorted(counts.items())))


def check_variant(variant, case, opts, case_dir, spiceinit, data_files):
    """Two unpatched runs and one trace run of one variant; store its goldens."""
    prefix, stem_suffix = variant['prefix'], variant['stem']
    deck_text, args, raw_name = variant['deck'], variant['args'], variant['raw_name']
    common = dict(spiceinit=spiceinit, data_files=data_files, raw_name=raw_name)
    run1 = run_once(opts.reference_cli, deck_text, args, case_dir / f'{prefix}ref1', opts.timeout,
                    **common)
    run2 = run_once(opts.reference_cli, deck_text, args, case_dir / f'{prefix}ref2', opts.timeout,
                    **common)
    trace_file = (case_dir / f'{prefix}trace.jsonl').resolve()
    case_dir.mkdir(parents=True, exist_ok=True)
    if trace_file.exists():
        trace_file.unlink()
    run3 = run_once(opts.trace_cli, deck_text, args, case_dir / f'{prefix}trace', opts.timeout,
                    trace_path=trace_file, **common)
    repeat = differences(run1, run2)
    identity = differences(run1, run3)
    result = dict(args=args, deck_sha256=sha256(deck_text), status=run1['status'],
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
    stem = opts.traces / safe_id(case['id'])
    if variant['trace'] and trace_file.exists():
        result.update(store_trace(trace_file, f'{stem}{stem_suffix}', opts))
    else:
        if trace_file.exists():
            trace_file.unlink()
        result.update(trace_sha256=None, trace_records=0, trace_counts={})
    if opts.text_goldens:
        opts.text_goldens.mkdir(parents=True, exist_ok=True)
        tstem = opts.text_goldens / safe_id(case['id'])
        if variant['name'] == 'warm':
            if run1['raw'] is not None:
                Path(f'{tstem}.warm.raw').write_bytes(run1['raw'])
        else:
            Path(f'{tstem}{stem_suffix}.stdout').write_text(run1['stdout'])
            Path(f'{tstem}{stem_suffix}.stderr').write_text(run1['stderr'])
            if run1['raw'] is not None:
                Path(f'{tstem}{stem_suffix}.raw').write_bytes(run1['raw'])
            Path(f'{tstem}{stem_suffix}.invocation.json').write_text(json.dumps(
                dict(args=args, exit_status=run1['status'], spiceinit=case.get('spiceinit'),
                     deck_sha256=result['deck_sha256']), indent=1) + '\n')
    result['pass'] = not repeat and not identity
    if result['pass'] and not opts.keep_runs:
        for sub in ('ref1', 'ref2', 'trace'):
            shutil.rmtree(case_dir / f'{prefix}{sub}', ignore_errors=True)
    return result


def check_case(case, opts):
    case_dir = opts.work / safe_id(case['id'])
    deck_text = Path(case['deck']).read_bytes() if 'text' not in case else case['text']
    args = case.get('args') or DEFAULT_ARGS
    spiceinit = case['spiceinit'].encode() if case.get('spiceinit') is not None else None
    try:
        variants = case_variants(case, deck_text, args)
        data_files = data_file_pairs(case)
    except ValueError as exc:
        return dict(id=case['id'], deck=str(case['deck']), args=args,
                    deck_sha256=sha256(deck_text), status=None, raw_sha256=None,
                    repeat_diff=[], identity_diff=[], trace_sha256=None, trace_records=0,
                    trace_counts={}, error=str(exc), **{'pass': False})
    results = [check_variant(v, case, opts, case_dir, spiceinit, data_files) for v in variants]
    result = dict(id=case['id'], deck=str(case['deck']), **results[0])
    for variant, extra in zip(variants[1:], results[1:]):
        result[variant['name']] = extra
        result['repeat_diff'] = result['repeat_diff'] + [f"{variant['name']}:{k}"
                                                         for k in extra['repeat_diff']]
        result['identity_diff'] = result['identity_diff'] + [f"{variant['name']}:{k}"
                                                             for k in extra['identity_diff']]
    result['pass'] = all(r['pass'] for r in results)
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
        if r.get('error'):
            extra += f" error={r['error']}"
        print(f"{mark} {r['id']} status={r['status']} records={r['trace_records']}{extra}")
    print(f"{summary['passed']}/{summary['cases']} passed; "
          f"{len(summary['repeat_failures'])} not repeatable, "
          f"{len(summary['identity_failures'])} trace build differs")
    return 0 if summary['passed'] == summary['cases'] else 1


if __name__ == '__main__':
    sys.exit(main())
