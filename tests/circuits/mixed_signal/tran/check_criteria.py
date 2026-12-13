#!/usr/bin/env python3
"""Check the acceptance criterion of each dedicated transient fixture.

Reads only the committed goldens (goldens/<deck>.trace.jsonl.gz, .stdout,
.stderr, .invocation.json, .raw) and reports, per deck, whether the criterion
stated in the deck header and in INDEX.md holds, with the measured detail.
Exit status 1 when a criterion that INDEX.md marks as reached does not hold,
or when a deck that INDEX.md marks as unreachable (zero_delay_param) reaches it.

Usage: check_criteria.py [-v] [deck ...]
"""
import gzip
import json
from pathlib import Path
import re
import struct
import sys

HERE = Path(__file__).resolve().parent
GOLD = HERE / 'goldens'


def f(x):
    return float.fromhex(x)


def trace(deck):
    with gzip.open(GOLD / f'{deck}.trace.jsonl.gz', 'rt') as fh:
        return [json.loads(line) for line in fh]


def text(deck, ext):
    return (GOLD / f'{deck}.{ext}').read_text(errors='replace')


def status(deck):
    return json.loads(text(deck, 'invocation.json'))['exit_status']


def raw_times(deck):
    d = (GOLD / f'{deck}.raw').read_bytes()
    i = d.index(b'Binary:\n') + 8
    nvars = int(re.search(rb'No. Variables: (\d+)', d).group(1))
    npts = int(re.search(rb'No. Points: (\d+)', d).group(1))
    return [struct.unpack('<d', d[i + k * nvars * 8:i + k * nvars * 8 + 8])[0]
            for k in range(npts)]


def passes(recs):
    """Yield (evt_step, anal, [node_eval records]) per iter_begin/iter_end."""
    cur = None
    for r in recs:
        if r['r'] == 'iter_begin':
            cur = (r['evt_step'], r['anal'], [])
        elif r['r'] == 'node_eval' and cur:
            cur[2].append(r)
        elif r['r'] == 'iter_end' and cur:
            yield cur
            cur = None


def simultaneous_edges():
    best = None
    for step, anal, evs in passes(trace('simultaneous_edges')):
        ch = [e['name'] for e in evs if e['changed']]
        if anal == 'TRAN' and step != '0x0p+0' and len(ch) >= 2:
            best = best or (step, ch)
    return best is not None, f'evt_step {best[0]}: node_eval changes {best[1]}' if best else ''


def zero_delay_param():
    err = text('zero_delay_param', 'stderr')
    m = re.search(r"Value 0 below limit 1e-12 for parameter 'rise_delay' of model 'buf1'\.", err)
    # Not reached: ngspice 47 warns and runs the transient to completion.
    return (status('zero_delay_param') == 0 and m is not None,
            f'exit {status("zero_delay_param")}, warning only: {m.group(0) if m else "missing"}')


def inertial_cancel():
    recs = trace('inertial_cancel')
    sched = {}
    for r in recs:
        if r['r'] == 'post_output' and r['src'] == 'schedule' and r['splice']:
            sched[r['inst']] = sched.get(r['inst'], 0) + 1
    return sched.get('abi', 0) > 0 and 'abp' not in sched, f'schedule/splice posts per instance {sched}'


def contention():
    vals = [(e['val']) for _, _, evs in passes(trace('contention')) for e in evs
            if e['name'] == 'bus' and e['changed']]
    ok = 'Us' in vals and any(v in ('0s', '1s') for v in vals[vals.index('Us') + 1:])
    return ok, f'bus values {vals[:12]}'


def hysteresis():
    recs = trace('hysteresis')
    vals = [e['val'] for _, _, evs in passes(recs) for e in evs if e['name'] == 'din' and e['changed']]
    perm = sum(1 for r in recs if r['r'] == 'perm_bkpt' and r['path'] == 'set')
    return 'Us' in vals and perm > 0, f'din values {vals}, perm_bkpt set {perm}'


def backup_removing(recs):
    posts, hits = [], 0
    for r in recs:
        if r['r'] == 'accept':
            posts = []
        elif r['r'] == 'post_output':
            posts.append(r)
        elif r['r'] == 'backup':
            if any(f(p['posted']) > f(r['time']) for p in posts):
                hits += 1
    return hits


def rejected_steps():
    recs = trace('rejected_steps')
    out = {}
    for r in recs:
        if r['r'] == 'tran_step':
            out[r['outcome']] = out.get(r['outcome'], 0) + 1
    hits = backup_removing(recs)
    return out.get('trunc_reject', 0) > 0 and hits > 0, \
        f'outcomes {out}, backups removing a queued output {hits}, nonconv {out.get("nonconv", 0)}'


def dac_ramp_breaks():
    recs = trace('dac_ramp_breaks')
    perm = sum(1 for r in recs if r['r'] == 'perm_bkpt' and r['path'] == 'set')
    sb = {}
    for r in recs:
        if r['r'] == 'set_break':
            sb[r['result']] = sb.get(r['result'], 0) + 1
    return perm > 0 and (sb.get('replace', 0) + sb.get('insert', 0)) > 0, \
        f'perm_bkpt set {perm}, set_break {sb}'


def osc_breakpoints():
    recs = trace('osc_breakpoints')
    tb = [r for r in recs if r['r'] == 'temp_bkpt' and r['reason'] == 'set']
    pb = [r for r in recs if r['r'] == 'tran_step' and r['outcome'] == 'past_breakpoint']
    return bool(tb) and bool(pb), f'temp_bkpt set {len(tb)}, past_breakpoint {len(pb)}'


def osc_forced_zero_delay():
    z = [r for r in trace('osc_forced_zero_delay')
         if r['r'] == 'post_output' and r['inst'] == 'aosc' and r['delay'] == '0x0p+0'
         and f(r['time']) > 0]
    return bool(z), f'post_output delay 0x0p+0 at time {z[0]["time"] if z else None}'


def ramptime(deck, rt, short):
    recs = trace(deck)
    first_op = next(i for i, r in enumerate(recs) if r['r'] == 'op_begin')
    sb = [r for r in recs[:first_op] if r['r'] == 'set_break' and abs(f(r['time']) - rt) <= 1e-12 * rt]
    plan = [r for r in recs if r['r'] == 'tran_plan' and abs(f(r['brk0']) - rt) <= 1e-12 * rt]
    ok = bool(sb) and (bool(plan) if short else True)
    return ok, f'set_break before op_begin {[x["result"] for x in sb]}, tran_plan brk0 == ramptime: {len(plan)}'


def feedback_divider():
    recs = trace('feedback_divider')
    ch = {}
    for _, anal, evs in passes(recs):
        for e in evs:
            if anal == 'TRAN' and e['changed']:
                ch[e['name']] = ch.get(e['name'], 0) + 1
    events = sum(1 for r in recs if r['r'] == 'tran_event')
    return ch.get('dq', 0) >= 10 and ch.get('dr3', 0) >= 20, \
        f'TRAN node changes {ch}, event passes {events}'


def ff_ic():
    exp = {'0': ('0s', '1s'), '1': ('1s', '0s'), '2': ('Us', 'Us')}
    seen = {}
    for r in trace('ff_ic'):
        if r['r'] == 'dc_output' and r['inst'].startswith('a') and r['inst'] != 'abr':
            seen.setdefault(r['inst'], []).append(r['val'])
    ok = True
    for inst, vals in seen.items():
        ic = inst[-1]
        ok = ok and tuple(vals[:2]) == exp[ic]
    return ok and len(seen) == 18, f'{len(seen)} instances; ic=0 -> 0/1, ic=1 -> 1/0, ic=2 -> U/U'


def async_set_reset():
    recs = trace('async_set_reset')
    for i, r in enumerate(recs):
        if r['r'] != 'iter_begin' or r['anal'] != 'TRAN':
            continue
        j, names, calls, posts = i + 1, {}, [], []
        while recs[j]['r'] != 'iter_end':
            x = recs[j]
            if x['r'] == 'node_eval' and x['changed']:
                names[x['name']] = x['val']
            if x['r'] == 'inst_call':
                calls.append(x['name'])
            if x['r'] == 'post_output' and x['src'] == 'output':
                posts.append((x['inst'], x['val']))
            j += 1
        if names.get('ds') == '1s' and names.get('dr') == '1s':
            ok = calls == ['adff', 'ajk', 'adl', 'asl', 'atf', 'asf']
            return ok, f'one pass, ds=dr=1s, call order {calls}, outputs posted {posts}'
    return False, 'no pass with ds and dr both rising'


def uic():
    t = raw_times('uic')
    return t[0] > 0, f'{len(t)} raw points, first time {t[0]:g}'


def tstart():
    t = raw_times('tstart')
    h = [r for r in trace('tstart') if r['r'] == 'history'][0]
    early = [e for n in h['nodes'] for e in n['entries'] if f(e['step']) < 40e-9 and f(e['step']) > 0]
    return t[0] == 40e-9, f'{len(t)} raw points, first time {t[0]:g}, history entries in (0, tstart): {len(early)}'


def noopalter_delays():
    recs = trace('noopalter_delays')
    ib = [(i, r) for i, r in enumerate(recs) if r['r'] == 'iter_begin']
    te = next(i for i, r in enumerate(recs) if r['r'] == 'tran_event')
    hit = [r for i, r in ib if r['anal'] == 'TRAN' and r['evt_step'] == '0x0p+0' and i < te]
    oa = [r for r in recs if r['r'] == 'op_alter']
    return bool(hit), f'TRAN iter_begin at time 0 before first tran_event: {len(hit)}; op_alter {[r["exit"] for r in oa]}'


def op_then_tran():
    recs = trace('op_then_tran')
    seq = [(r['r'], r.get('name')) for r in recs if r['r'] in ('analysis', 'op_begin')]
    return seq == [('analysis', 'dcop'), ('op_begin', None), ('analysis', 'tran'), ('op_begin', None)], f'{seq}'


def tmax(deck, tmax_value, small):
    d = [f(r['delta']) for r in trace(deck) if r['r'] == 'tran_plan']
    if small:
        ok = max(d) <= tmax_value * 1.0000001
    else:
        # Steps are bounded by events and breakpoints well below TMAX, and
        # exceed the small-TMAX clamp.
        ok = 4 * 0.5e-9 < max(d) < tmax_value
    return ok, f'tran_plan: {len(d)} plans, max delta {max(d):.4g}, min {min(d):.4g}'


def gear_xtrtol():
    return 'Override trtol to 3' in text('gear_xtrtol', 'stdout') + text('gear_xtrtol', 'stderr'), 'message in stdout'


def bidi_tran():
    modes = set()
    for r in trace('bidi_tran'):
        if r['r'] == 'analog_call' and r['name'] == 'abidi' and r['anal'] == 'TRAN':
            drive = r['out'][0] != '0x0p+0'
            modes.add((r['ev_in'][1], drive))
    return ('0s', True) in modes and ('1s', False) in modes, f'(dir, driving) seen: {sorted(modes)}'


def timestep_too_small():
    out = {}
    for r in trace('timestep_too_small'):
        if r['r'] == 'tran_step':
            out[r['outcome']] = out.get(r['outcome'], 0) + 1
    err = text('timestep_too_small', 'stderr')
    return (out.get('too_small', 0) == 1 and status('timestep_too_small') == 1 and 'Timestep too small' in err,
            f'exit {status("timestep_too_small")}, outcomes {out}')


def op_failure():
    err = text('op_failure', 'stderr')
    return (status('op_failure') == 1 and
            'Finding the operating point for transient simulation failed' in err,
            f'exit {status("op_failure")}, message present')


def vnam_input():
    ins = [f(r['in'][0]) for r in trace('vnam_input')
           if r['r'] == 'analog_call' and r['name'] == 'aadc']
    d = (GOLD / 'vnam_input.raw').read_bytes()
    i = d.index(b'Binary:\n') + 8
    names = re.findall(rb'\t\d+\t(\S+)\t', d[:i])
    nvars, npts = len(names), int(re.search(rb'No. Points: (\d+)', d).group(1))
    vals = struct.unpack(f'<{nvars * npts}d', d[i:i + nvars * npts * 8])
    vo = vals[names.index(b'v(o)')::nvars]
    return (min(ins) <= -2e-3 and min(vo) == 0.0 and max(vo) == 1.0,
            f'aadc input min {min(ins):g}, v(o) {min(vo):g} to {max(vo):g}')


CHECKS = {
    'simultaneous_edges': simultaneous_edges,
    'zero_delay_param': zero_delay_param,
    'inertial_cancel': inertial_cancel,
    'contention': contention,
    'hysteresis': hysteresis,
    'rejected_steps': rejected_steps,
    'dac_ramp_breaks': dac_ramp_breaks,
    'osc_breakpoints': osc_breakpoints,
    'osc_forced_zero_delay': osc_forced_zero_delay,
    'ramptime_short': lambda: ramptime('ramptime_short', 20e-9, True),
    'ramptime_long': lambda: ramptime('ramptime_long', 500e-9, False),
    'feedback_divider': feedback_divider,
    'ff_ic': ff_ic,
    'async_set_reset': async_set_reset,
    'uic': uic,
    'tstart': tstart,
    'noopalter_delays': noopalter_delays,
    'op_then_tran': op_then_tran,
    'tmax_small': lambda: tmax('tmax_small', 0.5e-9, True),
    'tmax_large': lambda: tmax('tmax_large', 200e-9, False),
    'gear_xtrtol': gear_xtrtol,
    'bidi_tran': bidi_tran,
    'timestep_too_small': timestep_too_small,
    'op_failure': op_failure,
    'vnam_input': vnam_input,
}

# Decks whose planned criterion ngspice 47 cannot reach; the check asserts the
# documented alternative outcome instead (see INDEX.md).
NOT_REACHED = {'zero_delay_param'}


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('-')]
    verbose = '-v' in sys.argv
    failed = 0
    for name, fn in CHECKS.items():
        if args and name not in args:
            continue
        ok, detail = fn()
        tag = 'OK  ' if ok else 'FAIL'
        failed += not ok
        print(f'{tag} {name}' + (f': {detail}' if verbose or not ok else ''))
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
