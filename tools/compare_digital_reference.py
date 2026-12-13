#!/usr/bin/env python3
"""Digital reference comparison (task 2.11): neospice against the frozen
ngspice 47 results of the digital reference set
(docs/evidence/corpus/2026-12-digital-reference).

For each reference case and fixture variant the deck is rebuilt from the frozen
manifest and the corpus (tools/digital_reference_set.py build_cases; the
template hash must equal the reference record's), written to a fresh directory
as `in.cir`, and run with the reference invocation translated to neospice:

    ngspice -n -D ngbehavior=psa -b in.cir -r op.raw
    neospice in.cir -D ngbehavior=psa -o op.raw --events events.json

(`-n` skips .spiceinit, which neospice never reads; `-b` is batch mode, which
is neospice's only mode; a recorded `.spiceinit` `set name=value` line becomes
`--set name=value`). The analog OP columns are read from the raw file
(compare_kicad_models.parse_raw_plots: columns in file order, a repeated label
such as two i(auto_dac3) kept as separate columns keyed `name#k`) and the event
values from the `--events` file (the history record of
src/event/event_result.hpp). The reference's analog columns are
`reference.jsonl` `op_columns`; its event values are the history record of
`traces/<case>.<variant>.history.jsonl.gz`.

Each case gets exactly one status of design section 5:

  exact_match               ngspice 47 completed the .op; neospice completed it
                            with the same column labels in the same order, every
                            value within the existing DC tolerances
                            (compare_kicad_models.compare_values, every
                            reference column required), and every event node,
                            value, strength, op flag and step identical.
  reference_defect          not an exact match, and the reference simulated a
                            literal plain-gate `$d_hi` event node (a node whose
                            last name component is `$d_hi`, undriven, `0u`),
                            which neospice replaces by the high helper
                            (src/parser/udevices_dhi_correction.hpp,
                            docs/evidence/mixed-signal/d_hi-defect.md); the
                            record carries that evidence. neospice must not
                            simulate a literal `$d_hi` node itself.
  excluded_interface        an `N`/`O` interface case (no reference; not run).
  front_end_failure_parity  ngspice 47 stopped before the analysis (stage read,
                            translate, expand or bind) and neospice fails with
                            the same failure (compare_front_end.ngspice_failure
                            and neospice_matches: port count, model binding,
                            numparam, UTF-8, unknown subcircuit).
  analysis_failure_parity   ngspice 47 failed in the analysis and neospice fails
                            too, printing each of ngspice's key messages
                            (singular matrix with the same node, too many
                            alternations, iteration limit, convergence node,
                            logicexp parse error).
  mismatch                  anything else; `reason` says what differed
                            (`event_simulation_unavailable` while neospice stops
                            with "event simulation is not yet available";
                            `eprint` when the eprint text differs).

A case may carry `data_files` (copied beside `in.cir`) and `eprint` (a second
run with `--eprint`), and a reference record `eprint_stdout` /
`eprint_stderr`: the eprint text is then compared byte for byte
(`compare_eprint`, phase 6 plan decision D10); a difference is a mismatch
except in a reference-defect case (`gate_eprint`). The helpers are shared
with tools/compare_transient_reference.py and
tools/compare_analysis_reference.py.

The `.op`-only corpus has no "analog-step difference" (that status needs
transient event times).

Output: one JSON line per case (`--out`), and a summary with counts per status,
per category and status, and per category, variant and status (`--summary`,
also printed). The exit status is 1 when any case is a mismatch.

Usage:
  tools/compare_digital_reference.py --cli build/neospice [--case ID[.variant]]
      [--category A] [--variant primary] [--jobs 12] [--limit N]
      [--out results.jsonl] [--summary summary.json]
  tools/compare_digital_reference.py --cli build/neospice --case-list FILE
"""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import gzip
import json
import math
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
import compare_kicad_models as ckm  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
REFERENCE_DIR = ROOT / 'docs/evidence/corpus/2026-12-digital-reference'
MANIFEST = ROOT / 'third_party/mixed-signal-baseline/kicad-inputs/manifest.json'
SCOPE = ROOT / 'docs/evidence/corpus/2026-11-04-digital-scope/scope-digital-v1.json'

STATUSES = ('exact_match', 'reference_defect', 'excluded_interface',
            'front_end_failure_parity', 'analysis_failure_parity', 'mismatch')
FRONT_END_STAGES = ('read', 'translate', 'expand', 'bind')
ENGINE_UNAVAILABLE = 'event simulation is not yet available'
DEFAULT_TIMEOUT = 60.0
DETAIL_LIMIT = 20


# --------------------------------------------------------------- invocation
def _scan_word(text, i):
    """End of the word at `text[i:]`: up to unquoted whitespace or `=`."""
    n = len(text)
    while i < n and not text[i].isspace() and text[i] != '=':
        if text[i] == '"':
            j = text.find('"', i + 1)
            i = n if j < 0 else j + 1
        else:
            i += 1
    return i


def _scan_value(text, i):
    """End of the value at `text[i:]`: a quoted string, a parenthesised list
    (quotes inside respected) or a bare word."""
    n = len(text)
    if text[i] == '"':
        j = text.find('"', i + 1)
        return n if j < 0 else j + 1
    if text[i] == '(':
        depth = 0
        while i < n:
            if text[i] == '"':
                j = text.find('"', i + 1)
                i = n if j < 0 else j + 1
                continue
            depth += (text[i] == '(') - (text[i] == ')')
            i += 1
            if depth == 0:
                break
        return i
    while i < n and not text[i].isspace():
        i += 1
    return i


def parse_set_line(line):
    """The assignments of one `set` command as neospice `--set` arguments.

    ngspice 47 cp_setparse (frontend/variable.c:380-470) takes `name`,
    `name=value`, `name = value`, `name =value`, `name= value`, several
    assignments per line, a double-quoted value (a string) and a parenthesised
    list `name=( "a b" c )`. The value is passed on as one argument, exactly
    as written (a list keeps its spaces and quotes)."""
    m = re.fullmatch(r'\s*set(?:\s+(.*?))?\s*', line, re.S)
    if not m or not m.group(1):
        raise ValueError(f'.spiceinit line {line!r} is not a set command')
    text, n, i, out = m.group(1), len(m.group(1)), 0, []
    while i < n:
        if text[i].isspace():
            i += 1
            continue
        j = _scan_word(text, i)
        if j == i:
            raise ValueError(f'.spiceinit line {line!r} is not a set command')
        name = text[i:j]
        k = j
        while k < n and text[k].isspace():
            k += 1
        if k < n and text[k] == '=':
            k += 1
            while k < n and text[k].isspace():
                k += 1
            if k >= n:
                raise ValueError(f'.spiceinit line {line!r}: {name} equals what?')
            e = _scan_value(text, k)
            out.append(f'{name}={text[k:e]}')
            i = e
        else:
            out.append(name)
            i = j
    return out


def neospice_command(cli, invocation, raw_name='op.raw', events_name='events.json',
                     spiceinit=()):
    """The neospice command for a recorded ngspice invocation.

    `-n` (no .spiceinit) and `-b` (batch) have no neospice counterpart and are
    dropped; `-D name=value` is passed on; `-r file` becomes `-o file`; the
    deck is the first argument. `spiceinit` lines (`set name=value`) become
    `--set name=value`. Any other option is refused (ValueError), so a
    reference invocation neospice cannot reproduce is never run silently.
    """
    args = list(invocation)
    deck, defines, i = None, [], 0
    while i < len(args):
        a = args[i]
        if a in ('-n', '-b'):
            i += 1
        elif a == '-D' and i + 1 < len(args):
            defines += ['-D', args[i + 1]]
            i += 2
        elif a == '-r' and i + 1 < len(args):
            raw_name = args[i + 1]
            i += 2
        elif not a.startswith('-') and deck is None:
            deck = a
            i += 1
        else:
            raise ValueError(f'reference option {a!r} has no neospice counterpart')
    if deck is None:
        raise ValueError('reference invocation names no deck')
    sets = []
    for line in spiceinit:
        sets += [x for a in parse_set_line(line) for x in ('--set', a)]
    return [str(cli), deck] + sets + defines + ['-o', raw_name, '--events', events_name], raw_name


# ------------------------------------------------------------------- reading

def reference_values(ref):
    """The reference OP columns: (ordered labels, {key: value})."""
    cols = ref.get('op_columns') or []
    values = {}
    for c in cols:
        v = c['value']
        values[c['key']] = float.fromhex(v) if isinstance(v, str) else float(v)
    return [c['name'] for c in cols], values


def neospice_values(raw_path):
    """neospice's OP columns: (ordered labels, {key: value}) or None."""
    plots = ckm.parse_raw_plots(raw_path)
    if not plots or not plots['plot_complete']:
        return None
    op = plots['operating_point']
    return [c['name'] for c in op['columns']], {c['key']: c['value'] for c in op['columns']}


def read_history(path):
    """The first `history` record of a .jsonl or .jsonl.gz file, or None."""
    path = Path(path)
    if not path.exists():
        return None
    opener = gzip.open if path.suffix == '.gz' else open
    with opener(path, 'rt') as fh:
        for line in fh:
            line = line.strip()
            if not line:
                continue
            rec = json.loads(line)
            if rec.get('r') == 'history':
                return rec
    return None


def history_path(case_id, variant, reference_dir=REFERENCE_DIR):
    return Path(reference_dir) / 'traces' / f'{case_id}.{variant}.history.jsonl.gz'


# --------------------------------------------------------------- comparisons

def compare_analog(ref_labels, ref_values, neo_labels, neo_values):
    """Labels in order and every reference value within the DC tolerances.

    Returns dict(ok, order_matches, failures). Tolerances are
    compare_kicad_models.compare_values' (RELTOL, VNTOL, ABSTOL), with every
    reference column required. A zero-column plot on both sides matches.
    """
    order = list(ref_labels) == list(neo_labels)
    if not ref_values and not neo_values:
        return dict(ok=order, order_matches=order, failures=[])
    ok, details = ckm.compare_values(neo_values, ref_values, external_only=False)
    failures = [d for d in details if not d.get('ok')]
    extra = sorted(set(neo_values) - set(ref_values))
    res = dict(ok=ok and order and not extra, order_matches=order,
               failures=failures[:DETAIL_LIMIT], compared=len(details))
    if extra:
        res['extra'] = extra[:DETAIL_LIMIT]
    if not order:
        res['reference_labels'] = list(ref_labels)[:DETAIL_LIMIT * 5]
        res['neospice_labels'] = list(neo_labels)[:DETAIL_LIMIT * 5]
    return res


def _entries(node):
    out = []
    for e in node.get('entries', []):
        out.append((float.fromhex(e['step']) if isinstance(e['step'], str) else float(e['step']),
                    bool(e['op']), e['val'], tuple(e.get('drv', ()))))
    return out


def compare_events(ref_hist, neo_hist):
    """Exact comparison of two history records, node by node name.

    Every node of either side must exist on the other with the same type and
    the same entries: step (as a double, bit for bit), op flag, value and
    per-driver values. The node order is reported separately.
    """
    ref_nodes = {n['name']: n for n in (ref_hist or {}).get('nodes', [])}
    neo_nodes = {n['name']: n for n in (neo_hist or {}).get('nodes', [])}
    missing = sorted(set(ref_nodes) - set(neo_nodes))
    extra = sorted(set(neo_nodes) - set(ref_nodes))
    differing = []
    for name in sorted(set(ref_nodes) & set(neo_nodes)):
        r, n = ref_nodes[name], neo_nodes[name]
        re_, ne_ = _entries(r), _entries(n)
        if r.get('type') != n.get('type') or re_ != ne_:
            differing.append(dict(node=name, ngspice=[list(map(_jsonable, e)) for e in re_][:5],
                                  neospice=[list(map(_jsonable, e)) for e in ne_][:5]))
    ref_order = [n['name'] for n in (ref_hist or {}).get('nodes', [])]
    neo_order = [n['name'] for n in (neo_hist or {}).get('nodes', [])]
    ok = not missing and not extra and not differing
    return dict(ok=ok, nodes=len(ref_nodes), missing=missing[:DETAIL_LIMIT],
                extra=extra[:DETAIL_LIMIT], differing=differing[:DETAIL_LIMIT],
                differing_count=len(differing), order_matches=ref_order == neo_order)


def _jsonable(v):
    if isinstance(v, float):
        return v.hex()
    if isinstance(v, tuple):
        return list(v)
    return v


def literal_dhi_nodes(hist):
    """Event nodes of a history record whose last name component is `$d_hi`:
    a plain-gate `$d_hi` input that ngspice 47 copied literally
    (udevices.c:2562-2567, 3982-3998, 4072-4085)."""
    out = []
    for n in (hist or {}).get('nodes', []):
        if n['name'].lower().rsplit('.', 1)[-1] == '$d_hi':
            vals = [e['val'] for e in n.get('entries', [])]
            out.append(dict(node=n['name'], values=vals))
    return out


# ---------------------------------------------------------- failure parity

ANALYSIS_KEYS = [
    (re.compile(r'singular matrix:\s+check node (\S+)'),
     lambda m: ['singular matrix', m.group(1)]),
    (re.compile(r'Too many analog/event-driven solution alternations'),
     lambda m: ['Too many analog/event-driven solution alternations']),
    (re.compile(r'iteration limit reached'), lambda m: ['iteration limit reached']),
    (re.compile(r'Convergence problems at node \(([^)]*)\)'),
     lambda m: ['Convergence problems at node (' + m.group(1) + ')']),
    (re.compile(r'ERROR parsing logicexp'), lambda m: ['ERROR parsing logicexp']),
    (re.compile(r'Too many iteration passes in event-driven circuits'),
     lambda m: ['Too many iteration passes in event-driven circuits']),
]


def analysis_failure_keys(ref):
    """The texts neospice must print for analysis-failure parity: one list of
    needles per distinct key message of ngspice 47's diagnostics. When none
    of the known messages occurs, the last diagnostic line is the key."""
    lines = [d['line'] for d in ref.get('diagnostics', {}).get('lines', [])]
    keys = []
    for line in lines:
        for rx, needles in ANALYSIS_KEYS:
            m = rx.search(line)
            if m:
                k = needles(m)
                if k not in keys:
                    keys.append(k)
    if not keys and lines:
        keys.append([lines[-1].strip()])
    return keys


def analysis_parity(ref, neo):
    """(parity, missing key lists) for an analysis failure."""
    if neo['completed']:
        return False, []
    text = (neo['stdout'] + '\n' + neo['stderr']).lower()
    missing = [k for k in analysis_failure_keys(ref)
               if not all(needle.lower() in text for needle in k)]
    return not missing and neo['returncode'] not in (0, None), missing


def front_end_parity(ref, neo):
    """(parity, detail) for a front-end failure, by compare_front_end's rules."""
    import compare_front_end as cfe
    kind, key = cfe.ngspice_failure(ref)
    if neo['completed'] or neo['returncode'] in (0, None):
        return False, dict(ngspice_failure=kind, ngspice_key=key)
    ok = cfe.neospice_matches(kind, key, neo['stdout'] + '\n' + neo['stderr'])
    detail = dict(ngspice_failure=kind, ngspice_key=key)
    if not ok and kind == 'utf8':
        # The reason compare_front_end records for this known difference.
        detail['known'] = ('UTF-8 check: neospice has no port of inpcom.c utf8_syntax_check, '
                           'so a library with bytes that are not UTF-8 is read on')
    return ok, detail


# ------------------------------------------------------------ classification

def classify(ref, neo, ref_hist, neo_hist):
    """One design-section-5 status for a case.

    `ref`: the reference.jsonl record. `neo`: dict(returncode, timed_out,
    stdout, stderr, completed, labels, values) of the neospice run (None when
    the case was not run). `ref_hist` / `neo_hist`: history records or None.
    Returns a dict with `status`, `reason` and the comparison details.
    """
    out = dict(status=None, reason=None)
    if ref['category'] == 'N/O':
        out.update(status='excluded_interface', reason='N/O interface device (no reference)')
        return out
    if neo is None:
        out.update(status='mismatch', reason='not_run')
        return out
    text = neo['stdout'] + '\n' + neo['stderr']
    unavailable = ENGINE_UNAVAILABLE in text
    if not ref['completed_op']:
        stage = ref.get('golden_last_stage') or ref.get('last_stage')
        out['ngspice_stage'] = stage
        if stage in FRONT_END_STAGES:
            ok, detail = front_end_parity(ref, neo)
            out.update(detail)
            out.update(status='front_end_failure_parity' if ok else 'mismatch',
                       reason=None if ok else ('neospice_completed' if neo['completed']
                                               else 'front_end_message_differs'))
            return out
        ok, missing = analysis_parity(ref, neo)
        ok = ok and not unavailable
        out['missing_messages'] = missing
        if ok:
            out.update(status='analysis_failure_parity')
        else:
            out.update(status='mismatch',
                       reason='event_simulation_unavailable' if unavailable else
                       'neospice_completed' if neo['completed'] else 'analysis_message_differs')
        return out
    if not neo['completed']:
        out.update(status='mismatch',
                   reason='event_simulation_unavailable' if unavailable else
                   'timeout' if neo.get('timed_out') else 'neospice_failed')
        return out
    ref_labels, ref_values = reference_values(ref)
    analog = compare_analog(ref_labels, ref_values, neo['labels'], neo['values'])
    events = (compare_events(ref_hist, neo_hist) if ref_hist is not None
              else dict(ok=False, reason='reference history missing'))
    out['analog'] = analog
    out['events'] = events
    if analog['ok'] and events['ok']:
        out['status'] = 'exact_match'
        return out
    dhi = literal_dhi_nodes(ref_hist)
    if dhi and not literal_dhi_nodes(neo_hist):
        out.update(status='reference_defect', reason='plain_gate_dhi',
                   evidence=dict(
                       rule='plain-gate $d_hi copied literally by ngspice 47 '
                            '(udevices.c:2562-2567,3982-3998,4072-4085) is an undriven '
                            'event node reading 0u (idndig.c:69-76); neospice connects it '
                            'to the high helper',
                       document='docs/evidence/mixed-signal/d_hi-defect.md',
                       ngspice_literal_nodes=dhi,
                       differing_event_nodes=[d['node'] for d in events.get('differing', [])],
                       differing_analog=[d['var'] for d in analog.get('failures', [])]))
        return out
    reasons = []
    if not analog['ok']:
        reasons.append('analog' if analog['order_matches'] else 'analog_columns')
    if not events['ok']:
        reasons.append('events')
    out.update(status='mismatch', reason='+'.join(reasons))
    return out


# ------------------------------------------- data files and eprint (phase 6)

def data_file_pairs(relatives, deck_dir):
    """(source, relative) pairs of a deck-list entry's `data_files`: paths
    relative to the deck's directory, copied at the same relative paths beside
    `in.cir` in the run directory (phase 6 plan decision D9;
    tools/check_trace_build.py data_file_pairs)."""
    pairs = []
    for relative in relatives or ():
        rel = Path(relative)
        if rel.is_absolute() or '..' in rel.parts:
            raise ValueError(f'data file path must be relative to the deck: {relative}')
        pairs.append((Path(deck_dir) / rel, rel))
    return pairs


def copy_data_files(pairs, work):
    for source, rel in pairs:
        target = Path(work) / rel
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, target)


EPRINT_START = '\n**** Results Data ****\n'
EPRINT_LAST = 'Transient analysis timestep backups:'


def eprint_span(text):
    """The `eprint` text of a stdout (xspice/evt/evtprint.c:183-301; phase 6
    plan decision D10): from `\\n**** Results Data ****` through the `\\n\\n`
    after the statistics, or None when the stdout holds none."""
    if text is None:
        return None
    i = text.find(EPRINT_START)
    if i < 0:
        return None
    k = text.find(EPRINT_LAST, i)
    end = text.find('\n', k) if k >= 0 else -1
    if end < 0:
        return text[i:]
    end += 1
    if text.startswith('\n\n', end):
        end += 2
    return text[i:end]


def eprint_errors(text):
    """The `ERROR - ` lines `eprint` writes to stderr (evtprint.c:148,166)."""
    return [ln.strip() for ln in (text or '').splitlines() if ln.startswith('ERROR - ')]


def compare_eprint(ng_stdout, ng_stderr, neo_stdout, neo_stderr):
    """The eprint text of both programs, byte for byte (D10). When ngspice
    printed no text, its `ERROR - ` lines must appear on neospice's stderr and
    neospice prints no text. Returns dict(ok, reason, ...)."""
    ng, neo = eprint_span(ng_stdout), eprint_span(neo_stdout)
    if ng is None:
        errors = eprint_errors(ng_stderr)
        missing = [e for e in errors if e not in (neo_stderr or '')]
        ok = neo is None and not missing
        return dict(ok=ok, ngspice_span=False, errors=errors, missing_errors=missing,
                    reason=None if ok else ('neospice printed results' if neo is not None
                                            else 'error text differs'))
    if neo == ng:
        return dict(ok=True, ngspice_span=True)
    la, lb = ng.splitlines(), (neo or '').splitlines()
    line = next((i for i, (x, y) in enumerate(zip(la, lb)) if x != y), min(len(la), len(lb)))
    return dict(ok=False, ngspice_span=True,
                reason='no neospice eprint text' if neo is None else 'text differs',
                first_line=line + 1, ngspice=la[line] if line < len(la) else None,
                neospice=lb[line] if line < len(lb) else None)


def eprint_command(command, nodes):
    """The neospice command of an eprint run: the case's command with
    `--eprint NODE,NODE...` (phase 6 plan decision U1)."""
    return list(command) + ['--eprint', ','.join(nodes)]


def gate_eprint(status, reason, eprint):
    """The case status after its eprint comparison: an eprint difference makes
    a mismatch, except in a reference-defect case, whose eprint golden comes
    from the defective run, and in an excluded-interface case, which is out of
    the comparison (the difference is then reported only)."""
    if eprint is None or eprint['ok']:
        return status, reason
    if status == 'excluded_interface':
        eprint['note'] = 'the case is outside the comparison; reported, not gated'
        return status, reason
    if status == 'reference_defect':
        eprint['note'] = ('the eprint golden comes from the run that shows the reference '
                          'defect; reported, not gated')
        return status, reason
    if status != 'mismatch':
        return 'mismatch', 'eprint'
    return status, f'{reason}+eprint' if reason else 'eprint'


# ------------------------------------------------------------------- running

def _run(cmd, work, timeout):
    try:
        proc = subprocess.run(cmd, cwd=work, capture_output=True, timeout=timeout)
        return (proc.returncode, False, proc.stdout.decode('utf-8', 'replace'),
                proc.stderr.decode('utf-8', 'replace'))
    except subprocess.TimeoutExpired:
        return None, True, '', 'timeout'


def run_neospice(case, ref, cli, timeout, keep=None):
    """Run one case; returns the `neo` dict of classify(). A case may carry
    `data_files` ((source, relative) pairs, copied into the run directory)
    and `eprint` (node names: a second run with `--eprint`, its output in
    `neo['eprint']`)."""
    work = Path(tempfile.mkdtemp(prefix='digref-'))
    try:
        (work / 'in.cir').write_bytes(case['text'])
        copy_data_files(case.get('data_files') or (), work)
        cmd, raw_name = neospice_command(cli, ref['invocation'],
                                         spiceinit=ref.get('spiceinit') or ())
        rc, timed_out, stdout, stderr = _run(cmd, work, timeout)
        parsed = neospice_values(work / raw_name) if rc == 0 else None
        neo_hist = read_history(work / 'events.json')
        neo = dict(returncode=rc, timed_out=timed_out, stdout=stdout, stderr=stderr,
                   completed=parsed is not None,
                   labels=parsed[0] if parsed else [], values=parsed[1] if parsed else {})
        if case.get('eprint'):
            erc, _, eout, eerr = _run(eprint_command(cmd, case['eprint']), work, timeout)
            neo['eprint'] = dict(returncode=erc, stdout=eout, stderr=eerr)
        if keep:
            dest = Path(keep) / f"{case['case_id']}.{case['variant']}"
            shutil.copytree(work, dest, dirs_exist_ok=True)
        return neo, neo_hist
    finally:
        shutil.rmtree(work, ignore_errors=True)


def compare_case(case, ref, cli, timeout, reference_dir=REFERENCE_DIR, keep=None):
    if ref['category'] == 'N/O':
        res = classify(ref, None, None, None)
        neo = None
    else:
        neo, neo_hist = run_neospice(case, ref, cli, timeout, keep)
        ref_hist = (read_history(history_path(ref['case_id'], ref['variant'], reference_dir))
                    if ref['completed_op'] else None)
        res = classify(ref, neo, ref_hist, neo_hist)
        if ref.get('eprint_stdout') is not None:
            # A reference record with eprint text (phase 6, D10).
            e = neo.get('eprint') or dict(stdout='', stderr='')
            res['eprint'] = compare_eprint(ref['eprint_stdout'], ref.get('eprint_stderr'),
                                           e['stdout'], e['stderr'])
            res['status'], res['reason'] = gate_eprint(res['status'], res['reason'],
                                                       res['eprint'])
    rec = dict(case_id=ref['case_id'], variant=ref['variant'], category=ref['category'],
               file=ref.get('file'), name=ref.get('name'), status=res.pop('status'),
               reason=res.pop('reason'), ngspice=dict(
                   completed_op=ref['completed_op'], stage=ref.get('golden_last_stage'),
                   status=ref.get('status')))
    if neo is not None:
        rec['neospice'] = dict(returncode=neo['returncode'], timed_out=neo['timed_out'],
                               completed=neo['completed'],
                               stderr_tail=neo['stderr'][-400:])
    rec.update(res)
    return rec


def summarize(records):
    by_status = Counter(r['status'] for r in records)
    by_cat = Counter((r['category'], r['status']) for r in records)
    by_cat_var = Counter((r['category'], r['variant'], r['status']) for r in records)
    reasons = Counter(r['reason'] for r in records if r['status'] == 'mismatch')
    return dict(cases=len(records),
                counts={s: by_status.get(s, 0) for s in STATUSES},
                by_category={f'{c}/{s}': n for (c, s), n in sorted(by_cat.items())},
                by_category_variant={f'{c}/{v}/{s}': n for (c, v, s), n in sorted(by_cat_var.items())},
                mismatch_reasons=dict(sorted(reasons.items(), key=lambda kv: str(kv[0]))))


def select(refs, case_filters=(), categories=(), variants=()):
    """Reference records chosen by `ID` / `ID.variant` filters, categories and
    variants (each empty = all), in file order."""
    out = []
    for r in refs:
        if categories and r['category'] not in categories:
            continue
        if variants and r['variant'] not in variants:
            continue
        if case_filters and not any(f == r['case_id'] or f == f"{r['case_id']}.{r['variant']}"
                                    for f in case_filters):
            continue
        out.append(r)
    return out


def load_reference(reference_dir=REFERENCE_DIR):
    with open(Path(reference_dir) / 'reference.jsonl') as fh:
        return [json.loads(line) for line in fh if line.strip()]


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--cli', type=Path, default=ROOT / 'build/neospice')
    ap.add_argument('--corpus', type=Path, default=Path(os.environ.get(
        'KICAD_MODELS', ROOT.parents[2] / 'third_party/KiCad-Spice-Library/Models'
        if (ROOT.parents[2] / 'third_party').exists() else ROOT / 'third_party/KiCad-Spice-Library/Models')))
    ap.add_argument('--manifest', type=Path, default=MANIFEST)
    ap.add_argument('--reference-dir', type=Path, default=REFERENCE_DIR)
    ap.add_argument('--case', action='append', default=[],
                    help='case ID or ID.variant (repeatable)')
    ap.add_argument('--case-list', type=Path, help='file of case IDs or ID.variant, one per line')
    ap.add_argument('--category', action='append', default=[], choices=('U', 'N/O', 'A'))
    ap.add_argument('--variant', action='append', default=[],
                    choices=('primary', 'isolated_driven'))
    ap.add_argument('--jobs', '-j', type=int, default=8)
    ap.add_argument('--timeout', type=float, default=DEFAULT_TIMEOUT)
    ap.add_argument('--limit', type=int, default=0)
    ap.add_argument('--out', type=Path, help='per-case JSONL')
    ap.add_argument('--summary', type=Path, help='summary JSON')
    ap.add_argument('--keep', type=Path, help='copy each run directory here')
    args = ap.parse_args(argv)
    cli = args.cli.resolve()
    if not cli.exists():
        ap.error(f'no neospice binary at {cli}')

    filters = list(args.case)
    if args.case_list:
        filters += [ln.split('#', 1)[0].strip() for ln in args.case_list.read_text().splitlines()
                    if ln.split('#', 1)[0].strip()]
    refs = select(load_reference(args.reference_dir), filters, args.category, args.variant)
    if filters:
        found = {r['case_id'] for r in refs} | {f"{r['case_id']}.{r['variant']}" for r in refs}
        unknown = [f for f in filters if f not in found]
        if unknown:
            ap.error(f'unknown case(s): {unknown[:5]}')
    if args.limit:
        refs = refs[:args.limit]

    cases = {}
    if any(r['category'] != 'N/O' for r in refs):
        import digital_reference_set as drs
        wanted = {(r['case_id'], r['variant']) for r in refs}
        built, _ = drs.build_cases(args.manifest, args.corpus, SCOPE, verify_inputs=False)
        for c in built:
            if (c['case_id'], c['variant']) in wanted:
                cases[(c['case_id'], c['variant'])] = c
    for r in refs:
        c = cases.get((r['case_id'], r['variant']))
        if r['category'] != 'N/O' and (c is None or c['netlist_sha256'] != r['netlist_sha256']):
            raise SystemExit(f"fixture differs from the reference run's: "
                             f"{r['case_id']}.{r['variant']}")

    def one(r):
        return compare_case(cases.get((r['case_id'], r['variant'])), r, cli, args.timeout,
                            args.reference_dir, args.keep)

    with ThreadPoolExecutor(max_workers=max(1, args.jobs)) as pool:
        records = list(pool.map(one, refs))
    summary = summarize(records)
    print(json.dumps(summary, indent=1))
    if args.out:
        with open(args.out, 'w') as fh:
            for rec in records:
                fh.write(json.dumps(rec, sort_keys=True, allow_nan=False, default=str) + '\n')
    if args.summary:
        args.summary.write_text(json.dumps(summary, indent=1) + '\n')
    for rec in [r for r in records if r['status'] == 'mismatch'][:5]:
        print(json.dumps(rec, default=str)[:600])
    return 1 if summary['counts']['mismatch'] else 0


if __name__ == '__main__':
    sys.exit(main())
