#!/usr/bin/env python3
"""Transient mixed-signal comparison (task 3.9): neospice against the ngspice 47
transient goldens.

Cases: the transient reference set (`tests/circuits/mixed_signal/tran_reference`,
deck list in `index.json`) and the dedicated fixtures and examples of
`tests/circuits/mixed_signal/tran` (every deck with goldens in `tran/goldens`);
`--set trace_smoke` and `--set models` add the transient smoke and model
goldens. Each deck is materialized (`__KICAD_MODELS_ROOT__` -> the pinned corpus,
`__DECK_DIR__` -> the deck's directory; with the two paths of the golden run it
must hash to the golden's `deck_sha256`), written to a
fresh directory as `in.cir` with the golden's `.spiceinit`, and run with the
golden invocation translated as `compare_digital_reference.neospice_command`
does, plus the event trace:

    ngspice -n -D ngbehavior=psa -b in.cir -r op.raw
    neospice in.cir -D ngbehavior=psa -o op.raw --events events.json --event-trace trace.jsonl

with the timeout of `compare_digital_reference.py`.

Analog: the raw plots of both programs, plot by plot (`Plotname`, labels in
order, headers parsed by `compare_kicad_models._parse_raw_plot`). A transient
plot is compared by a port of `compare_transient`
(tests/framework/comparator.cpp:322-351, the interpolation of
comparator.cpp:119-182 with its long double arithmetic, default
`Tolerance{1e-3, 1e-9}`); any other plot (the `.op` of an `.op` + `.tran`
deck) by `compare_digital_reference.compare_analog` (the DC tolerances).

Events (`tools/event_history.py`):
* the neospice EventResult (`--events`, record `tran`) equals
  `reconstruct(neospice trace, save=True)`, and the history record of the
  neospice trace, if any, too (neospice keeps `save = true`, plan D5);
* per node, the ngspice and neospice reconstructions with `save = true`
  (CKTinitTime and UIC from the deck's `.tran` card and the trace), every
  accepted evaluation (step as a double, bit for bit, op flag, value,
  per-driver values) and their global order;
* the neospice last entries against the golden `history` record;
* a `dcop` history (an `.op` before the `.tran`) exactly, as in phase 2.

Statuses (plan decision D9, design section 5), one per case:

  exact_match               ngspice 47 completed; neospice completed; every
                            event entry, its order and the last entries are
                            identical; every analog plot within tolerance. The
                            pairwise step report is attached.
  analog_step_difference    ngspice 47 completed; neospice completed; per node
                            the same value sequences and the same delay
                            operands; every event entry whose time differs has
                            a primary cause chain of the same shape and delays
                            as ngspice's, ending at an analog time point (a
                            hybrid STEP_PENDING call or an ANALOG call, marked
                            when a temporary breakpoint set that time) that is
                            an accepted step in both programs, paired by
                            `event_history.pairwise`, with differing times. The
                            analog columns are reported, not gated. Never
                            counted as a match: each is investigated as an
                            analog discrepancy.
  reference_defect          not a match, and ngspice simulated a literal
                            plain-gate `$d_hi` node (phase 2 rule,
                            compare_digital_reference.literal_dhi_nodes),
                            reason `plain_gate_dhi`; or, reason
                            `real_to_v_gain`, the events are exact, only the
                            analog plots differ, and the only difference of
                            the two traces' `analog_call` records is the
                            output of real_to_v instances with gain != 1, each
                            replayed bit for bit with ngspice 47's ramp
                            (gain on the interpolation term only,
                            real_to_v/cfunc.mod:47-48) on the ngspice side and
                            with the ramp value times gain on the neospice side
                            (`real_to_v_gain`; proof in
                            docs/evidence/mixed-signal/phase6-defects/README.md).
  excluded_interface        an `N`/`O` interface case (none in these sets).
  front_end_failure_parity  ngspice 47 stopped before any analysis and
                            neospice fails with the same failure
                            (compare_digital_reference.front_end_parity; a
                            failure kind it does not name needs ngspice's last
                            diagnostic line in neospice's output, or, when that
                            line is "Error: circuit not parsed.", the error
                            line before it).
  analysis_failure_parity   ngspice 47 failed in the analysis (non-zero exit or
                            history rc) and neospice fails too, printing each
                            of ngspice's key messages (phase 2 keys plus
                            "Timestep too small" and "Finding the operating
                            point for transient simulation failed").
  mismatch                  anything else; `reason` says what differed.

A deck named in an `excluded.ndjson` beside it or in its set directory is not
a case: its deck and goldens are kept, and the entry's `excluded` field says
why no set runs it.

Phase 6 (plan decisions D9, D10): a deck list (`decks.ndjson` or
`decks.jsonl`) beside a deck or in its set directory may give the case
`data_files`, copied at their relative paths beside `in.cir`, and `eprint`
nodes; with an `<stem>.eprint.stdout` golden, neospice runs a second time with
`--eprint` and its text is compared byte for byte
(compare_digital_reference.compare_eprint): a difference makes the case a
mismatch (reason `eprint`), except in a `reference_defect` case. `--dir`
adds a set directory outside the fixed sets (the phase 6 model fixtures).

Output: a JSON report per case (`--reports DIR`: first difference, pairwise
step report, cause chains of differing events), one JSON line per case
(`--out`), a summary (`--summary`) and a printed table. Exit status 1 when any
case is a mismatch.

Usage:
  tools/compare_transient_reference.py --cli build/neospice [--set tran_reference]
      [--set tran] [--dir DIR] [--case ID] [--subset FILE] [--jobs 6] [--reports DIR]
      [--out results.jsonl] [--summary summary.json]
"""
import argparse
from collections import Counter
from concurrent.futures import ProcessPoolExecutor
import gzip
import hashlib
import json
import math
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import compare_digital_reference as cdr  # noqa: E402
import compare_kicad_models as ckm  # noqa: E402
import event_history as eh  # noqa: E402
import run_kicad_experiment as rke  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
MS = ROOT / 'tests' / 'circuits' / 'mixed_signal'
SETS = ('tran_reference', 'tran', 'trace_smoke', 'models')
DEFAULT_SETS = ('tran_reference', 'tran')
STATUSES = ('exact_match', 'analog_step_difference', 'reference_defect', 'excluded_interface',
            'front_end_failure_parity', 'analysis_failure_parity', 'mismatch')
CORPUS_TOKEN = '__KICAD_MODELS_ROOT__'
DECK_DIR_TOKEN = '__DECK_DIR__'
# The corpus and repository paths in the decks the goldens were recorded from;
# `deck_sha256` covers them. Only the hash check uses them.
GOLDEN_CORPUS = '/home/subhagato/Codes/neospice/third_party/KiCad-Spice-Library/Models'
GOLDEN_ROOT = '/home/subhagato/Codes/neospice/.claude/worktrees/mixed-signal'
DETAIL_LIMIT = 20
REL_TOL, ABS_TOL = 1e-3, 1e-9      # tests/framework/comparator.hpp:11-14
DBL_EPS = 2.220446049250313e-16    # std::numeric_limits<double>::epsilon()
TRAN_ANALYSIS_KEYS = cdr.ANALYSIS_KEYS + [
    (re.compile(r'[Tt]imestep too small'), lambda m: ['Timestep too small']),
    (re.compile(r'Finding the operating point for transient simulation failed'),
     lambda m: ['Finding the operating point for transient simulation failed']),
]


# --------------------------------------------------------------------- cases

def _deck_for(directory, stem):
    for d in (directory, directory / 'examples'):
        if not d.is_dir():
            continue
        for p in sorted(d.iterdir()):
            if p.is_file() and p.stem == stem and p.suffix in ('.cir', '.deck', '.sp', '.net'):
                return p
    return None


def deck_entries(*directories):
    """id -> deck-list entry of the first `decks.ndjson` / `decks.jsonl` found
    in the directories (phase 6: `data_files`, `eprint`)."""
    for d in directories:
        for name in ('decks.ndjson', 'decks.jsonl'):
            p = Path(d) / name
            if p.is_file():
                return {e['id']: e for e in (json.loads(ln) for ln in p.read_text().splitlines()
                                             if ln.strip())}
    return {}


def excluded_entries(*directories):
    """id -> entry of every `excluded.ndjson` in the directories: decks whose
    decks and goldens are kept but that no set runs. Each entry has the deck
    list's fields and `excluded`, the reason."""
    out = {}
    for d in directories:
        p = Path(d) / 'excluded.ndjson'
        if p.is_file():
            for ln in p.read_text().splitlines():
                if ln.strip():
                    e = json.loads(ln)
                    out.setdefault(e['id'], e)
    return out


def _gated(cases, set_dir_of):
    """The cases without an `excluded.ndjson` entry beside the deck or in the
    set directory."""
    return [c for c in cases
            if c['stem'] not in excluded_entries(Path(c['deck']).parent, set_dir_of(c))]


def _with_entries(cases, set_dir):
    """Each case with its deck-list entry (`entry`, {} without one)."""
    for c in cases:
        c['entry'] = deck_entries(Path(c['deck']).parent, set_dir).get(c['stem'], {})
    return cases


def discover_dirs(dirs):
    """Cases of extra set directories (`--dir`): goldens in `<dir>/goldens`
    (or `<dir>/examples/goldens`), decks beside them, set name = directory
    name."""
    cases = []
    for d in map(Path, dirs):
        for gdir in (d / 'goldens', d / 'examples' / 'goldens'):
            if not gdir.is_dir():
                continue
            for inv in sorted(gdir.glob('*.invocation.json')):
                stem = inv.name[:-len('.invocation.json')]
                if stem.endswith('.eprint'):
                    continue
                deck = _deck_for(d, stem)
                if deck is not None:
                    cases.append(dict(id=f'{d.name}/{stem}', set=d.name, stem=stem, deck=deck,
                                      goldens=gdir))
        cases = [c for c in cases if c['set'] != d.name] + \
            _gated([c for c in cases if c['set'] == d.name], lambda c, d=d: d)
        _with_entries([c for c in cases if c['set'] == d.name], d)
    return cases


def discover(sets=DEFAULT_SETS, ms=MS):
    """Case dicts (id, set, stem, deck, goldens, entry) of the chosen sets, in
    order."""
    cases = []
    ms = Path(ms)
    for s in sets:
        if s == 'tran_reference':
            for e in json.loads((ms / s / 'index.json').read_text()):
                cases.append(dict(id=f"{s}/{e['id']}", set=s, stem=e['id'],
                                  deck=ms / s / 'decks' / f"{e['id']}.cir",
                                  goldens=ms / s / 'goldens'))
            continue
        gdirs = [ms / s / 'goldens', ms / s / 'examples' / 'goldens']
        for gdir in gdirs:
            if not gdir.is_dir():
                continue
            for inv in sorted(gdir.glob('*.invocation.json')):
                stem = inv.name[:-len('.invocation.json')]
                if stem.endswith('.eprint'):
                    continue
                deck = _deck_for(ms / s, stem)
                if deck is None:
                    continue
                if s in ('trace_smoke', 'models') and not re.search(
                        r'(?im)^\s*\.tran\b', deck.read_text(errors='replace')):
                    continue
                cases.append(dict(id=f'{s}/{stem}', set=s, stem=stem, deck=deck, goldens=gdir))
    cases = _gated(cases, lambda c: ms / c['set'])
    for c in cases:
        c['entry'] = deck_entries(Path(c['deck']).parent, ms / c['set']).get(c['stem'], {})
    return cases


def materialize(case, corpus):
    """The deck bytes to run, with the corpus at `corpus`."""
    return _fill_tokens(case, str(Path(corpus).resolve()), str(_deck_dir(case)))


def golden_deck_sha256(case):
    """The hash of the deck as the golden run had it, whatever this machine's
    corpus and repository paths."""
    deck_dir = _deck_dir(case)
    if deck_dir.is_relative_to(ROOT):
        deck_dir = f'{GOLDEN_ROOT}/{deck_dir.relative_to(ROOT).as_posix()}'
    return hashlib.sha256(_fill_tokens(case, GOLDEN_CORPUS, str(deck_dir))).hexdigest()


def _deck_dir(case):
    return Path(case['deck']).resolve().parent


def _fill_tokens(case, corpus, deck_dir):
    raw = Path(case['deck']).read_bytes()
    raw = raw.replace(CORPUS_TOKEN.encode(), corpus.encode())
    return raw.replace(DECK_DIR_TOKEN.encode(), deck_dir.encode())


def spice_number(text):
    """A SPICE number with its scale suffix (`1n`, `2.5meg`, `10us`)."""
    m = re.fullmatch(r'([-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?)([a-zA-Z]*)', text.strip())
    if not m:
        raise ValueError(text)
    value, suffix = float(m.group(1)), m.group(2).lower()
    for s, f in (('meg', 1e6), ('mil', 25.4e-6), ('t', 1e12), ('g', 1e9), ('k', 1e3),
                 ('m', 1e-3), ('u', 1e-6), ('n', 1e-9), ('p', 1e-12), ('f', 1e-15)):
        if suffix.startswith(s):
            return value * f
    return value


def tran_card(text):
    """(tstart, uic) of the deck's last `.tran` card (CKTinitTime and MODEUIC);
    (0.0, None) without one. Continuation lines are joined."""
    if isinstance(text, bytes):
        text = text.decode('utf-8', 'replace')
    lines = []
    for line in text.splitlines():
        if line.startswith('+') and lines:
            lines[-1] += ' ' + line[1:]
        else:
            lines.append(line)
    found = (0.0, None)
    for line in lines:
        toks = line.split(';', 1)[0].split()
        if not toks or toks[0].lower() != '.tran':
            continue
        nums, uic = [], False
        for t in toks[1:]:
            if t.lower() == 'uic':
                uic = True
                continue
            try:
                nums.append(spice_number(t))
            except ValueError:
                pass
        found = (nums[2] if len(nums) >= 3 else 0.0, uic)
    return found


# ------------------------------------------------------------------- goldens

def _read_bytes(path):
    path = Path(path)
    if not path.exists():
        gz = Path(str(path) + '.gz')
        if not gz.exists():
            return None
        path = gz
    data = path.read_bytes()
    return gzip.decompress(data) if data[:2] == b'\x1f\x8b' else data


def load_golden(case):
    """The ngspice 47 side of a case from its goldens."""
    g, stem = Path(case['goldens']), case['stem']
    inv = json.loads((g / f'{stem}.invocation.json').read_text())
    trace_path = g / f'{stem}.trace.jsonl.gz'
    trace = eh.read_trace(trace_path) if trace_path.exists() else []
    ep_out, ep_err = g / f'{stem}.eprint.stdout', g / f'{stem}.eprint.stderr'
    return dict(invocation=inv,
                stdout=(g / f'{stem}.stdout').read_text(errors='replace'),
                stderr=(g / f'{stem}.stderr').read_text(errors='replace'),
                raw=_read_bytes(g / f'{stem}.raw'),
                trace=trace,
                eprint_stdout=ep_out.read_text(errors='replace') if ep_out.exists() else None,
                eprint_stderr=ep_err.read_text(errors='replace') if ep_err.exists() else None)


def analyses(trace):
    """Analysis names of a trace in run order."""
    return [r['name'] for r in trace if r['r'] == 'analysis']


def histories(trace):
    """analysis name -> history record of a trace (or EventResult list)."""
    return {r['analysis']: r for r in trace if r.get('r', 'history') == 'history'
            and 'nodes' in r and 'analysis' in r}


def golden_outcome(golden):
    """('completed' | 'analysis_failure' | 'front_end_failure', stage)."""
    names = analyses(golden['trace'])
    hist = histories(golden['trace'])
    status = golden['invocation'].get('exit_status')
    if not names:
        text = golden['stdout'] + '\n' + golden['stderr']
        if status == 0 and golden['raw'] is not None:
            return 'completed', 'analysis'
        stage = rke.infer_last_stage(False, status == 'timeout', False, text)
        return 'front_end_failure', stage
    if status != 0 or any(h.get('rc') for h in hist.values()) or golden['raw'] is None:
        return 'analysis_failure', 'analysis'
    return 'completed', 'analysis'


# ----------------------------------------------------------------------- raw

def read_raw(data):
    """Every plot of a binary raw file with its vectors: dicts with plotname,
    flags, variables, types, keys (`name#k` for a repeated name), num_points,
    complete and `vectors` (one list per variable, None when incomplete).
    Headers are parsed by compare_kicad_models._parse_raw_plot."""
    if data is None:
        return None
    marker = b'Binary:\n'
    starts = [m.start() for m in re.finditer(re.escape(b'Plotname:'), data)] or [0]
    plots = []
    for k, start in enumerate(starts):
        end = starts[k + 1] if k + 1 < len(starts) else len(data)
        block = data[start:end]
        b = block.find(marker)
        if b < 0:
            continue
        payload = block[b + len(marker):]
        hdr = ckm._parse_raw_plot(block[:b].decode('utf-8', errors='replace'), payload)
        if hdr is None:
            continue
        nv, npts = hdr['num_vars'], hdr['num_points']
        stride = 16 if 'complex' in hdr['flags'] else 8
        vectors = None
        if hdr['complete'] and stride == 8:
            vals = struct.unpack(f'<{nv * npts}d', payload[:nv * npts * 8])
            vectors = [list(vals[i::nv]) for i in range(nv)]
        plots.append(dict(plotname=hdr['plotname'], flags=hdr['flags'],
                          variables=hdr['variables'],
                          types=[c['type'] for c in hdr['columns']],
                          keys=[c['key'] for c in hdr['columns']],
                          num_points=npts, complete=hdr['complete'], vectors=vectors))
    return plots


# ------------------------------------------------- compare_transient (port)

def _flat(a, b):
    return abs(a - b) <= 8 * DBL_EPS * max(abs(a), abs(b))


def interpolate(xs, ys, x):
    """comparator.cpp:119-182: the sample at its own coordinate, linear next to
    flat segments, else the four-point stencil with the smallest third divided
    difference, in long double (numpy.longdouble, x87 80-bit here)."""
    n = len(xs)
    if n == 0:
        return 0.0
    if x <= xs[0]:
        return ys[0]
    if x >= xs[-1]:
        return ys[-1]
    lo, hi = 0, n
    while lo < hi:                       # std::lower_bound
        mid = (lo + hi) // 2
        if xs[mid] < x:
            lo = mid + 1
        else:
            hi = mid
    idx = lo
    if idx == 0:
        return ys[0]
    if x == xs[idx]:
        return ys[idx]
    ia, ib = idx - 1, idx
    ya, yb = ys[ia], ys[ib]
    t = (x - xs[ia]) / (xs[ib] - xs[ia])
    linear = ya + t * (yb - ya)
    if (ia > 0 and _flat(ys[ia - 1], ya)) or _flat(ya, yb) or (ib + 1 < n and _flat(yb, ys[ib + 1])):
        return linear
    LD = np.longdouble
    scale = LD(xs[ib]) - LD(xs[ia])

    def coordinate(i):
        return (LD(xs[i]) - LD(xs[ia])) / scale

    def coefficients(left, count):
        d = [LD(0)] * 4
        for j in range(count):
            d[j] = LD(ys[left + j])
        for order in range(1, count):
            for j in range(count - 1, order - 1, -1):
                d[j] = (d[j] - d[j - 1]) / (coordinate(left + j) - coordinate(left + j - order))
        return d

    count = min(4, n)
    first = ib - (count - 1) if ib >= count - 1 else 0
    last = min(ia, n - count)
    left = first
    d = coefficients(left, count)
    for cand in range(first + 1, last + 1):
        nxt = coefficients(cand, count)
        if abs(nxt[count - 1]) < abs(d[count - 1]):
            left, d = cand, nxt
    query = (LD(x) - LD(xs[ia])) / scale
    value = d[count - 1]
    for j in range(count - 1, 0, -1):
        value = d[j - 1] + (query - coordinate(left + j - 1)) * value
    return float(value)


def relative_error(expected, actual, abstol):
    if not (math.isfinite(expected) and math.isfinite(actual)):
        return math.inf
    return abs(expected - actual) / max(abs(expected), abstol)


def _valid_axis(axis):
    if not axis:
        return False
    for i, v in enumerate(axis):
        if not math.isfinite(v) or v < 0.0 or (i > 0 and v <= axis[i - 1]):
            return False
    return True


def _same_coordinate(a, b, snap=0.0):
    return abs(a - b) <= max(snap, 64 * DBL_EPS * max(abs(a), abs(b)))


def compare_transient(expected, actual, rel=REL_TOL, abstol=ABS_TOL):
    """Port of compare_transient (tests/framework/comparator.cpp:322-376).

    `expected` / `actual`: dict(time=[...], voltages={key: [...]},
    currents={key: [...]}). Returns dict(passed, worst_signal, worst_error,
    points, signals, detail)."""
    def valid(v):
        if len(v['time']) < 2 or not _valid_axis(v['time']):
            return False
        if not v['voltages'] and not v['currents']:
            return False
        for group in (v['voltages'], v['currents']):
            for vals in group.values():
                if len(vals) != len(v['time']) or not all(math.isfinite(x) for x in vals):
                    return False
        return True

    if not (valid(expected) and valid(actual)):
        return dict(passed=False, worst_signal='transient (invalid, empty, or unconverged result)',
                    worst_error=math.inf, points=0, signals=[])
    et, at = expected['time'], actual['time']
    if not ((at[0] <= et[0] or _same_coordinate(at[0], et[0], 1e-18)) and
            (at[-1] >= et[-1] or _same_coordinate(at[-1], et[-1], 1e-18))):
        return dict(passed=False, worst_signal='time (actual does not cover reference interval)',
                    worst_error=math.inf, points=0, signals=[])
    times = sorted(set(et) | set(at))          # std::set_union of two sorted axes
    res = dict(passed=True, worst_signal='', worst_error=0.0, points=0, signals=[])
    for group in ('voltages', 'currents'):     # std::map order: by name
        for name in sorted(expected[group]):
            exp_vals = expected[group][name]
            act_vals = actual[group].get(name)
            if act_vals is None:
                res.update(passed=False, worst_signal=name, worst_error=math.inf)
                return res
            sig = dict(name=name, points=0, max_absolute_error=0.0, max_normalized_error=0.0,
                       worst_coordinate=0.0, reference_at_worst=0.0, actual_at_worst=0.0)
            for t in times:
                if t < et[0] or t > et[-1]:
                    continue
                ref = interpolate(et, exp_vals, t)
                obs = interpolate(at, act_vals, t)
                err = relative_error(ref, obs, abstol)
                aerr = abs(ref - obs) if math.isfinite(ref) and math.isfinite(obs) else math.inf
                sig['max_absolute_error'] = max(sig['max_absolute_error'], aerr)
                if sig['points'] == 0 or err > sig['max_normalized_error']:
                    sig.update(max_normalized_error=err, worst_coordinate=t,
                               reference_at_worst=ref, actual_at_worst=obs)
                sig['points'] += 1
                res['points'] += 1
                if err > res['worst_error']:
                    res['worst_error'], res['worst_signal'] = err, name
                if err > rel:
                    res['passed'] = False
            res['signals'].append(sig)
    if res['points'] == 0:
        res.update(passed=False, worst_signal='transient (no points compared)', worst_error=math.inf)
    return res


def _transient_of(plot):
    """A raw transient plot as compare_transient's TransientResult: the first
    column is time, `current` columns are currents, the rest voltages, keyed by
    column key (a repeated label keeps every column)."""
    vec = plot['vectors']
    out = dict(time=vec[0], voltages={}, currents={})
    for key, typ, v in zip(plot['keys'][1:], plot['types'][1:], vec[1:]):
        (out['currents'] if typ == 'current' else out['voltages'])[key] = v
    return out


def compare_analog(ng_plots, neo_plots):
    """Plot by plot: names and labels in order; transient plots by
    compare_transient, other plots by the DC tolerances on their first point."""
    res = dict(ok=True, plots=[])
    if ng_plots is None or neo_plots is None:
        return dict(ok=False, reason='raw missing', plots=[])
    if [p['plotname'] for p in ng_plots] != [p['plotname'] for p in neo_plots]:
        return dict(ok=False, reason='plots differ',
                    ngspice=[p['plotname'] for p in ng_plots],
                    neospice=[p['plotname'] for p in neo_plots], plots=[])
    for g, n in zip(ng_plots, neo_plots):
        rec = dict(plotname=g['plotname'], labels_match=g['variables'] == n['variables'])
        if not rec['labels_match']:
            rec.update(ok=False, ngspice_labels=g['variables'][:DETAIL_LIMIT * 5],
                       neospice_labels=n['variables'][:DETAIL_LIMIT * 5])
        elif g['vectors'] is None or n['vectors'] is None:
            rec.update(ok=False, reason='incomplete plot')
        elif g['plotname'].lower().startswith('transient') and len(g['variables']) == 1:
            # A deck with no analog node writes only the time vector, which
            # compare_transient has no signal to judge: the times must be equal.
            gt, nt = g['vectors'][0], n['vectors'][0]
            same = gt == nt
            rec.update(ok=same, worst_signal=None if same else 'time',
                       worst_error=0.0 if same else math.inf, points=len(gt), signals=[])
        elif g['plotname'].lower().startswith('transient'):
            c = compare_transient(_transient_of(g), _transient_of(n))
            worst = sorted(c['signals'], key=lambda s: -s['max_normalized_error'])[:DETAIL_LIMIT]
            rec.update(ok=c['passed'], worst_signal=c['worst_signal'],
                       worst_error=c['worst_error'], points=c['points'], signals=worst)
        else:
            gv = {k: v[0] for k, v in zip(g['keys'], g['vectors'])}
            nv = {k: v[0] for k, v in zip(n['keys'], n['vectors'])}
            c = cdr.compare_analog(g['variables'], gv, n['variables'], nv)
            rec.update(ok=c['ok'], failures=c['failures'])
        res['plots'].append(rec)
        res['ok'] = res['ok'] and rec['ok']
    return res


# --------------------------------------------------------------------- events

def _entry_view(e):
    return dict(step=eh.hexd(e.step), op=e.op, val=e.val, **({'drv': e.drv} if e.drv else {}))


def _parent_pair(ga, gb, a, b):
    """The first parents of a and b of the same kind and node/instance."""
    for pa in a['parents']:
        x = ga[pa]
        for pb in b['parents']:
            y = gb[pb]
            if x['kind'] == y['kind'] and x.get('node') == y.get('node') and \
                    x.get('inst') == y.get('inst'):
                return pa, pb
    return None


def _same_hop(a, b):
    """None when two cause-graph nodes agree in everything but time, else why."""
    if a['kind'] != b['kind']:
        return f"cause kinds differ ({a['kind']} / {b['kind']})"
    for key in ('node', 'inst', 'val', 'call', 'root'):
        if a.get(key) != b.get(key):
            return f'{a["kind"]} {key} differs ({a.get(key)!r} / {b.get(key)!r})'
    if a['kind'] == 'post_output':
        da, db = a.get('delay'), b.get('delay')
        if (da is None) != (db is None) or (da is not None and not eh.same(da, db)):
            return (f"delay operand of {a['inst']} differs "
                    f"({eh.hexd(da) if da is not None else None} / "
                    f"{eh.hexd(db) if db is not None else None})")
    return None


class _Explainer:
    """Walks the primary cause chains of two runs in parallel (memoized)."""

    def __init__(self, an_ng, an_neo, pw):
        self.ga, self.gb = an_ng.graph, an_neo.graph
        self.steps_a = {eh.bits(t) for t in an_ng.steps}
        self.steps_b = {eh.bits(t) for t in an_neo.steps}
        self.map_ab = pw['map_ab']
        self.memo = {}

    def explain(self, ia, ib):
        path, res = [], None
        while True:
            key = (ia, ib)
            if key in self.memo:
                res = self.memo[key]
                break
            path.append(key)
            a, b = self.ga[ia], self.gb[ib]
            why = _same_hop(a, b)
            if why:
                res = dict(ok=False, reason=why)
                break
            if 'root' in a:
                res = self._root(a, b)
                break
            if eh.same(a['time'], b['time']):
                res = dict(ok=False, reason=f"{a['kind']} at equal times yet a later time differs")
                break
            nxt = _parent_pair(self.ga, self.gb, a, b)
            if nxt is None:
                who = a.get('inst') or a.get('node')
                res = dict(ok=False, reason=f"triggers of {a['kind']} {who} differ")
                break
            ia, ib = nxt
        for key in path:
            self.memo[key] = res
        return res

    def _root(self, a, b):
        kind = a['root']
        view = dict(kind=kind, inst=a.get('inst'), ngspice=eh.hexd(a['time']),
                    neospice=eh.hexd(b['time']), temp_bkpt=bool(a.get('temp_bkpt')))
        if kind not in eh.ANALOG_ROOTS:
            return dict(ok=False, reason=f'root {kind} cannot explain a time difference', root=view)
        ta, tb = a['time'], b['time']
        if eh.same(ta, tb):
            return dict(ok=False, reason='root analog times are equal', root=view)
        if eh.bits(ta) not in self.steps_a or eh.bits(tb) not in self.steps_b:
            return dict(ok=False, reason='root is not an accepted step', root=view)
        paired = self.map_ab.get(eh.bits(ta))
        if paired is None or not eh.same(paired, tb):
            return dict(ok=False, reason='root steps are not paired', root=view,
                        ngspice_pair=eh.hexd(paired) if paired is not None else None)
        view['ulp'] = eh.ulp_distance(ta, tb)
        return dict(ok=True, root=view)


def _delay_operands(chain):
    return [eh.hexd(x['delay']) for x in chain if x['kind'] == 'post_output'
            and x.get('delay') is not None]


def compare_tran_events(ng_trace, neo_trace, init_time, uic, ng_history=None):
    """Event comparison of the `tran` analyses of two traces (both with
    save = true). Returns dict(exact, step_difference_ok, reasons, ...)."""
    an_a = eh.analyze(ng_trace, save=True, init_time=init_time, uic=uic)
    an_b = eh.analyze(neo_trace, save=True, init_time=init_time, uic=uic)
    pw = eh.pairwise(an_a.steps, an_b.steps)
    out = dict(pairwise=eh.pairwise_report(pw), reasons=[], differing_events=[],
               nodes=len(an_a.nodes))
    by_b = {n['name']: k for k, n in enumerate(an_b.nodes)}
    names_a = {(n['name'], n['type']) for n in an_a.nodes}
    names_b = {(n['name'], n['type']) for n in an_b.nodes}
    out['node_order_matches'] = [n['name'] for n in an_a.nodes] == [n['name'] for n in an_b.nodes]
    if names_a != names_b:
        out['reasons'].append('event nodes differ')
        out.update(exact=False, step_difference_ok=False,
                   missing=sorted(n for n, _ in names_a - names_b)[:DETAIL_LIMIT],
                   extra=sorted(n for n, _ in names_b - names_a)[:DETAIL_LIMIT])
        return out, an_a, an_b
    # Nodes paired by name, in ngspice's node order.
    nodes = [(hdr, an_a.retained[k], an_a.full[k], an_b.retained[by_b[hdr['name']]],
              an_b.full[by_b[hdr['name']]]) for k, hdr in enumerate(an_a.nodes)]
    # Exact: retained lists (save = true), every accepted evaluation, order.
    exact = True
    first = None
    for hdr, ra, _, rb, _ in nodes:
        if [e.key() for e in ra] != [e.key() for e in rb]:
            exact = False
            if first is None:
                k = next((i for i, (x, y) in enumerate(zip(ra, rb)) if x.key() != y.key()),
                         min(len(ra), len(rb)))
                first = dict(node=hdr['name'], index=k,
                             ngspice=_entry_view(ra[k]) if k < len(ra) else None,
                             neospice=_entry_view(rb[k]) if k < len(rb) else None)
    full_equal = all([e.key() for e in fa] == [e.key() for e in fb]
                     for _, _, fa, _, fb in nodes)
    order_a = [(an_a.node_names[i], eh.bits(e.step), e.val) for _, i, e in an_a.order]
    order_b = [(an_b.node_names[i], eh.bits(e.step), e.val) for _, i, e in an_b.order]
    out['order_matches'] = order_a == order_b
    # The posting event of every accepted entry pair: same instance, value and
    # delay operand (D9; also required of an exact match, since a delay
    # operand can differ where the sum rounds to the same time).
    delay_diffs = []
    for hdr, _, fa, _, fb in nodes:
        for k, (x, y) in enumerate(zip(fa, fb)):
            na, nb = an_a.graph[x.cause], an_b.graph[y.cause]
            pa = an_a.graph[na['parents'][0]] if na['parents'] else None
            pb = an_b.graph[nb['parents'][0]] if nb['parents'] else None
            if pa is not None and pb is not None and pa['kind'] == pb['kind'] == 'post_output':
                why = _same_hop(pa, pb)
                if why:
                    delay_diffs.append(f"{hdr['name']}[{k}]: {why}")
    out['delay_operands_match'] = not delay_diffs
    exact = exact and full_equal and out['order_matches'] and not delay_diffs
    out['first_difference'] = first
    if ng_history is not None:
        last = []
        for hdr, _, _, rb, _ in nodes:
            g = next((n for n in ng_history['nodes'] if n['name'] == hdr['name']), None)
            ge = g['entries'][-1] if g and g['entries'] else None
            be = rb[-1] if rb else None
            if (ge is None) != (be is None) or (ge is not None and (
                    not eh.same(eh.dbl(ge['step']), be.step) or ge['op'] != be.op
                    or ge['val'] != be.val or ge.get('drv') != be.drv)):
                last.append(dict(node=hdr['name'], ngspice=ge,
                                 neospice=_entry_view(be) if be else None))
        out['last_entries_match'] = not last
        out['last_entries_differing'] = last[:DETAIL_LIMIT]
        exact = exact and not last
    out['exact'] = exact
    if exact:
        out['step_difference_ok'] = False
        return out, an_a, an_b
    # Analog-step difference: same value sequences and delay operands; each
    # differing time explained by a paired analog step.
    ok = not delay_diffs
    out['reasons'] += delay_diffs
    ca, cb = eh.Causes(an_a), eh.Causes(an_b)
    ex = _Explainer(an_a, an_b, pw)
    differing = 0
    for hdr, _, fa, _, fb in nodes:
        name = hdr['name']
        if [(e.op, e.val, e.drv) for e in fa] != [(e.op, e.val, e.drv) for e in fb]:
            ok = False
            out['reasons'].append(f'value sequence of {name} differs')
            continue
        for k, (x, y) in enumerate(zip(fa, fb)):
            if eh.same(x.step, y.step):
                continue
            differing += 1
            res = ex.explain(x.cause, y.cause)
            if not res['ok']:
                ok = False
                out['reasons'].append(f"{name}[{k}]: {res['reason']}")
            if len(out['differing_events']) < DETAIL_LIMIT:
                chain_a = ca.chain(x.cause, limit=40)
                chain_b = cb.chain(y.cause, limit=40)
                out['differing_events'].append(dict(
                    node=name, index=k, val=x.val, ngspice=eh.hexd(x.step),
                    neospice=eh.hexd(y.step), ulp=eh.ulp_distance(x.step, y.step),
                    explained=res['ok'], reason=res.get('reason'), root=res.get('root'),
                    delay_operands=_delay_operands(chain_a),
                    ngspice_chain=[eh.describe(n) for n in chain_a[:12]],
                    neospice_chain=[eh.describe(n) for n in chain_b[:12]]))
    out['differing_count'] = differing
    if differing == 0 and ok:
        ok = False
        out['reasons'].append('no event time differs, yet the histories or their order differ')
    out['reasons'] = out['reasons'][:DETAIL_LIMIT]
    out['step_difference_ok'] = ok
    return out, an_a, an_b


def self_consistency(neo_trace, neo_events, init_time, uic):
    """The neospice EventResult (and its trace's own history record) against
    reconstruct(neospice trace, save=True): list of differences."""
    rec = eh.reconstruct(neo_trace, save=True, init_time=init_time, uic=uic)
    diffs = []
    tran = histories(neo_events or []).get('tran')
    if tran is None:
        diffs.append('neospice --events has no tran record')
    else:
        diffs += ['EventResult: ' + d for d in eh.history_equal(tran, rec)]
    own = eh.history_record(neo_trace)
    if own is not None:
        diffs += ['trace history: ' + d for d in eh.history_equal(own, rec)]
    return diffs[:DETAIL_LIMIT]


# ------------------------------------------------------ real_to_v gain defect

RTV_GAIN_DOCUMENT = 'docs/evidence/mixed-signal/phase6-defects/README.md'
RTV_GAIN_RULE = ('real_to_v multiplies only the interpolation term by gain '
                 '(xspice/icm/xtraevt/real_to_v/cfunc.mod:47-48); neospice scales the '
                 'whole ramp value, as the end branches do (cfunc.mod:43-45)')


def _deck_lines(text):
    """Logical lines of a deck: continuation lines joined, the title line and
    comment lines dropped, end-of-line comments cut, lower case."""
    if isinstance(text, bytes):
        text = text.decode('utf-8', 'replace')
    lines = []
    for raw in text.splitlines():
        if raw.startswith('+') and lines:
            lines[-1] += ' ' + raw[1:]
        else:
            lines.append(raw)
    out = []
    for k, line in enumerate(lines):
        if k == 0 or line.lstrip().startswith('*'):
            continue
        out.append(re.split(r';|\s\$\s', line, maxsplit=1)[0].lower())
    return out


def inp_evaluate(text):
    """INPevaluate (spicelib/parser/inpeval.c:14-202), with which XSPICE reads
    a real parameter (xspice/mif/mifgetvalue.c:320-322): the same mantissa,
    exponent and `pow` so that the double is ngspice's bit for bit. None when
    the text is not a number."""
    m = re.fullmatch(r'([+-]?)(\d*)(?:\.(\d*))?(?:[eEdD]([+-]?)(\d*))?([a-zA-Z]*)', text.strip())
    if not m or not (m.group(2) or m.group(3)):
        return None
    sign = -1 if m.group(1) == '-' else 1
    mantis, expo1, expo2 = 0.0, 0, 0
    for c in m.group(2):
        mantis = 10 * mantis + int(c)
    for c in m.group(3) or '':
        mantis = 10 * mantis + int(c)
        expo1 -= 1
    if m.group(4) is not None and m.group(5) is not None:
        for c in m.group(5):
            expo2 = 10 * expo2 + int(c)
    expsgn = -1 if m.group(4) == '-' else 1
    suffix = m.group(6).lower()
    if not m.group(3) and m.group(4) is None and not suffix and '.' not in text:
        return float(mantis * sign)              # inpeval.c:73-80
    scale = {'t': 12, 'g': 9, 'k': 3, 'u': -6, 'n': -9, 'p': -12, 'f': -15, 'a': -18}
    if suffix[:1] in scale:
        expo1 += scale[suffix[:1]]
    elif suffix[:1] == 'm':
        if suffix[1:3] == 'eg':
            expo1 += 6
        elif suffix[1:3] == 'il':
            expo1 -= 6
            mantis *= 25.4
        else:
            expo1 -= 3
    return sign * mantis * math.pow(10.0, float(expo1 + expsgn * expo2))


def real_to_v_instances(deck):
    """Top-level `real_to_v` instances of a deck: name -> dict(node (the real
    input), gain, transition_time), with the ifspec defaults gain 1.0 and
    transition_time 1e-9 (real_to_v/ifspec.ifs:23-26). Only the plain form
    `aNAME in out MODEL` is read; any other A card is left out, and a call of
    an instance left out is never explained by the rule."""
    lines = _deck_lines(deck)
    models = {}
    for line in lines:
        toks = line.replace('(', ' ').replace(')', ' ').split()
        if len(toks) >= 3 and toks[0] == '.model' and toks[2] == 'real_to_v':
            par = {}
            for key, default in (('gain', 1.0), ('transition_time', 1e-9)):
                m = re.search(r'(?<![\w])' + key + r'\s*=\s*([^\s,()]+)', line)
                par[key] = inp_evaluate(m.group(1)) if m else default
            if None not in par.values():         # an expression: not read
                models[toks[1]] = par
    out = {}
    for line in lines:
        toks = line.split()
        if len(toks) == 4 and toks[0].startswith('a') and toks[3] in models and \
                not any(c in line for c in '%[]{}'):
            out[toks[0]] = dict(models[toks[3]], node=toks[1])
    return out


def rtv_ngspice(v0, v1, time, t0, t1, gain):
    """real_to_v/cfunc.mod:47-48 as ngspice 47 computes it."""
    return v0 + (v1 - v0) * (time - t0) / (t1 - t0) * gain


def rtv_neospice(v0, v1, time, t0, t1, gain):
    """The ramp value times gain (neo:src/event/models/xtraevt/real_to_v.cpp)."""
    return (v0 + (v1 - v0) * (time - t0) / (t1 - t0)) * gain


def replay_real_to_v(trace, inst, node, gain, tt, ramp):
    """Replay the event state of one real_to_v instance through a trace and
    predict the output of each of its ANALOG calls with `ramp` for the
    interpolation branch (real_to_v/cfunc.mod:18-69).

    State (TS, VS blocks): INIT sets t = (-2, -1) and v = (in, in); a TRAN
    EVENT call of an initialized instance first copies the newest block
    (evt/evtload.c:171-176, evtload.c:329-370); `accept` keeps only the newest
    block (evt/evtaccept.c), `backup` drops the blocks stepped after its time
    (evt/evtbackup.c:221-291). The input of an EVENT call is the last value of
    the real input node: the `node_eval` value of that node, or the `ev_in` of
    the instance's last ANALOG call.

    Returns dict(ok, calls, differing, first_unexplained): `calls` the ANALOG
    calls checked, `differing` those whose recorded output differs from what
    the other formula gives (the defect visible), `ok` when every recorded
    output is the prediction bit for bit."""
    other = rtv_neospice if ramp is rtv_ngspice else rtv_ngspice
    states, cur_in = [], None
    calls = differing = 0
    for r in trace:
        k = r['r']
        if k == 'node_eval' and r.get('name') == node:
            try:
                cur_in = eh.dbl(r['val'])
            except (TypeError, ValueError):
                return dict(ok=False, calls=calls, differing=differing,
                            first_unexplained=dict(n=r.get('n'), why='input node is not real'))
        elif k == 'accept':
            states = states[-1:]
        elif k == 'backup':
            t = eh.dbl(r['time'])
            while len(states) > 1 and states[-1]['step'] > t:
                states.pop()
        elif k == 'inst_call' and r.get('inst') == inst:
            time = eh.dbl(r['time'])
            if r.get('init'):
                states = [dict(step=time, t0=-2.0, t1=-1.0, v0=cur_in, v1=cur_in)]
                continue
            if not states:
                return dict(ok=False, calls=calls, differing=differing,
                            first_unexplained=dict(n=r.get('n'), why='call before INIT'))
            if r.get('anal') == 'TRAN':
                states.append(dict(states[-1], step=time))
            if time == 0.0:
                continue
            s = states[-1]
            if cur_in is None:
                return dict(ok=False, calls=calls, differing=differing,
                            first_unexplained=dict(n=r.get('n'), why='input unknown'))
            if time >= s['t1']:
                s['v0'] = s['v1']
            else:
                s['v0'] = s['v0'] + (s['v1'] - s['v0']) * (time - s['t0']) / (s['t1'] - s['t0'])
            s.update(v1=cur_in, t0=time, t1=time + tt)
        elif k == 'analog_call' and r.get('inst') == inst:
            if not states or len(r.get('ev_in') or []) != 1 or len(r.get('out') or []) != 1:
                return dict(ok=False, calls=calls, differing=differing,
                            first_unexplained=dict(n=r.get('n'), why='not a real_to_v call'))
            cur_in = eh.dbl(r['ev_in'][0])
            time = eh.dbl(r['time'])
            s = states[-1]
            alt = None
            if time == 0.0:
                want = cur_in * gain
                s['v0'] = s['v1'] = cur_in
            elif time <= s['t0']:
                want = s['v0'] * gain
            elif time >= s['t1']:
                want = s['v1'] * gain
            else:
                want = ramp(s['v0'], s['v1'], time, s['t0'], s['t1'], gain)
                alt = other(s['v0'], s['v1'], time, s['t0'], s['t1'], gain)
            calls += 1
            got = eh.dbl(r['out'][0])
            if not eh.same(got, want):
                return dict(ok=False, calls=calls, differing=differing,
                            first_unexplained=dict(n=r.get('n'), time=r['time'],
                                                   recorded=r['out'][0], predicted=eh.hexd(want)))
            if alt is not None and not eh.same(alt, want):
                differing += 1
    return dict(ok=True, calls=calls, differing=differing, first_unexplained=None)


def _inst_index(trace, name):
    for r in trace:
        if r['r'] == 'inst' and r.get('name') == name:
            return r.get('inst')
    return None


def real_to_v_gain(deck, ng_trace, neo_trace):
    """The `real_to_v_gain` reference-defect rule.

    It holds when (1) both traces have the same `analog_call` records, field
    for field (`n` ignored), apart from `out`; (2) every record whose `out`
    differs is a call of a real_to_v instance of the deck with gain != 1;
    (3) for each such instance, the replay of the ngspice trace with
    ngspice's ramp (rtv_ngspice) and of the neospice trace with neospice's
    (rtv_neospice) give every recorded output bit for bit; (4) at least one
    output differs. Returns dict(ok, why, instances, differing_calls)."""
    out = dict(ok=False, why=None, rule=RTV_GAIN_RULE, document=RTV_GAIN_DOCUMENT,
               instances={}, differing_calls=0)
    if not deck or not ng_trace or not neo_trace:
        out['why'] = 'no deck or trace'
        return out
    rtv = {name: p for name, p in real_to_v_instances(deck).items() if p['gain'] != 1.0}
    if not rtv:
        out['why'] = 'no real_to_v instance with gain != 1'
        return out
    ng_calls = [r for r in ng_trace if r['r'] == 'analog_call']
    neo_calls = [r for r in neo_trace if r['r'] == 'analog_call']
    if len(ng_calls) != len(neo_calls):
        out['why'] = f'analog_call counts differ ({len(ng_calls)} / {len(neo_calls)})'
        return out
    touched = set()
    for a, b in zip(ng_calls, neo_calls):
        if {k: v for k, v in a.items() if k not in ('n', 'out')} != \
                {k: v for k, v in b.items() if k not in ('n', 'out')}:
            out['why'] = f"analog_call records differ (ngspice n={a.get('n')})"
            return out
        if a.get('out') != b.get('out'):
            if a.get('name') not in rtv:
                out['why'] = f"output of {a.get('name')} differs and it is not a real_to_v " \
                             f"instance with gain != 1"
                return out
            touched.add(a['name'])
            out['differing_calls'] += 1
    if not touched:
        out['why'] = 'no real_to_v output differs'
        return out
    for name in sorted(touched):
        p = rtv[name]
        ng_inst, neo_inst = _inst_index(ng_trace, name), _inst_index(neo_trace, name)
        ng = replay_real_to_v(ng_trace, ng_inst, p['node'], p['gain'], p['transition_time'],
                              rtv_ngspice)
        neo = replay_real_to_v(neo_trace, neo_inst, p['node'], p['gain'],
                               p['transition_time'], rtv_neospice)
        out['instances'][name] = dict(gain=p['gain'], transition_time=p['transition_time'],
                                      ngspice=ng, neospice=neo)
        if ng_inst is None or neo_inst is None or not ng['ok'] or not neo['ok'] or \
                not ng['differing']:
            out['why'] = f'{name}: outputs not explained by the two ramp formulas'
            return out
    out['ok'] = True
    return out


# ------------------------------------------------------------ classification

def analysis_failure_keys(stdout, stderr):
    """compare_digital_reference.analysis_failure_keys with the transient keys."""
    lines = [d['line'] for d in rke.collect_diagnostics(stdout, stderr)['lines']]
    keys = []
    for line in lines:
        for rx, needles in TRAN_ANALYSIS_KEYS:
            m = rx.search(line)
            if m:
                k = needles(m)
                if k not in keys:
                    keys.append(k)
    if not keys and lines:
        keys.append([lines[-1].strip()])
    return keys


def classify(golden, neo, init_time=0.0, uic=None, category=None, deck=b''):
    """One status for a case (`_classify`), then the eprint text when the
    golden has one (compare_digital_reference.compare_eprint and gate_eprint,
    phase 6 plan decision D10). `deck`: the materialized deck text, read by
    the `real_to_v_gain` rule."""
    out = _classify(golden, neo, init_time, uic, category, deck)
    if golden.get('eprint_stdout') is not None and neo is not None:
        e = neo.get('eprint') or dict(stdout='', stderr='')
        out['eprint'] = cdr.compare_eprint(golden['eprint_stdout'], golden.get('eprint_stderr'),
                                           e['stdout'], e['stderr'])
        out['status'], out['reason'] = cdr.gate_eprint(out['status'], out['reason'],
                                                       out['eprint'])
    return out


def _classify(golden, neo, init_time=0.0, uic=None, category=None, deck=b''):
    """One status for a case without the eprint text.

    `golden`: load_golden(). `neo`: dict(returncode, timed_out, stdout,
    stderr, raw (bytes or None), events (records), trace (records or None)),
    or None when not run. Returns the status record (without case fields)."""
    out = dict(status=None, reason=None)
    if category == 'N/O':
        out.update(status='excluded_interface', reason='N/O interface device (no reference)')
        return out
    outcome, stage = golden_outcome(golden)
    out['ngspice'] = dict(outcome=outcome, stage=stage,
                          exit_status=golden['invocation'].get('exit_status'),
                          analyses=analyses(golden['trace']))
    if neo is None:
        out.update(status='mismatch', reason='not_run')
        return out
    neo_text = neo['stdout'] + '\n' + neo['stderr']
    unavailable = cdr.ENGINE_UNAVAILABLE in neo_text
    neo_plots = read_raw(neo['raw']) if neo['raw'] is not None else None
    neo_completed = (neo['returncode'] == 0 and bool(neo_plots) and
                     all(p['complete'] for p in neo_plots))
    if outcome == 'front_end_failure':
        ref = dict(diagnostics=rke.collect_diagnostics(golden['stdout'], golden['stderr']),
                   streams=dict(stdout=golden['stdout'], stderr=golden['stderr']))
        ok, detail = cdr.front_end_parity(
            ref, dict(neo, completed=neo_completed))
        if not ok and detail.get('ngspice_failure') == 'other' and not neo_completed and \
                neo['returncode'] not in (0, None) and detail.get('ngspice_key'):
            # A failure kind compare_front_end does not name: its key is
            # ngspice's last diagnostic line, or the error line before an
            # "Error: circuit not parsed." (compare_front_end.ngspice_failure),
            # which neospice must print, as for an unnamed analysis failure.
            ok = detail['ngspice_key'].strip().lower() in neo_text.lower()
        out.update(detail)
        out.update(status='front_end_failure_parity' if ok else 'mismatch',
                   reason=None if ok else ('neospice_completed' if neo_completed
                                           else 'front_end_message_differs'))
        return out
    if outcome == 'analysis_failure':
        keys = analysis_failure_keys(golden['stdout'], golden['stderr'])
        missing = [k for k in keys if not all(n.lower() in neo_text.lower() for n in k)]
        ok = (not neo_completed and neo['returncode'] not in (0, None) and not missing
              and not unavailable)
        out['missing_messages'] = missing
        out.update(status='analysis_failure_parity' if ok else 'mismatch',
                   reason=None if ok else ('event_simulation_unavailable' if unavailable else
                                           'neospice_completed' if neo_completed
                                           else 'analysis_message_differs'))
        return out
    if not neo_completed:
        out.update(status='mismatch',
                   reason='event_simulation_unavailable' if unavailable else
                   'timeout' if neo.get('timed_out') else 'neospice_failed')
        return out
    analog = compare_analog(read_raw(golden['raw']), neo_plots)
    out['analog'] = analog
    ng_hist = histories(golden['trace'])
    reasons = []
    exact = analog['ok']
    step_ok = True
    events = {}
    if 'dcop' in ng_hist:
        neo_dcop = histories(neo['events'] or []).get('dcop')
        ev = cdr.compare_events(ng_hist['dcop'], neo_dcop) if neo_dcop is not None else \
            dict(ok=False, reason='neospice --events has no dcop record')
        events['dcop'] = ev
        if not ev['ok']:
            exact = step_ok = False
            reasons.append('dcop_events')
    if 'tran' in analyses(golden['trace']):
        if neo.get('trace') is None or 'tran' not in analyses(neo['trace']):
            exact = step_ok = False
            reasons.append('no_event_trace')
        else:
            sc = self_consistency(neo['trace'], neo['events'], init_time, uic)
            if sc:
                exact = step_ok = False
                reasons.append('event_result_differs_from_trace')
                events['self_consistency'] = sc
            tran, _, _ = compare_tran_events(golden['trace'], neo['trace'], init_time, uic,
                                             ng_hist.get('tran'))
            events['tran'] = tran
            if not tran['exact']:
                exact = False
                if not tran['step_difference_ok']:
                    step_ok = False
                    reasons.append('events')
    out['events'] = events
    if exact:
        out['status'] = 'exact_match'
        return out
    if step_ok and 'tran' in events and not events['tran']['exact']:
        out['status'] = 'analog_step_difference'
        return out
    if not analog['ok']:
        reasons.insert(0, 'analog')
    if reasons == ['analog'] and deck:
        rtv = real_to_v_gain(deck, golden['trace'], neo.get('trace'))
        out['real_to_v_gain'] = rtv
        if rtv['ok']:
            out.update(status='reference_defect', reason='real_to_v_gain', evidence=rtv)
            return out
    dhi = cdr.literal_dhi_nodes(ng_hist.get('tran') or ng_hist.get('dcop'))
    neo_hist = histories(neo['events'] or [])
    if dhi and not cdr.literal_dhi_nodes(neo_hist.get('tran') or neo_hist.get('dcop')):
        out.update(status='reference_defect', reason='plain_gate_dhi',
                   evidence=dict(rule='plain-gate $d_hi copied literally by ngspice 47 '
                                      '(udevices.c:2562-2567,3982-3998,4072-4085)',
                                 document='docs/evidence/mixed-signal/d_hi-defect.md',
                                 ngspice_literal_nodes=dhi, reasons=reasons))
        return out
    out.update(status='mismatch', reason='+'.join(reasons) or 'unclassified')
    return out


# ------------------------------------------------------------------- running

def run_neospice(deck_text, invocation, cli, timeout, keep=None, name='case', data_files=(),
                 eprint=None):
    """Run neospice on a deck in a fresh directory; the `neo` dict of classify.
    `data_files` ((source, relative) pairs) are copied beside `in.cir`; with
    `eprint` (node names) a second run adds `--eprint` and its output is
    `neo['eprint']` (phase 6 plan decisions D9, D10)."""
    work = Path(tempfile.mkdtemp(prefix='tranref-'))
    try:
        (work / 'in.cir').write_bytes(deck_text)
        cdr.copy_data_files(data_files, work)
        spiceinit = invocation.get('spiceinit')
        lines = [ln for ln in (spiceinit or '').splitlines()
                 if ln.strip() and not ln.lstrip().startswith(('*', '#'))]
        cmd, raw_name = cdr.neospice_command(cli, invocation['args'], spiceinit=lines)
        cmd += ['--event-trace', 'trace.jsonl']
        try:
            proc = subprocess.run(cmd, cwd=work, capture_output=True, timeout=timeout,
                                  stdin=subprocess.DEVNULL)
            rc, timed_out = proc.returncode, False
            stdout = proc.stdout.decode('utf-8', 'replace')
            stderr = proc.stderr.decode('utf-8', 'replace')
        except subprocess.TimeoutExpired:
            rc, timed_out, stdout, stderr = None, True, '', 'timeout'
        raw = (work / raw_name).read_bytes() if (work / raw_name).exists() else None
        events = eh.read_trace(work / 'events.json') if (work / 'events.json').exists() else []
        trace = eh.read_trace(work / 'trace.jsonl') if (work / 'trace.jsonl').exists() else None
        ep = None
        if eprint:
            try:
                proc = subprocess.run(cdr.eprint_command(cmd, eprint), cwd=work,
                                      capture_output=True, timeout=timeout,
                                      stdin=subprocess.DEVNULL)
                ep = dict(returncode=proc.returncode,
                          stdout=proc.stdout.decode('utf-8', 'replace'),
                          stderr=proc.stderr.decode('utf-8', 'replace'))
            except subprocess.TimeoutExpired:
                ep = dict(returncode=None, stdout='', stderr='timeout')
        if keep:
            shutil.copytree(work, Path(keep) / name.replace('/', '__'), dirs_exist_ok=True)
        return dict(returncode=rc, timed_out=timed_out, stdout=stdout, stderr=stderr,
                    raw=raw, events=events, trace=trace, command=cmd[1:], eprint=ep)
    finally:
        shutil.rmtree(work, ignore_errors=True)


def compare_case(case, cli, timeout, corpus, keep=None):
    golden = load_golden(case)
    deck = materialize(case, corpus)
    rec = dict(id=case['id'], set=case['set'], deck=str(case['deck']))
    want = golden['invocation'].get('deck_sha256')
    if want and golden_deck_sha256(case) != want:
        rec.update(status='mismatch', reason='deck_differs_from_golden_run',
                   ngspice=dict(deck_sha256=want))
        return rec
    tstart, uic_card = tran_card(deck)
    entry = case.get('entry') or {}
    try:
        data_files = cdr.data_file_pairs(entry.get('data_files'),
                                         Path(case['deck']).resolve().parent)
        neo = run_neospice(deck, golden['invocation'], cli, timeout, keep, case['id'],
                           data_files=data_files,
                           eprint=entry.get('eprint') if golden.get('eprint_stdout')
                           is not None else None)
    except ValueError as exc:            # an invocation neospice cannot reproduce
        rec.update(status='mismatch', reason=f'invocation: {exc}')
        return rec
    res = classify(golden, neo, init_time=tstart, uic=None if not uic_card else True,
                   deck=deck)
    rec.update(status=res.pop('status'), reason=res.pop('reason'))
    rec['neospice'] = dict(returncode=neo['returncode'], timed_out=neo['timed_out'],
                           stderr_tail=neo['stderr'][-400:])
    rec.update(res)
    return rec


def jsonable(obj):
    """Strict JSON: non-finite floats become strings, tuples lists."""
    if isinstance(obj, float):
        return obj if math.isfinite(obj) else str(obj)
    if isinstance(obj, dict):
        return {str(k): jsonable(v) for k, v in obj.items()}
    if isinstance(obj, (list, tuple)):
        return [jsonable(v) for v in obj]
    return obj


def summarize(records):
    by_status = Counter(r['status'] for r in records)
    by_set = Counter((r['set'], r['status']) for r in records)
    reasons = Counter(r['reason'] for r in records if r['status'] == 'mismatch')
    return dict(cases=len(records), counts={s: by_status.get(s, 0) for s in STATUSES},
                by_set={f'{a}/{s}': n for (a, s), n in sorted(by_set.items())},
                mismatch_reasons=dict(sorted(reasons.items(), key=lambda kv: str(kv[0]))),
                analog_step_differences=[r['id'] for r in records
                                         if r['status'] == 'analog_step_difference'])


def table(records):
    """A Markdown summary table: one row per case."""
    rows = ['| Case | Status | Reason | Analog | First differing step | Max ULP |',
            '|---|---|---|---|---:|---:|']
    for r in records:
        tran = (r.get('events') or {}).get('tran') or {}
        pw = tran.get('pairwise') or {}
        analog = r.get('analog') or {}
        rows.append('| {} | {} | {} | {} | {} | {} |'.format(
            r['id'], r['status'], r.get('reason') or '',
            '' if not analog else ('ok' if analog.get('ok') else 'differs'),
            '' if pw.get('first_differing_index') is None else pw['first_differing_index'],
            pw.get('max_ulp', '')))
    return '\n'.join(rows)


def _one(args):
    case, cli, timeout, corpus, keep = args
    try:
        return compare_case(case, cli, timeout, corpus, keep)
    except Exception as exc:          # a tool failure is reported, never hidden
        return dict(id=case['id'], set=case['set'], status='mismatch',
                    reason=f'tool_error: {type(exc).__name__}: {exc}')


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--cli', type=Path, default=ROOT / 'build/neospice')
    ap.add_argument('--corpus', type=Path, default=Path(os.environ.get(
        'KICAD_MODELS', ROOT.parents[2] / 'third_party/KiCad-Spice-Library/Models'
        if (ROOT.parents[2] / 'third_party').exists() else ROOT / 'third_party/KiCad-Spice-Library/Models')))
    ap.add_argument('--set', action='append', choices=SETS, help='case set (repeatable); '
                    'default: tran_reference and tran')
    ap.add_argument('--dir', action='append', default=[], type=Path,
                    help='extra set directory: decks with goldens in <dir>/goldens and an '
                         'optional deck list (data_files, eprint); repeatable')
    ap.add_argument('--case', action='append', default=[], help='case id (set/stem or stem)')
    ap.add_argument('--subset', type=Path, help='file of case ids, one per line (a ctest list)')
    ap.add_argument('--jobs', '-j', type=int, default=6)
    ap.add_argument('--timeout', type=float, default=cdr.DEFAULT_TIMEOUT)
    ap.add_argument('--out', type=Path, help='per-case JSONL')
    ap.add_argument('--summary', type=Path, help='summary JSON')
    ap.add_argument('--reports', type=Path, help='directory for one JSON report per case')
    ap.add_argument('--table', type=Path, help='Markdown summary table')
    ap.add_argument('--keep', type=Path, help='copy each run directory here')
    args = ap.parse_args(argv)
    cli = args.cli.resolve()
    if not cli.exists():
        ap.error(f'no neospice binary at {cli}')
    cases = discover(tuple(args.set or (() if args.dir else DEFAULT_SETS))) + \
        discover_dirs(args.dir)
    wanted = list(args.case)
    if args.subset:
        wanted += [ln.split('#', 1)[0].strip() for ln in args.subset.read_text().splitlines()
                   if ln.split('#', 1)[0].strip()]
    if wanted:
        chosen = [c for c in cases if c['id'] in wanted or c['stem'] in wanted]
        known = {c['id'] for c in chosen} | {c['stem'] for c in chosen}
        unknown = [w for w in wanted if w not in known]
        if unknown:
            ap.error(f'unknown case(s): {unknown[:5]}')
        cases = chosen
    jobs = [(c, cli, args.timeout, args.corpus, args.keep) for c in cases]
    with ProcessPoolExecutor(max_workers=max(1, args.jobs)) as pool:
        records = [jsonable(r) for r in pool.map(_one, jobs)]
    summary = summarize(records)
    print(table(records))
    print(json.dumps(summary, indent=1))
    if args.reports:
        args.reports.mkdir(parents=True, exist_ok=True)
        for rec in records:
            (args.reports / (rec['id'].replace('/', '__') + '.json')).write_text(
                json.dumps(rec, indent=1, allow_nan=False, default=str) + '\n')
    if args.out:
        with open(args.out, 'w') as fh:
            for rec in records:
                fh.write(json.dumps(rec, sort_keys=True, allow_nan=False, default=str) + '\n')
    if args.summary:
        args.summary.write_text(json.dumps(summary, indent=1) + '\n')
    if args.table:
        args.table.write_text(table(records) + '\n')
    return 1 if summary['counts']['mismatch'] else 0


if __name__ == '__main__':
    sys.exit(main())
