#!/usr/bin/env python3
"""Front-end gate: `neospice --dump-stage <stage>` against the ngspice 47 text
goldens of the digital reference set
(docs/evidence/corpus/2026-12-digital-reference/text-goldens).

For every reference case (both fixture variants) that has a golden for the
stage, the deck is rebuilt from the frozen manifest and the corpus
(tools/digital_reference_set.py build_cases), written to a fresh directory as
`in.cir`, and run as

    neospice in.cir -D ngbehavior=psa --dump-stage <stage>

(the goldens' translation mode; their `ps_ports_and_pins=2` and
`auto_bridge=3` only print). Both texts go through tools/front_end_text.py.

Translate stage, per case: the TRANS_OUT cards are grouped per translated
subcircuit and compared block by block, in order. A case is
  match            every block equal, same blocks in the same order;
  mismatch         otherwise (first difference recorded);
  error            neospice failed (exit status, timeout).
Every block is compared, including those of subcircuits with a LOGICEXP or
PINDLY card (frontend/logicexp.c); --skip-behavioral leaves those out of both
sides and counts them (cases and blocks skipped).
Expand stage (`--stage expand`), per case and by the stage at which
ngspice 47 stopped (reference.jsonl `golden_last_stage`):
  op       the `listing expand` cards (tools/front_end_text.py) must equal
           the expand golden: match / mismatch / error;
  expand,  `--dump-stage expand` must fail with ngspice's message (the port
  read     count, numparam, unknown-subcircuit or UTF-8 error, compared by
           its key fields): stage_match / stage_mismatch;
  bind     expansion succeeds and the full run (`neospice in.cir -D
           ngbehavior=psa`) fails with ngspice's binding message ("unable to
           find definition of model M"): stage_match / stage_mismatch.
Autobridge stage (`--stage autobridge`), per case with an autobridge golden
(every case that ngspice 47 ran to the operating point): the
`999990000: ...` lines of `neospice in.cir -D ngbehavior=psa --dump-stage
autobridge` (the generated bridge deck as Evtcheck_nodes prints it with
auto_bridge >= 2) must equal the golden's: match / mismatch, or error when
neospice failed and printed something else.
Known differences are reported with their reason (`known` field) and still
count as mismatches.

Usage:
  tools/compare_front_end.py --cli build/neospice [--stage translate] \\
      [--jobs 12] [--limit N] [--report out.json]
"""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import threading

sys.path.insert(0, str(Path(__file__).resolve().parent))
import digital_reference_set as drs  # noqa: E402
import digital_text_goldens as dtg  # noqa: E402
import front_end_text as fet  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
GOLDENS = ROOT / 'docs/evidence/corpus/2026-12-digital-reference/text-goldens'
MANIFEST = ROOT / 'third_party/mixed-signal-baseline/kicad-inputs/manifest.json'
REFERENCE = ROOT / 'docs/evidence/corpus/2026-12-digital-reference/reference.jsonl'
SCOPE = ROOT / 'docs/evidence/corpus/2026-11-04-digital-scope/scope-digital-v1.json'
INCLUDE = re.compile(r'^\s*\.(?:include|inc|lib)\s+"?([^"\s]+)"?', re.I | re.M)
BEHAVIORAL = re.compile(r'^\s*u\S*\s+(logicexp|pindly)\b', re.I)
_behavioral_cache = {}
_behavioral_lock = threading.Lock()


def behavioral_subckts(path):
    """Names of the .subckt definitions of a file (and the files it includes)
    that hold a LOGICEXP or PINDLY card."""
    with _behavioral_lock:
        return _behavioral_subckts(str(path))


def _behavioral_subckts(path):
    if path in _behavioral_cache:
        return _behavioral_cache[path]
    _behavioral_cache[path] = set()
    names, current = set(), None
    try:
        text = Path(path).read_text(errors='replace')
    except OSError:
        return names
    for line in text.splitlines():
        words = line.split()
        if not words:
            continue
        head = words[0].lower()
        if head == '.subckt' and len(words) > 1:
            current = words[1].lower()
        elif head.startswith('.ends'):
            current = None
        elif current and BEHAVIORAL.match(line):
            names.add(current)
    for inc in INCLUDE.findall(text):
        p = Path(inc)
        if not p.is_absolute():
            p = Path(path).parent / p
        names |= _behavioral_subckts(str(p))
    _behavioral_cache[path] = names
    return names


def run_case(case, cli, stage, timeout):
    work = Path(tempfile.mkdtemp(prefix='fe-'))
    try:
        (work / 'in.cir').write_bytes(case['text'])
        try:
            args = [str(cli), 'in.cir', '-D', 'ngbehavior=psa']
            if stage:
                args += ['--dump-stage', stage]
            else:
                args += ['-o', 'out.raw']
            proc = subprocess.run(args,
                                  cwd=work, capture_output=True, timeout=timeout)
            return proc.returncode, proc.stdout.decode('utf-8', 'replace'), \
                proc.stderr.decode('utf-8', 'replace')
        except subprocess.TimeoutExpired:
            return None, '', 'timeout'
    finally:
        shutil.rmtree(work, ignore_errors=True)


def first_difference(want, got):
    for i, (w, g) in enumerate(zip(want, got)):
        if w != g:
            return dict(index=i, ngspice=w, neospice=g)
    if len(want) != len(got):
        i = min(len(want), len(got))
        return dict(index=i, ngspice=want[i] if i < len(want) else None,
                    neospice=got[i] if i < len(got) else None)
    return None


def compare_translate(case, golden_text, rc, out, err, skip_behavioral):
    want = fet.trans_out_blocks(fet.trans_out_cards(golden_text))
    if rc != 0:
        return dict(status='error', returncode=rc, stderr=err[-400:])
    got = fet.trans_out_blocks(fet.trans_out_cards(out))
    behavioral = set()
    for inc in INCLUDE.findall(case['text'].decode('utf-8', 'replace')):
        behavioral |= behavioral_subckts(inc)
    skipped = 0
    behavioral_blocks = sum(1 for n, _ in want if n in behavioral)
    if skip_behavioral:
        skipped = sum(1 for n, _ in want if n in behavioral)
        want = [b for b in want if b[0] not in behavioral]
        got = [b for b in got if b[0] not in behavioral]
    res = dict(blocks=len(want), behavioral_blocks=behavioral_blocks, behavioral_skipped=skipped)
    if [n for n, _ in want] != [n for n, _ in got]:
        res.update(status='mismatch', kind='block order or set',
                   difference=first_difference([n for n, _ in want], [n for n, _ in got]))
        return res
    for (name, w), (_, g) in zip(want, got):
        if w != g:
            res.update(status='mismatch', kind='block', subckt=name,
                       difference=first_difference(w, g))
            return res
    res.update(status='match')
    return res


def autobridge_lines(text):
    return [l for l in text.replace('\r', '').split('\n') if dtg.AUTOBRIDGE.match(l)]


def compare_autobridge(golden_text, rc, out, err):
    want, got = autobridge_lines(golden_text), autobridge_lines(out)
    if want == got:
        return dict(status='match', cards=len(want))
    if rc != 0:
        return dict(status='error', returncode=rc, stderr=err[-400:], cards=len(want))
    return dict(status='mismatch', difference=first_difference(want, got), cards=len(want))


def compare_expand(golden_text, rc, out, err):
    if rc != 0:
        return dict(status='error', returncode=rc, stderr=err[-400:])
    want, got = fet.listing_cards(golden_text), fet.listing_cards(out)
    if want == got:
        return dict(status='match', cards=len(want))
    res = dict(status='mismatch', difference=first_difference(want, got), cards=len(want))
    known = known_expand_difference(want, got)
    if known:
        res['known'] = known
    return res


ANALYSIS = re.compile(r'^\.(dc|tran|ac|op|noise|tf|sens|pz|four|fourier|meas|measure|temp|step)\b')


def known_expand_difference(want, got):
    """The reason for a listing difference that is a known neospice policy."""
    extra = [c for c in want if c not in got]
    if extra and all(ANALYSIS.match(c) for c in extra) and [c for c in want if c in got] == got:
        return ('analysis cards of an included file: neospice drops top-level analysis '
                'commands of .include/.lib text (netlist_parser.cpp read_and_resolve_includes); '
                'ngspice 47 keeps and runs them')
    return None


PORT_NG = re.compile(r'(Too few|Too many) parameters for subcircuit type "([^"]*)" \(instance: x(.*)\)')
PORT_NEO = re.compile(r'(Too few|Too many) parameters for subcircuit type "([^"]*)" \(instance: ([^)]*)\)')
BIND_NG = re.compile(r'MIF-ERROR - unable to find definition of model (\S+)')
BIND_NEO = re.compile(r"unable to find definition of model '([^']*)'")
# frontend/subckt.c translate(): a body card with fewer tokens than its nodes
# (subckt.c:1366-1374, 1455-1463).
TOO_FEW_NODES_NG = re.compile(r'Error: too few nodes: (.*)$', re.M)
# MIFgetMod (xspice/mif/mifgetmod.c): a model parameter that does not read.
MIF_MODEL_NG = re.compile(r'MIF-ERROR - model: \S+ - .+$')


NOT_PARSED = 'Error: circuit not parsed.'
INTERRUPTED = 'Simulation interrupted due to error!'


def not_parsed_key(text):
    """The error line ngspice 47 printed before its last "Error: circuit not
    parsed." in `text` (one stream), or None.

    A card that fails to parse is reported as "Error on line N or its
    substitute:", the card and the error message (inp.c:1505-1506), then
    "Simulation interrupted due to error!" (inp.c:1926-1969, main.c:1509-1525);
    the run command that follows prints "Error: circuit not parsed."
    (runcoms.c:249-250). The key is the last non-blank line before it that is
    not the interruption line: the error message."""
    lines = text.splitlines()
    idx = [i for i, ln in enumerate(lines) if ln.strip() == NOT_PARSED]
    if not idx:
        return None
    for ln in reversed(lines[:idx[-1]]):
        s = ln.strip()
        if s and s != INTERRUPTED:
            return s
    return None


def ngspice_failure(ref):
    """(kind, key) of ngspice 47's front-end failure from its diagnostics.

    `ref['streams']`, when present, holds ngspice's output by stream (stdout,
    stderr); an unnamed failure whose last diagnostic is "Error: circuit not
    parsed." is then keyed on the error line before it (not_parsed_key)."""
    lines = [d['line'] for d in ref['diagnostics']['lines']]
    for ln in lines:
        m = PORT_NG.search(ln)
        if m:
            return 'ports', (m.group(1), m.group(2), m.group(3))
    for ln in lines:
        m = BIND_NG.search(ln)
        if m:
            return 'bind', m.group(1)
    for i, ln in enumerate(lines):
        if 'Cannot compute substitute' in ln:
            return 'numparam', None
        if 'UTF-8 syntax error' in ln:
            # The key is the line and token of the error ("line N at token/word W").
            return 'utf8', lines[i + 1].strip() if i + 1 < len(lines) else None
        if 'unknown subckt:' in ln:
            return 'unknown_subckt', ln.split('unknown subckt:', 1)[1].strip()
        m = TOO_FEW_NODES_NG.search(ln)
        if m:
            return 'too_few_nodes', ' '.join(m.group(1).split())
        m = MIF_MODEL_NG.search(ln)
        if m:
            return 'mif_model', m.group(0).strip()
    if lines and lines[-1] == NOT_PARSED and ref.get('streams'):
        stream = ref['diagnostics']['lines'][-1].get('stream')
        key = not_parsed_key(ref['streams'].get(stream, ''))
        if key:
            return 'other', key
    return 'other', lines[-1] if lines else ''


def neospice_matches(kind, key, err):
    """Whether neospice's stderr reports the failure ngspice 47 reports."""
    if kind == 'ports':
        for m in PORT_NEO.finditer(err):
            if (m.group(1), m.group(2), m.group(3)) == key:
                return True
        return False
    if kind == 'bind':
        return any(n == key or n.endswith('.' + key) for n in BIND_NEO.findall(err))
    if kind == 'numparam':
        return 'Cannot compute substitute' in err or 'undefined parameter' in err.lower()
    if kind == 'utf8':
        return 'UTF-8 syntax error' in err and (key is None or key in err)
    if kind == 'too_few_nodes':
        # The card text after the message, as translate() prints it.
        return any(' '.join(m.group(1).split()) == key for m in TOO_FEW_NODES_NG.finditer(err))
    if kind == 'mif_model':
        return key in err
    if kind == 'unknown_subckt':
        return 'unknown subckt' in err.lower() or 'unknown subcircuit' in err.lower()
    return False


def compare_stage(case, ref, cli, timeout, rc, out, err):
    """Stage and message parity of a case that ngspice 47 stops in the front end."""
    stage = ref['golden_last_stage']
    kind, key = ngspice_failure(ref)
    res = dict(ngspice_stage=stage, ngspice_failure=kind, ngspice_key=key)
    if stage == 'bind':
        if rc != 0:
            res.update(status='stage_mismatch', reason='expansion failed', stderr=err[-400:])
            return res
        rc2, _, err2 = run_case(case, cli, None, timeout)
        ok = rc2 != 0 and neospice_matches(kind, key, err2)
        res.update(status='stage_match' if ok else 'stage_mismatch', returncode=rc2,
                   stderr=err2[-400:])
        return res
    ok = rc != 0 and neospice_matches(kind, key, err)
    res.update(status='stage_match' if ok else 'stage_mismatch', returncode=rc, stderr=err[-400:])
    return res


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--cli', type=Path, default=ROOT / 'build/neospice')
    ap.add_argument('--stage', choices=('translate', 'expand', 'autobridge'), default='translate')
    ap.add_argument('--corpus', type=Path, default=Path(os.environ.get(
        'KICAD_MODELS', ROOT.parents[2] / 'third_party/KiCad-Spice-Library/Models'
        if (ROOT.parents[2] / 'third_party').exists() else ROOT / 'third_party/KiCad-Spice-Library/Models')))
    ap.add_argument('--manifest', type=Path, default=MANIFEST)
    ap.add_argument('--goldens', type=Path, default=GOLDENS)
    ap.add_argument('--jobs', type=int, default=12)
    ap.add_argument('--timeout', type=float, default=60.0)
    ap.add_argument('--limit', type=int, default=0)
    ap.add_argument('--skip-behavioral', action='store_true')
    ap.add_argument('--report', type=Path)
    args = ap.parse_args()
    args.cli = args.cli.resolve()

    kind = {'translate': 'trans_out', 'expand': 'expand', 'autobridge': 'autobridge'}[args.stage]
    index = {}
    for line in open(args.goldens / 'index.jsonl'):
        e = json.loads(line)
        index[(e['case_id'], e['variant'])] = e
    # The template hash identifies the fixture; the deck hash also covers the
    # asset directory, which differs from the reference run's.
    templates, refs = {}, {}
    for line in open(REFERENCE):
        r = json.loads(line)
        templates[(r['case_id'], r['variant'])] = r['netlist_sha256']
        refs[(r['case_id'], r['variant'])] = r
    cases, _ = drs.build_cases(args.manifest, args.corpus, SCOPE, verify_inputs=False)
    todo = []
    for c in cases:
        e = index.get((c['case_id'], c['variant']))
        ref = refs.get((c['case_id'], c['variant']))
        front_end_stop = (args.stage == 'expand' and ref is not None and
                          ref['golden_last_stage'] in ('read', 'expand', 'bind'))
        if not front_end_stop and (not e or not e.get(kind)):
            continue
        if templates.get((c['case_id'], c['variant'])) != c['netlist_sha256']:
            raise SystemExit(f"fixture differs from the reference run's: {c['case_id']}.{c['variant']}")
        todo.append((c, None if front_end_stop else e[kind]))
    if args.limit:
        todo = todo[:args.limit]

    blob_cache = {}

    def one(item):
        case, sha = item
        if sha is not None and sha not in blob_cache:
            blob_cache[sha] = dtg.read_blob(args.goldens, sha)
        rc, out, err = run_case(case, args.cli, args.stage, args.timeout)
        if sha is None:
            res = compare_stage(case, refs[(case['case_id'], case['variant'])], args.cli,
                                args.timeout, rc, out, err)
        elif args.stage == 'translate':
            res = compare_translate(case, blob_cache[sha], rc, out, err, args.skip_behavioral)
        elif args.stage == 'autobridge':
            res = compare_autobridge(blob_cache[sha], rc, out, err)
        else:
            res = compare_expand(blob_cache[sha], rc, out, err)
        res.update(case_id=case['case_id'], variant=case['variant'], category=case['category'])
        return res

    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        results = list(pool.map(one, todo))
    counts = Counter(r['status'] for r in results)
    skipped_cases = sum(1 for r in results if r.get('behavioral_skipped'))
    behavioral_cases = sum(1 for r in results if r.get('behavioral_blocks'))
    skipped_blocks = sum(r.get('behavioral_skipped', 0) for r in results)
    compared_blocks = sum(r.get('blocks', 0) for r in results)
    by_cat = Counter((r['category'], r['status']) for r in results)
    summary = dict(stage=args.stage, cases=len(results), counts=dict(sorted(counts.items())),
                   compared_blocks=compared_blocks,
                   cases_with_behavioral_blocks=behavioral_cases,
                   behavioral_blocks=sum(r.get('behavioral_blocks', 0) for r in results),
                   cases_with_behavioral_blocks_skipped=skipped_cases,
                   behavioral_blocks_skipped=skipped_blocks,
                   by_category={f'{k[0]}/{k[1]}': v for k, v in sorted(by_cat.items())})
    print(json.dumps(summary, indent=1))
    known = Counter(r['known'] for r in results if r.get('known'))
    if known:
        summary['known_mismatches'] = dict(known)
        print(json.dumps(dict(known_mismatches=dict(known)), indent=1))
    for r in [r for r in results
              if r['status'] in ('mismatch', 'error', 'stage_mismatch') and not r.get('known')][:10]:
        print(json.dumps(r)[:600])
    if args.report:
        args.report.write_text(json.dumps(dict(summary=summary, results=results), indent=1) + '\n')
    return 0 if all(counts.get(k, 0) == 0 for k in ('mismatch', 'error', 'stage_mismatch')) else 1


if __name__ == '__main__':
    sys.exit(main())
