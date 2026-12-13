#!/usr/bin/env python3
"""Mixed-signal `.dc`, AC and noise comparison (phase 6 task 6.5): neospice
against the ngspice 47 goldens of the analysis fixtures.

Cases: every set directory with a deck list (`decks.ndjson`, or the older
`decks.jsonl`; JSON lines with `id`, `deck`, optional `args`, `spiceinit`,
`warm`, `eprint`, `data_files`) and goldens in `<set>/goldens/`, made by
tools/check_trace_build.py (`--traces` and `--text-goldens` both pointing
there): `analyses/{dc,ac,noise,order,eprint,defects}` and the derived sets
`dc_reference`, `ac_reference`, `noise_reference` under
tests/circuits/mixed_signal, or any directory given with `--dir`. Each deck is
materialized as the golden run had it (`__KICAD_MODELS_ROOT__`,
`__DECK_DIR__`; the result must hash to the golden's `deck_sha256`), written
to a fresh directory as `in.cir` with its data files at their relative paths
(plan decision D9) and the golden's `.spiceinit`, and run as

    neospice in.cir -D ngbehavior=psa -o op.raw --events events.json --event-trace trace.jsonl

(`compare_digital_reference.neospice_command`). A case with an `eprint`
golden runs a second time with `--eprint NODE,NODE...` (plan decision U1).

Goldens per case (stem = the case id): `<stem>.trace.jsonl.gz`, `.raw`,
`.stdout`, `.stderr`, `.invocation.json` (the cold run); `<stem>.warm.trace.
jsonl.gz`, `.warm.raw` (the warm run, decision D3: a `tran 1n 2n` first in the
same process); `<stem>.eprint.stdout`, `.eprint.stderr` (decision D10).

The oracle (decision D3)
------------------------
The analyses of a trace are cut at its `analysis` records
(`event_history.sections`). The warm trace starts with the `tran` of its
control block; the next analyses, as many as the cold run has, must carry the
cold run's names, and everything after them (the batch rerun of a deck with
an `.op`/`.print`/... card, frontend/dotcards.c:93-163, main.c:1577-1583) is
ignored. The warm golden is *valid* when every `hybrids` record of those
analyses (`tran` analyses excepted, where the early stop is ngspice's
time-step rejection) has `called == num_hybrids`. With a valid warm golden the
event histories are compared with the warm ones, and each raw plot with the
warm raw's plot where the warm raw has it (warm.raw holds every plot of the
deck's own analyses in run order, check_trace_build.WARM_BLOCK; a raw with
fewer plots is aligned with the end of the cold list). Every other plot is compared with the cold raw. A cold plot whose
analysis has a truncated `hybrids` record has no trustworthy oracle: it is
reported as `unverified` (and only matters when neospice differs from it).

Events (exact, steps as doubles bit for bit, `n` ignored):
* `dc`: the history replayed from the trace with the sweep point that saved
  each entry (`event_history.dc_replay`, checked against the trace's own
  `history "dc"` record) gives the defect-free oracle: each entry's step
  becomes the sweep value of its point (the raw scale vector, which CKTdump
  writes from CKTtime, dctrcurv.c:369-378,425; for a point the raw does not
  hold, the next `dc_point.ckt_time`). Decision D4: neospice labels every
  entry with that value.
* `dcop`, `ac`, `noise`: the trace's history record (op = true, step 0).
* `tran` (an `eprint` case over a transient deck):
  `compare_transient_reference.compare_tran_events`, exact only.
neospice's records are the `--events` lines, one per analysis in run order;
the `history` records of its own trace, when present, must equal them.

Analog (ports of tests/framework/comparator.cpp, default
`Tolerance{1e-3, 1e-9}`, comparator.hpp:11-14): plot names and column labels
in order; a DC sweep plot as compare_dc_sweep (comparator.cpp:246-312: the
same point count, coordinates within 64 eps of the range, every column of
every point within compare_dc's relative error, comparator.cpp:188-244); an
`Operating Point` or `Integrated Noise` plot as compare_dc; an AC plot as
compare_ac (comparator.cpp:593-656: the same frequency grid, complex relative
error); a noise density plot as compare_noise (comparator.cpp:658-726, both in
V/sqrt(Hz) in the raw); a transient plot as compare_transient. There is no
tolerance path for event behaviour: a difference at a point whose analog input
sits within 1e-9 relative of an `adc_bridge` threshold is a mismatch like any
other.

AC and noise (decision D5): the `analog_call` records of each frequency of the
reference trace (`event_history.frequency_blocks`) must be identical, else the
case is `excluded_interface`, reason `frequency_dependent_hybrid`.

`eprint` (decision D10): the stdout span from `\\n**** Results Data ****`
through the `\\n\\n` after the statistics, byte for byte; when ngspice printed
no span, its `ERROR - ` lines on stderr must appear on neospice's stderr and
neospice prints no span. An `eprint` golden is a cold run, so in a
`reference_defect` case its difference is reported, not gated.

Statuses (design section 5; phase 3 minus `analog_step_difference`):

  exact_match               ngspice 47 completed; neospice completed; every
                            event history equals the oracle, every plot is
                            within tolerance, cold and warm agree, eprint text
                            equal.
  reference_defect          neospice equals the defect-free oracle where the
                            reference shows a proven ngspice 47 defect
                            (docs/evidence/mixed-signal/phase6-defects/):
                            `hybrid_truncation` (D3: cold differs from a valid
                            warm golden, the cold run has truncated `hybrids`
                            records), `res_sweep_label` (D4: the differing
                            ngspice labels of a resistance sweep all equal the
                            swept resistor's model `tce`), `optran_label` (D4:
                            each differing label equals the `dc_evtop.step` of
                            a point that fell back to OPtran, which differs
                            from its `dc_point.step`), `unchecked_ac_op` (U3:
                            ngspice exits 0 with the alternation warning after
                            a failed AC or noise event OP, neospice fails with
                            `AC operating point failed` / `NOISE operating
                            point failed`), `real_to_v_gain` (only the plots
                            differ, and the traces' `analog_call` records
                            differ only in the output of real_to_v instances
                            with gain != 1, each replayed bit for bit with
                            ngspice 47's ramp, gain on the interpolation term
                            only, real_to_v/cfunc.mod:47-48, and with
                            neospice's, the ramp value times gain:
                            compare_transient_reference.real_to_v_gain).
                            Several reasons join with `+`.
  excluded_interface        `frequency_dependent_hybrid` (D5); and
                            `hertz_operating_point`: the reference re-runs
                            EVTop inside the frequency loop (a `hertz`-
                            dependent circuit, acan.c:239-276) and neospice
                            refuses `hertz` ("uses hertz in its expression",
                            D5).
  front_end_failure_parity  ngspice 47 stopped before any analysis and
                            neospice fails with the same failure
                            (compare_transient_reference rules).
  analysis_failure_parity   ngspice 47 failed in the analysis (non-zero exit,
                            or a history `rc`, the U3 case aside) and neospice
                            fails too, printing each key message, with the
                            same partial plot (point count and values) and,
                            when neospice reports them, the same event
                            histories.
  mismatch                  anything else; `reason` says what differed.

`--self` compares each golden with the neospice side a defect-free run would
give (`oracle_neospice`: the oracle histories, the cold raw with the warm
plots, the cold run's output), without running neospice: a check of the
goldens and of the tool. A golden whose cold run shows a defect then reports
`reference_defect`.

Usage:
  tools/compare_analysis_reference.py --cli build/neospice [--set dc] [--dir DIR]
      [--case ID] [--subset FILE] [--jobs 6] [--reports DIR] [--out results.jsonl]
      [--summary summary.json] [--table table.md] [--self]
"""
import argparse
from collections import Counter
from concurrent.futures import ProcessPoolExecutor
import cmath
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

sys.path.insert(0, str(Path(__file__).resolve().parent))
import compare_digital_reference as cdr  # noqa: E402
import compare_transient_reference as ctr  # noqa: E402
import event_history as eh  # noqa: E402
import run_kicad_experiment as rke  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
MS = ROOT / 'tests' / 'circuits' / 'mixed_signal'
SET_DIRS = {
    'dc': MS / 'analyses' / 'dc',
    'ac': MS / 'analyses' / 'ac',
    'noise': MS / 'analyses' / 'noise',
    'order': MS / 'analyses' / 'order',
    'eprint': MS / 'analyses' / 'eprint',
    'defects': MS / 'analyses' / 'defects',
    'dc_reference': MS / 'dc_reference',
    'ac_reference': MS / 'ac_reference',
    'noise_reference': MS / 'noise_reference',
}
DEFAULT_SETS = ('dc', 'ac', 'noise', 'order', 'eprint', 'defects')
DECK_LISTS = ('decks.ndjson', 'decks.jsonl')
STATUSES = ('exact_match', 'reference_defect', 'excluded_interface',
            'front_end_failure_parity', 'analysis_failure_parity', 'mismatch')
REL_TOL, ABS_TOL = 1e-3, 1e-9      # tests/framework/comparator.hpp:11-14
DBL_EPS = 2.220446049250313e-16
DETAIL_LIMIT = 20
ALTERNATION_WARNING = 'Too many analog/event-driven solution alternations'
HERTZ_REFUSAL = 'uses hertz in its expression'
SMALL_SIGNAL_FAILURE = {'ac': 'AC operating point failed',
                        'noise': 'NOISE operating point failed'}


# --------------------------------------------------------------------- cases

def safe_id(text):
    """tools/check_trace_build.py safe_id: the golden file stem of a case id."""
    return re.sub(r'[^A-Za-z0-9_.-]+', '_', text)


def deck_list(directory):
    for name in DECK_LISTS:
        p = Path(directory) / name
        if p.is_file():
            return p
    return None


def _resolve_deck(path, directory):
    p = Path(path)
    if p.is_absolute():
        return p
    for base in (ROOT, Path(directory)):
        if (base / p).exists():
            return base / p
    return ROOT / p


def discover(sets=DEFAULT_SETS, dirs=()):
    """Case dicts (id, set, stem, deck, goldens, entry) of the chosen sets and
    extra directories, in deck-list order. Cases without goldens are left out."""
    chosen = [(s, SET_DIRS[s]) for s in sets] + [(Path(d).name, Path(d)) for d in dirs]
    cases = []
    for name, directory in chosen:
        lst = deck_list(directory)
        if lst is None:
            continue
        gdir = Path(directory) / 'goldens'
        for line in lst.read_text().splitlines():
            if not line.strip():
                continue
            entry = json.loads(line)
            stem = safe_id(entry['id'])
            if not (gdir / f'{stem}.invocation.json').exists():
                continue
            cases.append(dict(id=f"{name}/{entry['id']}", set=name, stem=stem,
                              deck=_resolve_deck(entry['deck'], directory), goldens=gdir,
                              entry=entry))
    return cases


def materialize(case, corpus):
    return ctr.materialize(case, corpus)


def data_file_pairs(case):
    """(source, relative) pairs of the case's `data_files`, relative to the
    deck's directory (plan decision D9)."""
    return cdr.data_file_pairs(case['entry'].get('data_files'),
                               Path(case['deck']).resolve().parent)


# ------------------------------------------------------------------- goldens

def _text(path):
    path = Path(path)
    return path.read_text(errors='replace') if path.exists() else None


def load_golden(case):
    """The ngspice 47 side of a case: cold run, warm run and eprint text."""
    g, stem = Path(case['goldens']), case['stem']
    inv = json.loads((g / f'{stem}.invocation.json').read_text())

    def trace(name):
        p = g / name
        return eh.read_trace(p) if p.exists() else None
    return dict(invocation=inv,
                stdout=_text(g / f'{stem}.stdout') or '',
                stderr=_text(g / f'{stem}.stderr') or '',
                raw=ctr._read_bytes(g / f'{stem}.raw'),
                trace=trace(f'{stem}.trace.jsonl.gz') or [],
                warm_trace=trace(f'{stem}.warm.trace.jsonl.gz'),
                warm_raw=ctr._read_bytes(g / f'{stem}.warm.raw'),
                eprint_stdout=_text(g / f'{stem}.eprint.stdout'),
                eprint_stderr=_text(g / f'{stem}.eprint.stderr'),
                warm_eprint_stdout=_text(g / f'{stem}.warm.eprint.stdout'),
                warm_eprint_stderr=_text(g / f'{stem}.warm.eprint.stderr'))


# ----------------------------------------------------------------------- raw

PLOT_KINDS = (('dc transfer characteristic', 'dc'), ('operating point', 'dcop'),
              ('ac analysis', 'ac'), ('noise spectral density curves', 'noise'),
              ('integrated noise', 'noise'), ('transient analysis', 'tran'))


def plot_analysis(plotname):
    """The analysis (trace section name) that writes a plot of this name."""
    low = plotname.lower()
    for prefix, name in PLOT_KINDS:
        if low.startswith(prefix):
            return name
    return None


def read_plots(data):
    """Every plot of a binary raw file, in file order: dicts with plotname,
    flags, variables (lowercase names), types, keys (`name#k` for a repeated
    name, as compare_kicad_models), complex, num_points (the points the
    payload holds, at most the header's count), header_points and vectors
    (one list per variable; complex values for a complex plot). Plots are
    walked by their payload length, so a truncated last plot keeps the points
    it has."""
    if data is None:
        return None
    plots, off, marker = [], 0, b'Binary:\n'
    while off < len(data):
        b = data.find(marker, off)
        if b < 0:
            break
        header = data[off:b].decode('utf-8', 'replace')
        plotname, flags, nvars, npts, variables, types, in_vars = '', '', 0, 0, [], [], False
        for line in header.splitlines():
            if line.startswith('Plotname:'):
                plotname = line.split(':', 1)[1].strip()
            elif line.startswith('Flags:'):
                flags = line.split(':', 1)[1].strip().lower()
            elif line.startswith('No. Variables:'):
                nvars = int(line.split(':', 1)[1].strip())
            elif line.startswith('No. Points:'):
                npts = int(line.split(':', 1)[1].strip())
            elif line.startswith('Variables:'):
                in_vars = True
            elif in_vars:
                parts = line.strip().split('\t') if '\t' in line else line.split()
                if len(parts) >= 3:
                    variables.append(parts[1].strip().lower())
                    types.append(parts[2].strip().lower())
        is_complex = 'complex' in flags
        stride = 16 if is_complex else 8
        start = b + len(marker)
        avail = (len(data) - start) // (stride * nvars) if nvars else 0
        n = min(npts, avail)
        payload = data[start:start + n * nvars * stride]
        vals = struct.unpack(f'<{n * nvars * (2 if is_complex else 1)}d', payload)
        if is_complex:
            cvals = [complex(vals[2 * i], vals[2 * i + 1]) for i in range(n * nvars)]
            vectors = [cvals[i::nvars] for i in range(nvars)]
        else:
            vectors = [list(vals[i::nvars]) for i in range(nvars)]
        seen, occ, keys = Counter(variables), Counter(), []
        for name in variables:
            keys.append(name if seen[name] == 1 else f'{name}#{occ[name]}')
            occ[name] += 1
        plots.append(dict(plotname=plotname, flags=flags, variables=variables, types=types,
                          keys=keys, complex=is_complex, num_points=n, header_points=npts,
                          vectors=vectors, block=data[off:start + n * nvars * stride]))
        off = start + npts * nvars * stride
    return plots


def write_raw(plots, title='synthetic'):
    """A binary raw file of plots (dicts with plotname, variables [(name,
    type)], vectors, optional complex): the layout ngspice writes and
    `read_plots` reads. Used for synthetic data."""
    out = b''
    for p in plots:
        cplx = p.get('complex', False)
        npts = len(p['vectors'][0]) if p['vectors'] else 0
        head = [f'Title: {title}', 'Date: x', f"Plotname: {p['plotname']}",
                f"Flags: {'complex' if cplx else 'real'}",
                f"No. Variables: {len(p['variables'])}", f'No. Points: {npts}', 'Variables:']
        head += [f'\t{i}\t{n}\t{t}' for i, (n, t) in enumerate(p['variables'])]
        out += ('\n'.join(head) + '\nBinary:\n').encode()
        for k in range(npts):
            for vec in p['vectors']:
                v = vec[k]
                out += struct.pack('<dd', v.real, v.imag) if cplx else struct.pack('<d', v)
    return out


# ------------------------------------------------- comparator.cpp (ports)

def relative_error(expected, actual, abstol=ABS_TOL):
    """comparator.cpp:105-110."""
    if not (math.isfinite(expected) and math.isfinite(actual)):
        return math.inf
    return abs(expected - actual) / max(abs(expected), abstol)


def complex_relative_error(expected, actual, abstol=ABS_TOL):
    """comparator.cpp:112-117."""
    err = abs(expected - actual) / max(abs(expected), abstol)
    return err if math.isfinite(err) else math.inf


def same_coordinate(a, b, snap=0.0):
    """comparator.cpp:59-62."""
    return abs(a - b) <= max(snap, 64 * DBL_EPS * max(abs(a), abs(b)))


def _valid_axis(axis):
    """comparator.cpp:48-56."""
    if not axis:
        return False
    return all(math.isfinite(v) and v >= 0.0 and (i == 0 or v > axis[i - 1])
               for i, v in enumerate(axis))


def _result():
    return dict(ok=True, worst_signal='', worst_error=0.0, points=0, failures=[])


def _point(res, name, coordinate, expected, actual, err):
    res['points'] += 1
    if err > res['worst_error']:
        res['worst_error'], res['worst_signal'] = err, name
    if not err <= REL_TOL:
        res['ok'] = False
        if len(res['failures']) < DETAIL_LIMIT:
            res['failures'].append(dict(signal=name, coordinate=coordinate,
                                        reference=_num(expected), actual=_num(actual),
                                        error=err))


def _num(v):
    if isinstance(v, complex):
        return [v.real, v.imag]
    return v


def _columns(plot, first):
    return list(zip(plot['keys'][first:], plot['vectors'][first:]))


def compare_plot(ref, act, by_name=False):
    """One raw plot against another with the comparator of its kind. Returns
    dict(ok, reason, worst_signal, worst_error, points, failures).

    Column labels must agree in order, or with `by_name` as a multiset with
    the same first column: ngspice's `write` command (the warm golden) lists
    a plot's vectors in another order than the `-r` raw file. Columns are
    paired by key (`name#k` for the k-th column of a repeated name) either
    way."""
    res = _result()
    res['plotname'] = ref['plotname']
    if ref['plotname'] != act['plotname']:
        res.update(ok=False, reason='plot names differ', neospice_plotname=act['plotname'])
        return res
    if by_name:
        same_labels = (Counter(ref['variables']) == Counter(act['variables']) and
                       ref['variables'][:1] == act['variables'][:1])
    else:
        same_labels = ref['variables'] == act['variables']
    if not same_labels:
        res.update(ok=False, reason='labels differ',
                   ngspice_labels=ref['variables'][:DETAIL_LIMIT * 5],
                   neospice_labels=act['variables'][:DETAIL_LIMIT * 5])
        return res
    if ref['num_points'] != act['num_points']:
        res.update(ok=False, reason='point counts differ',
                   ngspice_points=ref['num_points'], neospice_points=act['num_points'])
        return res
    kind = plot_analysis(ref['plotname'])
    low = ref['plotname'].lower()
    n = ref['num_points']
    if n == 0 or not ref['variables']:
        return res
    if kind == 'tran':
        c = ctr.compare_transient(ctr._transient_of(ref), ctr._transient_of(act))
        res.update(ok=c['passed'], worst_signal=c['worst_signal'], worst_error=c['worst_error'],
                   points=c['points'])
        if not c['passed']:
            res['reason'] = 'transient'
        return res
    if kind == 'dc' and low.startswith('dc transfer'):
        # compare_dc_sweep: coordinates in order within 64 eps of the range
        # (comparator.cpp:262-271), then compare_dc per point.
        xe, xa = ref['vectors'][0], act['vectors'][0]
        if not all(math.isfinite(x) for x in xe + xa):
            res.update(ok=False, reason='nonfinite coordinate')
            return res
        rounding = 64 * DBL_EPS * max(abs(x) for x in xe + xa)
        for i, (a, b) in enumerate(zip(xe, xa)):
            if abs(a - b) > rounding:
                res.update(ok=False, reason=f'coordinates differ at index {i}')
                return res
        for name, vec in _columns(ref, 1):
            got = dict(_columns(act, 1))[name]
            for j in range(n):
                _point(res, name, xe[j], vec[j], got[j], relative_error(vec[j], got[j]))
    elif ref['complex']:
        # compare_ac: the same frequency grid (comparator.cpp:64-71), then the
        # complex relative error of every column.
        fe = [v.real for v in ref['vectors'][0]]
        fa = [v.real for v in act['vectors'][0]]
        if not (_valid_axis(fe) and _valid_axis(fa) and
                all(same_coordinate(a, b) for a, b in zip(fe, fa))):
            res.update(ok=False, reason='frequency grids differ')
            return res
        for name, vec in _columns(ref, 1):
            got = dict(_columns(act, 1))[name]
            for j in range(n):
                if not (cmath.isfinite(vec[j]) and cmath.isfinite(got[j])):
                    err = math.inf
                else:
                    err = complex_relative_error(vec[j], got[j])
                _point(res, name, fe[j], vec[j], got[j], err)
    elif low.startswith('noise spectral density'):
        # compare_noise: the same grid; densities finite and >= 0
        # (comparator.cpp:660-672); relative error per point.
        fe, fa = ref['vectors'][0], act['vectors'][0]
        if not (_valid_axis(fe) and _valid_axis(fa) and
                all(same_coordinate(a, b) for a, b in zip(fe, fa))):
            res.update(ok=False, reason='frequency grids differ')
            return res
        for p in (ref, act):
            for _, vec in _columns(p, 1):
                if not all(math.isfinite(v) and v >= 0.0 for v in vec):
                    res.update(ok=False, reason='invalid density')
                    return res
        for name, vec in _columns(ref, 1):
            got = dict(_columns(act, 1))[name]
            for j in range(n):
                _point(res, name, fe[j], vec[j], got[j], relative_error(vec[j], got[j]))
    else:
        # compare_dc on every point (an Operating Point or Integrated Noise
        # plot has one).
        for name, vec in _columns(ref, 0):
            got = dict(_columns(act, 0))[name]
            for j in range(n):
                _point(res, name, j, vec[j], got[j], relative_error(vec[j], got[j]))
    if not res['ok']:
        res['reason'] = 'values outside tolerance'
    return res


# --------------------------------------------------------------------- eprint
# The span, error lines and gate are shared (compare_digital_reference).

eprint_span = cdr.eprint_span
compare_eprint = cdr.compare_eprint


def eprint_golden(golden, cold=None):
    """The eprint text a case is compared with (decisions D3, D10): the warm
    eprint (`<stem>.warm.eprint.*`, check_trace_build.py: `tran 1n 2n`, `run`,
    `eprint`) when the case has one and its warm run is a valid oracle (every
    hybrid called in the compared analyses), else the cold eprint. Returns
    (stdout, stderr, 'warm' | 'cold'), stdout None without an eprint golden."""
    if golden.get('warm_eprint_stdout') is not None:
        cold = eh.sections(golden['trace']) if cold is None else cold
        warm, _ = warm_cut(golden, [s['name'] for s in cold])
        if warm is not None and not any(eh.truncated_hybrids(s) for s in nontran(warm)):
            return golden['warm_eprint_stdout'], golden.get('warm_eprint_stderr'), 'warm'
    return golden.get('eprint_stdout'), golden.get('eprint_stderr'), 'cold'


# --------------------------------------------------------------- deck reading

def _logical_lines(text):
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
            continue                      # title line, comments
        out.append(re.split(r';|\s\$\s', line, maxsplit=1)[0])
    return out


def dc_sweep_source(text):
    """(kind, name) of the first (innermost) source of the deck's `.dc` card:
    kind `v`, `i`, `r` or `temp` (dctrcurv.c:107-146), or None."""
    for line in _logical_lines(text):
        toks = line.split()
        if toks and toks[0].lower() == '.dc' and len(toks) > 1:
            name = toks[1].lower()
            if name == 'temp':
                return 'temp', name
            return name[0], name
    return None


def resistor_model_tce(text, name):
    """The `tce` of the model of resistor `name` (RESmodel.REStempCoeffe,
    0 by default: spicelib/devices/res/ressetup.c:35), or 0.0 when the
    resistor has no model card. Top-level cards only, as `.dc` sweeps a
    top-level instance."""
    lines = _logical_lines(text)
    models = {}
    for line in lines:
        toks = line.replace('(', ' ').replace(')', ' ').split()
        if len(toks) >= 3 and toks[0].lower() == '.model' and toks[2].lower() in ('r', 'res'):
            m = re.search(r'(?i)\btce\s*=\s*([^\s,()]+)', line)
            models[toks[1].lower()] = ctr.spice_number(m.group(1)) if m else 0.0
    for line in lines:
        toks = line.split()
        if toks and toks[0].lower() == name:
            for t in toks[3:]:
                if t.lower() in models:
                    return models[t.lower()]
    return 0.0


# -------------------------------------------------------------------- oracle

def nontran(secs):
    return [s for s in secs if s['name'] != 'tran']


def warm_cut(golden, cold_names):
    """The warm analyses that correspond to the cold ones: after the control
    block's leading `tran`, the next len(cold_names) sections, which must
    carry the same names; later sections (the batch rerun) are dropped.
    Returns (sections or None, reason)."""
    if golden.get('warm_trace') is None:
        return None, 'no warm golden'
    secs = eh.sections(golden['warm_trace'])
    if not secs or secs[0]['name'] != 'tran':
        return None, 'warm trace does not start with the warm-up tran'
    cut = secs[1:1 + len(cold_names)]
    if [s['name'] for s in cut] != list(cold_names):
        return None, 'warm analyses differ from the cold ones'
    return cut, None


def sweep_values(section, plot):
    """The sweep value of every point of a `dc` section: the plot's scale
    vector (CKTtime, dctrcurv.c:369-378,425), else the next point's
    `ckt_time`, else (the last point of a failed sweep) the point's own
    step label, marked `inferred`."""
    points = eh.dc_points(section)
    scale = plot['vectors'][0] if plot is not None and plot['vectors'] else []
    out, inferred, inconsistent = [], [], []
    for k, p in enumerate(points):
        nxt = points[k + 1]['ckt_time'] if k + 1 < len(points) else None
        if k < len(scale):
            v = scale[k]
            if nxt is not None and not eh.same(v, nxt):
                inconsistent.append(k)
        elif nxt is not None:
            v = nxt
        else:
            v = p['step']
            inferred.append(k)
        out.append(v)
    return out, inferred, inconsistent


def section_oracle(section, plot):
    """The defect-free event history of one analysis. Returns dict(history,
    raw (the trace's own record), label_diffs, replay_ok, note)."""
    raw = eh.section_history(section)
    out = dict(history=raw, raw=raw, label_diffs=[], replay_ok=None)
    if section['name'] != 'dc' or raw is None:
        return out
    rep = eh.dc_replay(section)
    diffs = eh.history_equal(eh.strip_points(rep), raw)
    out['replay_ok'] = not diffs
    if diffs:
        out['note'] = 'dc replay differs from the trace history: ' + diffs[0]
        return out
    values, inferred, inconsistent = sweep_values(section, plot)
    if inferred:
        out['inferred_points'] = inferred
    if inconsistent:
        out['scale_inconsistent_points'] = inconsistent
    oracle = dict(analysis='dc', rc=raw.get('rc'), nodes=[])
    for node in rep['nodes']:
        entries = []
        for k, e in enumerate(node['entries']):
            want = values[e['point']]
            if not eh.same(eh.dbl(e['step']), want):
                out['label_diffs'].append(dict(node=node['name'], index=k, point=e['point'],
                                               ngspice=e['step'], sweep_value=eh.hexd(want)))
            entries.append({**{x: y for x, y in e.items() if x != 'point'},
                            'step': eh.hexd(want)})
        oracle['nodes'].append(dict(node, entries=entries))
    out['history'] = oracle
    out['points'] = eh.dc_points(section)
    return out


def plot_sections(plots, secs):
    """For each plot, the index of the section that wrote it (by name and
    order; `Integrated Noise` belongs to the noise analysis of the density
    plot before it), or None."""
    by_name = {}
    for i, s in enumerate(secs):
        by_name.setdefault(s['name'], []).append(i)
    used, out = Counter(), []
    for p in plots or []:
        name = plot_analysis(p['plotname'])
        if p['plotname'].lower().startswith('integrated noise'):
            k = used[name] - 1
        else:
            k = used[name]
            used[name] += 1
        lst = by_name.get(name, [])
        out.append(lst[k] if 0 <= k < len(lst) else None)
    return out


# --------------------------------------------------------------- defect rules
#
# Each rule decides whether a difference between the reference and the
# defect-free oracle is a proven ngspice 47 defect. They are kept here, apart
# from the comparison, so that a change of the evidence (task 6.3,
# docs/evidence/mixed-signal/phase6-defects/README.md) changes one function.

def rule_hybrid_truncation(cold_trunc, use_warm, cold_vs_warm):
    """D3: EVTcall_hybrids stops after the first hybrid whose call leaves
    breakpoint.current < CKTtime (evt/evtcall_hybrids.c:79-83) outside
    transient. A defect when a valid warm golden exists, the cold run has
    truncated `hybrids` records and cold differs from warm. Returns evidence
    or None."""
    if not (use_warm and cold_trunc and cold_vs_warm):
        return None
    return dict(rule='EVTcall_hybrids stops outside transient (evt/evtcall_hybrids.c:79-83, '
                     'plan D3); oracle: the warm golden',
                document='docs/evidence/mixed-signal/phase6-defects/README.md',
                truncated_hybrids_records=sum(len(v) for v in cold_trunc.values()),
                truncated_analyses=sorted(cold_trunc), cold_vs_warm=cold_vs_warm[:DETAIL_LIMIT])


def rule_label(label_diffs, points, sweep, tce):
    """D4: the step label of a `.dc` entry. `res_sweep_label` when the sweep
    is a resistance sweep and every differing ngspice label equals the swept
    resistor's model `tce` (dctrcurv.c:328-330 reads RESmodel through a
    RESinstance pointer); `optran_label` for a label equal to the `dc_evtop`
    step of a point whose EVTop fell back to OPtran and moved `evt_step`
    (optran.c:609,698-700; dctrcurv.c:343,362). `points` maps (analysis
    index, point index) to the `dc_points` record. Returns (reasons, evidence,
    unexplained)."""
    reasons, unexplained = set(), []
    for d in label_diffs:
        label = eh.dbl(d['ngspice'])
        p = (points or {}).get((d.get('analysis'), d['point']))
        if sweep and sweep[0] == 'r' and tce is not None and label == tce:
            reasons.add('res_sweep_label')
        elif p is not None and p['optran'] and p['evtop'] is not None and \
                eh.same(eh.dbl(p['evtop']['step']), label) and not eh.same(p['step'], label):
            reasons.add('optran_label')
        else:
            unexplained.append(d)
    evidence = dict(rule='DC step labels (plan D4)', document='docs/source-compatibility.md',
                    sweep=sweep[1] if sweep else None, tce=tce,
                    differing_labels=label_diffs[:DETAIL_LIMIT])
    return sorted(reasons), evidence, unexplained


def rule_hertz_operating_point(cold_secs):
    """D5: with a `hertz`-dependent parameter ngspice 47 re-runs EVTop at every
    frequency (acan.c:239-276, noisean.c:373-413); neospice refuses `hertz`
    in AC and noise (require_no_hertz_expressions, neo:src/core/ac.cpp:54-62).
    Returns evidence when the reference trace shows an EVTop (`op_begin`)
    inside the frequency loop, else None."""
    for s in cold_secs:
        if s['name'] not in SMALL_SIGNAL_FAILURE:
            continue
        seen_point, count = False, 0
        for r in s['recs']:
            if r['r'] in ('ac_point', 'noise_point'):
                seen_point = True
            elif r['r'] == 'op_begin' and seen_point:
                count += 1
        if count:
            return dict(rule='EVTop re-run per frequency for a hertz-dependent circuit '
                             '(acan.c:239-276; plan D5); neospice refuses hertz',
                        analysis=s['name'], op_begin_in_frequency_loop=count)
    return None


def rule_unchecked_small_signal_op(golden, cold_secs):
    """U3: ACan and NOISEan overwrite the EVTop error with the CKTload result
    (acan.c:122-128,145-149; noisean.c:175-181,216-218), so ngspice 47 writes
    the AC/noise plot of an unconverged event OP and exits 0. Returns
    (analysis, record) of the failed OP when the golden shows it, else None."""
    if golden['invocation'].get('exit_status') != 0 or golden['raw'] is None:
        return None
    if ALTERNATION_WARNING not in golden['stdout'] + golden['stderr']:
        return None
    for s in cold_secs:
        if s['name'] in SMALL_SIGNAL_FAILURE:
            for r in s['recs']:
                if r['r'] in ('ac_op', 'noise_op') and r.get('rc'):
                    return s['name'], r
    return None


# ------------------------------------------------------------ classification

def golden_outcome(golden, secs):
    """('completed' | 'analysis_failure' | 'front_end_failure', stage)."""
    status = golden['invocation'].get('exit_status')
    if not secs:
        if status == 0 and golden['raw'] is not None:
            return 'completed', 'analysis'
        text = golden['stdout'] + '\n' + golden['stderr']
        return 'front_end_failure', rke.infer_last_stage(False, status == 'timeout', False, text)
    rcs = [(eh.section_history(s) or {}).get('rc') for s in secs]
    if status != 0 or any(rcs) or golden['raw'] is None:
        return 'analysis_failure', 'analysis'
    return 'completed', 'analysis'


def neo_histories(neo):
    return [r for r in (neo.get('events') or []) if r.get('r', 'history') == 'history'
            and 'nodes' in r]


def self_consistency(neo):
    """neospice's --events records against the history records of its own
    trace, analysis by analysis: list of differences."""
    if neo.get('trace') is None:
        return []
    own = [h for h in (eh.section_history(s) for s in eh.sections(neo['trace'])) if h]
    events = {}
    for r in neo_histories(neo):
        events.setdefault(r.get('analysis'), []).append(r)
    diffs, seen = [], Counter()
    for h in own:
        name = h.get('analysis')
        lst = events.get(name, [])
        k = seen[name]
        seen[name] += 1
        if k >= len(lst):
            diffs.append(f'--events has no record for trace analysis {name} #{k}')
            continue
        diffs += [f'{name}: {d}' for d in eh.history_equal(lst[k], h)]
    return diffs[:DETAIL_LIMIT]


def compare_results(golden, neo, deck, failure=False):
    """Events and plots of both programs, with the oracle choice of D3.

    Returns dict(neo_ok, cold_vs_warm, cold_trunc, use_warm, label_reasons,
    label_evidence, unexplained_labels, unverified_differs, reasons, events,
    plots, ...)."""
    cold = eh.sections(golden['trace'])
    names = [s['name'] for s in cold]
    out = dict(analyses=names, reasons=[])
    warm, why = warm_cut(golden, names)
    out['warm'] = dict(present=golden.get('warm_trace') is not None, usable=warm is not None,
                       note=why)
    warm_trunc = {s['name']: len(eh.truncated_hybrids(s)) for s in nontran(warm or [])
                  if eh.truncated_hybrids(s)}
    use_warm = warm is not None and not warm_trunc
    out['warm'].update(valid=use_warm, truncated=warm_trunc)
    cold_trunc = {f"{i}:{s['name']}": eh.truncated_hybrids(s) for i, s in enumerate(cold)
                  if s['name'] != 'tran' and eh.truncated_hybrids(s)}
    out['cold_truncated'] = {k: len(v) for k, v in cold_trunc.items()}
    out['use_warm'] = use_warm
    cold_plots = read_plots(golden['raw']) or []
    warm_plots = read_plots(golden['warm_raw']) if use_warm else None
    neo_plots = read_plots(neo['raw']) if neo.get('raw') is not None else []
    cold_plot_sec = plot_sections(cold_plots, cold)
    sec_plot = {}
    for j, i in enumerate(cold_plot_sec):
        if i is not None and plot_analysis(cold_plots[j]['plotname']) == 'dc':
            sec_plot.setdefault(i, cold_plots[j])

    # Events, analysis by analysis.
    neo_h = neo_histories(neo)
    events, cold_vs_warm, label_diffs, label_points = [], [], [], {}
    neo_names = [r.get('analysis') for r in neo_h]
    if not failure and neo_names != names:
        out['reasons'].append('analyses_differ')
        out['neospice_analyses'] = neo_names
    for i, s in enumerate(cold):
        rec = dict(index=i, analysis=s['name'])
        nh = neo_h[i] if i < len(neo_h) and neo_names[i] == s['name'] else None
        if s['name'] == 'tran':
            if failure:
                continue
            if neo.get('trace') is None:
                rec.update(ok=False, reason='no neospice event trace')
            else:
                tstart, uic = ctr.tran_card(deck)
                tran, _, _ = ctr.compare_tran_events(golden['trace'], neo['trace'], tstart,
                                                     True if uic else None,
                                                     eh.section_history(s))
                rec.update(ok=tran['exact'], detail=tran)
            events.append(rec)
            continue
        osec = warm[i] if use_warm else s
        oracle = section_oracle(osec, sec_plot.get(i))
        if oracle['history'] is None:
            rec.update(ok=nh is None, reason='ngspice wrote no history')
            events.append(rec)
            continue
        if oracle.get('replay_ok') is False:
            rec['oracle_note'] = oracle['note']
        for d in oracle['label_diffs']:
            label_diffs.append(dict(d, analysis=i))
        label_points[i] = oracle.get('points')
        if use_warm:
            co = section_oracle(s, sec_plot.get(i))
            cw = cdr.compare_events(oracle['history'], co['history']) if co['history'] else \
                dict(ok=False)
            if not cw['ok']:
                cold_vs_warm.append(dict(analysis=i, name=s['name'], kind='events',
                                         differing=cw.get('differing', [])[:5]))
        if nh is None:
            rec.update(ok=False if not failure else None, reason='neospice --events has no record')
        else:
            ev = cdr.compare_events(oracle['history'], nh)
            rec.update(ok=ev['ok'], detail=ev, oracle='warm' if use_warm else 'cold')
        events.append(rec)
    out['events'] = events

    # Plots.
    plots = []
    if not failure and [p['plotname'] for p in cold_plots] != [p['plotname'] for p in neo_plots]:
        out['reasons'].append('plots_differ')
        out['plot_names'] = dict(ngspice=[p['plotname'] for p in cold_plots],
                                 neospice=[p['plotname'] for p in neo_plots])
    off = len(cold_plots) - len(warm_plots) if warm_plots is not None else None
    if warm_plots is not None and (off < 0 or any(
            w['plotname'] != cold_plots[off + k]['plotname'] or
            Counter(w['variables']) != Counter(cold_plots[off + k]['variables'])
            for k, w in enumerate(warm_plots))):
        out['warm']['raw_note'] = 'warm raw plots do not align with the cold ones'
        warm_plots = None
    neo_by_index = {j: p for j, p in enumerate(neo_plots)}
    for j, cp in enumerate(cold_plots):
        sec = cold_plot_sec[j]
        truncated = sec is not None and any(k.startswith(f'{sec}:') for k in cold_trunc)
        if warm_plots is not None and j >= off:
            ref, source = warm_plots[j - off], 'warm'
            cw = compare_plot(ref, cp, by_name=True)
            if not cw['ok']:
                cold_vs_warm.append(dict(plot=j, plotname=cp['plotname'], kind='plot',
                                         worst_signal=cw.get('worst_signal'),
                                         reason=cw.get('reason')))
        else:
            ref, source = cp, ('cold_truncated' if truncated else 'cold')
        np_ = neo_by_index.get(j)
        if np_ is None:
            if failure and cp['num_points'] == 0:
                plots.append(dict(plot=j, plotname=cp['plotname'], source=source, ok=True,
                                  note='empty partial plot; neospice wrote none'))
                continue
            plots.append(dict(plot=j, plotname=cp['plotname'], source=source, ok=False,
                              reason='neospice has no such plot'))
            continue
        c = compare_plot(ref, np_, by_name=source == 'warm')
        c.update(plot=j, source=source)
        plots.append(c)
    out['plots'] = plots

    out['self_consistency'] = self_consistency(neo)
    if out['self_consistency']:
        out['reasons'].append('event_result_differs_from_trace')
    events_ok = all(e.get('ok') is not False for e in events)
    plots_ok = all(p['ok'] for p in plots if p['source'] != 'cold_truncated')
    unverified_differs = [p['plot'] for p in plots
                          if p['source'] == 'cold_truncated' and not p['ok']]
    if not events_ok:
        out['reasons'].append('events')
    if not plots_ok:
        out['reasons'].append('analog')
    out.update(neo_ok=not out['reasons'], cold_vs_warm=cold_vs_warm, cold_trunc=cold_trunc,
               unverified_differs=unverified_differs, label_diffs=label_diffs[:DETAIL_LIMIT])
    sweep = dc_sweep_source(deck)
    tce = resistor_model_tce(deck, sweep[1]) if sweep and sweep[0] == 'r' else None
    pts = {(i, p['point']): p for i, lst in label_points.items() for p in (lst or [])}
    reasons, evidence, unexplained = rule_label(label_diffs, pts, sweep, tce)
    out.update(label_reasons=reasons, label_evidence=evidence, unexplained_labels=unexplained)
    return out


def classify(golden, neo, deck=b''):
    """One status for a case.

    `golden`: load_golden(). `neo`: dict(returncode, timed_out, stdout,
    stderr, raw (bytes or None), events (records), trace (records or None),
    eprint (dict(stdout, stderr) or None)), or None when not run. `deck`: the
    materialized deck text."""
    out = dict(status=None, reason=None)
    cold = eh.sections(golden['trace'])
    outcome, stage = golden_outcome(golden, cold)
    out['ngspice'] = dict(outcome=outcome, stage=stage,
                          exit_status=golden['invocation'].get('exit_status'),
                          analyses=[s['name'] for s in cold])
    if neo is None:
        out.update(status='mismatch', reason='not_run')
        return out
    eprint = None
    ep_out, ep_err, ep_oracle = eprint_golden(golden, cold)
    if ep_out is not None:
        e = neo.get('eprint') or dict(stdout='', stderr='')
        eprint = compare_eprint(ep_out, ep_err, e['stdout'], e['stderr'])
        eprint['oracle'] = ep_oracle
        out['eprint'] = eprint
    status, reason = _classify(golden, neo, deck, cold, outcome, out)
    if eprint is not None and not eprint['ok'] and label_defect_only(reason, ep_out, neo):
        # The warm run carries the D4 step-label defect too: the texts may differ
        # only in the step label at the start of each row.
        eprint.update(ok=True, note='differs only in the step labels of the D4 defect')
    if eprint is not None and ep_oracle == 'warm' and not eprint['ok']:
        # The warm text is defect-free: its difference is gated in every case.
        status, reason = cdr.gate_eprint('mismatch' if status == 'reference_defect' else status,
                                         reason, eprint)
    else:
        status, reason = cdr.gate_eprint(status, reason, eprint)
    out.update(status=status, reason=reason)
    return out


LABEL_DEFECTS = ('res_sweep_label', 'optran_label')
_STEP_LABEL = re.compile(r'^(?:[-+]?\d\.\d+e[-+]\d+|DCOP)(?= )', re.M)


def label_defect_only(reason, ng_stdout, neo):
    """True when the case has a D4 step-label defect and the two eprint texts
    are equal once the step label that starts each row is blanked
    (evtprint.c:265-283 prints it with %-16.9e or as DCOP)."""
    if not reason or not any(r in reason.split('+') for r in LABEL_DEFECTS):
        return False
    ng = cdr.eprint_span(ng_stdout)
    neo_text = cdr.eprint_span((neo.get('eprint') or {}).get('stdout'))
    if ng is None or neo_text is None:
        return False
    return _STEP_LABEL.sub('<step>', ng) == _STEP_LABEL.sub('<step>', neo_text)


def _classify(golden, neo, deck, cold, outcome, out):
    neo_text = neo['stdout'] + '\n' + neo['stderr']
    unavailable = cdr.ENGINE_UNAVAILABLE in neo_text
    neo_plots = read_plots(neo['raw']) if neo.get('raw') is not None else None
    neo_completed = neo['returncode'] == 0 and bool(neo_plots)

    if outcome == 'front_end_failure':
        ref = dict(diagnostics=rke.collect_diagnostics(golden['stdout'], golden['stderr']),
                   streams=dict(stdout=golden['stdout'], stderr=golden['stderr']))
        ok, detail = cdr.front_end_parity(ref, dict(neo, completed=neo_completed))
        if not ok and detail.get('ngspice_failure') == 'other' and not neo_completed and \
                neo['returncode'] not in (0, None) and detail.get('ngspice_key'):
            ok = detail['ngspice_key'].strip().lower() in neo_text.lower()
        out.update(detail)
        return ('front_end_failure_parity', None) if ok else \
            ('mismatch', 'neospice_completed' if neo_completed else 'front_end_message_differs')

    # D5: the hybrids' per-frequency calls must not depend on the frequency.
    for s in cold:
        if s['name'] in ('ac', 'noise'):
            blocks = eh.frequency_blocks(s)
            if any(b[1] != blocks[0][1] for b in blocks[1:]):
                k = next(i for i, b in enumerate(blocks) if b[1] != blocks[0][1])
                out['evidence'] = dict(analysis=s['name'], first_differing_frequency=blocks[k][0])
                return 'excluded_interface', 'frequency_dependent_hybrid'

    hertz = rule_hertz_operating_point(cold)
    if hertz is not None and neo['returncode'] not in (0, None) and \
            HERTZ_REFUSAL in neo_text:
        out['evidence'] = hertz
        return 'excluded_interface', 'hertz_operating_point'

    u3 = rule_unchecked_small_signal_op(golden, cold)
    if u3 is not None:
        analysis, rec = u3
        refused = (neo['returncode'] not in (0, None) and
                   SMALL_SIGNAL_FAILURE[analysis].lower() in neo_text.lower())
        out['evidence'] = dict(rule='ACan/NOISEan discard the EVTop error (acan.c:122-128,'
                                    '145-149; noisean.c:175-181,216-218; plan U3)',
                               document='docs/evidence/mixed-signal/phase6-defects/README.md',
                               analysis=analysis, ngspice_op_rc=rec.get('rc'),
                               neospice_message=SMALL_SIGNAL_FAILURE[analysis])
        if refused:
            return 'reference_defect', 'unchecked_ac_op'
        return 'mismatch', ('neospice_completed' if neo_completed else
                            'small_signal_op_message_differs')

    if outcome == 'analysis_failure':
        keys = ctr.analysis_failure_keys(golden['stdout'], golden['stderr'])
        missing = [k for k in keys if not all(n.lower() in neo_text.lower() for n in k)]
        out['missing_messages'] = missing
        if neo_completed or neo['returncode'] in (0, None) or unavailable:
            return 'mismatch', ('event_simulation_unavailable' if unavailable else
                                'neospice_completed' if neo_completed else 'timeout')
        if missing:
            return 'mismatch', 'analysis_message_differs'
        res = compare_results(golden, neo, deck, failure=True)
        out['comparison'] = res
        if not all(p['ok'] for p in res['plots']):
            return 'mismatch', 'partial_plot_differs'
        if any(e.get('ok') is False for e in res['events']):
            return 'mismatch', 'partial_events_differ'
        return 'analysis_failure_parity', None

    if not neo_completed:
        return 'mismatch', ('event_simulation_unavailable' if unavailable else
                            'timeout' if neo.get('timed_out') else 'neospice_failed')
    res = compare_results(golden, neo, deck)
    out['comparison'] = res
    reasons, evidence = [], {}
    if not res['neo_ok']:
        # real_to_v gain (phase6-defects item 6): only the plots differ and
        # the traces differ only in real_to_v outputs, each as its ramp
        # formula gives (compare_transient_reference.real_to_v_gain).
        rtv = None
        if res['reasons'] == ['analog'] and not res['cold_trunc']:
            rtv = ctr.real_to_v_gain(deck, golden['trace'], neo.get('trace'))
            out['real_to_v_gain'] = rtv
        if rtv is None or not rtv['ok']:
            # A truncated cold run without a valid warm golden is no oracle (D3).
            prefix = ['no_valid_oracle'] if res['cold_trunc'] and not res['use_warm'] else []
            return 'mismatch', '+'.join(prefix + res['reasons'])
        reasons.append('real_to_v_gain')
        evidence['real_to_v_gain'] = rtv
    differs = bool(res['cold_vs_warm']) or bool(res['unverified_differs'])
    if differs:
        trunc = rule_hybrid_truncation(res['cold_trunc'], res['use_warm'],
                                       res['cold_vs_warm'])
        if trunc is None or (res['unverified_differs'] and not res['cold_vs_warm']):
            return 'mismatch', ('no_valid_oracle' if res['cold_trunc'] else
                                'cold_differs_from_warm_without_truncation')
        if res['unverified_differs']:
            trunc['plots_without_warm_oracle'] = res['unverified_differs']
        reasons.append('hybrid_truncation')
        evidence['hybrid_truncation'] = trunc
    if res['label_diffs']:
        if res['unexplained_labels']:
            out['unexplained_labels'] = res['unexplained_labels'][:DETAIL_LIMIT]
            return 'mismatch', 'unexplained_label_difference'
        reasons += res['label_reasons']
        evidence['labels'] = res['label_evidence']
    if not reasons:
        return 'exact_match', None
    out['evidence'] = evidence
    return 'reference_defect', '+'.join(reasons)


def oracle_neospice(golden, deck=b''):
    """The neospice side a defect-free run would give, built from the goldens
    alone (`--self`): the oracle history of every analysis as its --events
    record, the cold raw with the plots the warm raw holds taken from it,
    the cold run's exit status and output, the eprint text of the golden, and
    the cold trace with its history records replaced by the oracle ones. The
    U3 case becomes a failure with neospice's message."""
    cold = eh.sections(golden['trace'])
    u3 = rule_unchecked_small_signal_op(golden, cold)
    ep_out, ep_err, _ = eprint_golden(golden, cold)
    eprint = dict(stdout=ep_out, stderr=ep_err or '') if ep_out is not None else None
    if u3 is not None:
        return dict(returncode=1, timed_out=False, stdout='',
                    stderr=f'Error: {SMALL_SIGNAL_FAILURE[u3[0]]} -\n', raw=None, events=[],
                    trace=None, eprint=eprint)
    warm, _ = warm_cut(golden, [s['name'] for s in cold])
    use_warm = warm is not None and not any(eh.truncated_hybrids(s) for s in nontran(warm))
    cold_plots = read_plots(golden['raw']) or []
    sec_plot = {}
    for j, i in enumerate(plot_sections(cold_plots, cold)):
        if i is not None and plot_analysis(cold_plots[j]['plotname']) == 'dc':
            sec_plot.setdefault(i, cold_plots[j])
    events = []
    for i, s in enumerate(cold):
        if s['name'] == 'tran':
            rec = eh.reconstruct(golden['trace'], save=True,
                                 init_time=ctr.tran_card(deck)[0] if deck else 0.0)
            rec.pop('order')
            rec.update(r='history', rc=0)
            events.append(rec)
            continue
        h = section_oracle(warm[i] if use_warm else s, sec_plot.get(i))['history']
        if h is not None:
            events.append(dict(h, r='history', analysis=s['name']))
    # The cold trace with each analysis's history replaced by its oracle, so
    # that the trace and the --events records agree as neospice's must.
    trace, k = [dict(r) for r in golden['trace']], 0
    for s in cold:
        for pos in range(s['lo'], s['hi']):
            r = trace[pos]
            if r['r'] == 'history' and r.get('analysis') == s['name'] and k < len(events):
                trace[pos] = dict(events[k], n=r.get('n'))
                k += 1
                break
    blocks = [p['block'] for p in cold_plots]
    warm_plots = read_plots(golden.get('warm_raw')) if use_warm else None
    if warm_plots and len(warm_plots) <= len(blocks):
        blocks[len(blocks) - len(warm_plots):] = [p['block'] for p in warm_plots]
    status = golden['invocation'].get('exit_status')
    return dict(returncode=status if isinstance(status, int) else None, timed_out=False,
                stdout=golden['stdout'], stderr=golden['stderr'],
                raw=b''.join(blocks) if golden['raw'] is not None else None,
                events=events, trace=trace or None, eprint=eprint)


# ------------------------------------------------------------------- running

def _run(cmd, work, timeout):
    try:
        proc = subprocess.run(cmd, cwd=work, capture_output=True, timeout=timeout,
                              stdin=subprocess.DEVNULL)
        return (proc.returncode, False, proc.stdout.decode('utf-8', 'replace'),
                proc.stderr.decode('utf-8', 'replace'))
    except subprocess.TimeoutExpired:
        return None, True, '', 'timeout'


def run_neospice(case, deck_text, invocation, cli, timeout, keep=None):
    """Run neospice on a deck in a fresh directory with its data files; the
    `neo` dict of classify (with the eprint run when the case has one)."""
    work = Path(tempfile.mkdtemp(prefix='anaref-'))
    try:
        (work / 'in.cir').write_bytes(deck_text)
        cdr.copy_data_files(data_file_pairs(case), work)
        spiceinit = invocation.get('spiceinit')
        lines = [ln for ln in (spiceinit or '').splitlines()
                 if ln.strip() and not ln.lstrip().startswith(('*', '#'))]
        cmd, raw_name = cdr.neospice_command(cli, invocation['args'], spiceinit=lines)
        cmd += ['--event-trace', 'trace.jsonl']
        rc, timed_out, stdout, stderr = _run(cmd, work, timeout)
        raw = (work / raw_name).read_bytes() if (work / raw_name).exists() else None
        events = eh.read_trace(work / 'events.json') if (work / 'events.json').exists() else []
        trace = eh.read_trace(work / 'trace.jsonl') if (work / 'trace.jsonl').exists() else None
        neo = dict(returncode=rc, timed_out=timed_out, stdout=stdout, stderr=stderr, raw=raw,
                   events=events, trace=trace, command=cmd[1:], eprint=None)
        nodes = case['entry'].get('eprint')
        if nodes:
            erc, _, eout, eerr = _run(cdr.eprint_command(cmd, nodes), work, timeout)
            neo['eprint'] = dict(returncode=erc, stdout=eout, stderr=eerr)
        if keep:
            shutil.copytree(work, Path(keep) / case['id'].replace('/', '__'),
                            dirs_exist_ok=True)
        return neo
    finally:
        shutil.rmtree(work, ignore_errors=True)


def compare_case(case, cli, timeout, corpus, keep=None, self_check=False):
    golden = load_golden(case)
    deck = materialize(case, corpus)
    rec = dict(id=case['id'], set=case['set'], deck=str(case['deck']))
    want = golden['invocation'].get('deck_sha256')
    if want and hashlib.sha256(deck).hexdigest() != want:
        rec.update(status='mismatch', reason='deck_differs_from_golden_run',
                   ngspice=dict(deck_sha256=want))
        return rec
    if self_check:
        neo = oracle_neospice(golden, deck)
    else:
        try:
            neo = run_neospice(case, deck, golden['invocation'], cli, timeout, keep)
        except ValueError as exc:
            rec.update(status='mismatch', reason=f'invocation: {exc}')
            return rec
    res = classify(golden, neo, deck)
    rec.update(status=res.pop('status'), reason=res.pop('reason'))
    rec['neospice'] = dict(returncode=neo['returncode'], timed_out=neo['timed_out'],
                           stderr_tail=neo['stderr'][-400:])
    rec.update(res)
    return rec


def summarize(records):
    by_status = Counter(r['status'] for r in records)
    by_set = Counter((r['set'], r['status']) for r in records)
    reasons = Counter(r['reason'] for r in records if r['status'] == 'mismatch')
    defects = Counter(r['reason'] for r in records if r['status'] == 'reference_defect')
    return dict(cases=len(records), counts={s: by_status.get(s, 0) for s in STATUSES},
                by_set={f'{a}/{s}': n for (a, s), n in sorted(by_set.items())},
                mismatch_reasons=dict(sorted(reasons.items(), key=lambda kv: str(kv[0]))),
                reference_defects=dict(sorted(defects.items(), key=lambda kv: str(kv[0]))))


def table(records):
    rows = ['| Case | Status | Reason | Oracle | Eprint |', '|---|---|---|---|---|']
    for r in records:
        comp = r.get('comparison') or {}
        ep = r.get('eprint')
        rows.append('| {} | {} | {} | {} | {} |'.format(
            r['id'], r['status'], r.get('reason') or '',
            '' if not comp else ('warm' if comp.get('use_warm') else 'cold'),
            '' if ep is None else ('equal' if ep.get('ok') else 'differs')))
    return '\n'.join(rows)


def _one(args):
    case, cli, timeout, corpus, keep, self_check = args
    try:
        return compare_case(case, cli, timeout, corpus, keep, self_check)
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
    ap.add_argument('--set', action='append', choices=sorted(SET_DIRS),
                    help='case set (repeatable); default: every analyses/ set')
    ap.add_argument('--dir', action='append', default=[], type=Path,
                    help='extra set directory with a deck list and goldens/ (repeatable)')
    ap.add_argument('--case', action='append', default=[], help='case id (set/id or id)')
    ap.add_argument('--subset', type=Path, help='file of case ids, one per line')
    ap.add_argument('--jobs', '-j', type=int, default=6)
    ap.add_argument('--timeout', type=float, default=cdr.DEFAULT_TIMEOUT)
    ap.add_argument('--out', type=Path, help='per-case JSONL')
    ap.add_argument('--summary', type=Path, help='summary JSON')
    ap.add_argument('--reports', type=Path, help='directory for one JSON report per case')
    ap.add_argument('--table', type=Path, help='Markdown summary table')
    ap.add_argument('--keep', type=Path, help='copy each run directory here')
    ap.add_argument('--self', dest='self_check', action='store_true',
                    help='compare each golden with its own defect-free oracle '
                         '(oracle_neospice) instead of running neospice')
    args = ap.parse_args(argv)
    cli = args.cli.resolve()
    if not cli.exists() and not args.self_check:
        ap.error(f'no neospice binary at {cli}')
    sets = tuple(args.set) if args.set else (() if args.dir else DEFAULT_SETS)
    cases = discover(sets, args.dir)
    wanted = list(args.case)
    if args.subset:
        wanted += [ln.split('#', 1)[0].strip() for ln in args.subset.read_text().splitlines()
                   if ln.split('#', 1)[0].strip()]
    if wanted:
        chosen = [c for c in cases if c['id'] in wanted or c['entry']['id'] in wanted]
        known = {c['id'] for c in chosen} | {c['entry']['id'] for c in chosen}
        unknown = [w for w in wanted if w not in known]
        if unknown:
            ap.error(f'unknown case(s): {unknown[:5]}')
        cases = chosen
    jobs = [(c, cli, args.timeout, args.corpus, args.keep, args.self_check) for c in cases]
    with ProcessPoolExecutor(max_workers=max(1, args.jobs)) as pool:
        records = [ctr.jsonable(r) for r in pool.map(_one, jobs)]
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
