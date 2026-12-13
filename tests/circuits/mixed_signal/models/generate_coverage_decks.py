#!/usr/bin/env python3
"""Generate coverage decks + replay C++ entries. usage: gen.py kind seed outdir"""
import random, sys, re

def hexf(s):
    m = re.fullmatch(r'([0-9.]+)([nmp]?)', s)
    v = float(m.group(1)) * {'': 1, 'n': 1e-9, 'p': 1e-12, 'm': 1e-3}[m.group(2)]
    return float(repr(v)).hex() if False else v.hex()

def hx(v):
    return v.hex()

def wave(rng, tend, gaps, weights, slew=(0.3e-9, 1.2e-9)):
    levels = [0, 5, 2.5]
    cur = rng.choices(levels, weights)[0]
    pts = [(0.0, cur)]
    t = rng.uniform(1e-9, 4e-9)
    while True:
        g = rng.choice(gaps)
        t += rng.uniform(*g)
        if t > tend - 3e-9: break
        new = rng.choices(levels, weights)[0]
        if new == cur: continue
        s = rng.uniform(*slew)
        pts.append((t, cur)); pts.append((t + s, new)); cur = new; t += s
    pts.append((tend, cur))
    return pts

def pwl(name, pts):
    return f"v{name} {name} 0 pwl(" + " ".join(f"{t:.4e} {v:g}" for t, v in pts) + ")"

def fmt_ports(ports):  # deck text for a connection
    return ports

def delay(rng, lo, hi):
    return f"{rng.uniform(lo, hi):.2f}n"

class Inst:
    def __init__(s, name, mtype, conns, params, vec=None):
        s.name, s.mtype, s.conns, s.params, s.vec = name, mtype, conns, params, vec
    # conns: list of lists of (node, inv) or [] for null; vec: indices of connections that are vectors

def deck_text(inst):
    parts = []
    for i, c in enumerate(inst.conns):
        if not c: parts.append("null"); continue
        txt = " ".join(("~" if inv else "") + n for n, inv in c)
        if inst.vec and i in inst.vec: txt = "[" + txt + "]"
        parts.append(txt)
    return f"{inst.name} {' '.join(parts)} m{inst.name[1:]}\n.model m{inst.name[1:]} {inst.mtype} (" + " ".join(f"{k}={v}" for k, v in inst.params) + ")"

def cpp_value(v):
    if v == "true": return (1.0).hex().replace("0x1.0p+0", "0x1.0000000000000p+0")
    m = re.fullmatch(r'(-?[0-9.]+)([nmp]?)', v)
    x = float(m.group(1)) * {'': 1, 'n': 1e-9, 'p': 1e-12, 'm': 1e-3}[m.group(2)]
    return x.hex()

def cpp_hex(x):
    h = x.hex()
    # python: '0x1.0000000000000p+0' already padded; zero -> 0x0.0p+0 as in existing goldens
    return h

def cpp_entry(inst):
    ports = []
    for c in inst.conns:
        ports.append("{" + ",".join(f'd("{n}"' + (", true" if inv else "") + ")" for n, inv in c) + "}")
    params = ", ".join('{"%s", %s}' % (k, cpp_hex(float(1.0) if v == "true" else _num(v))) for k, v in inst.params)
    return f'            model("{inst.name}", "{inst.mtype}", {{{",".join(ports)}}}, {{{params}}})'

def _num(v):
    # INPevaluate: mantissa digits as an integer times pow(10, decimal exponent + scale exponent)
    import math
    m = re.fullmatch(r'([0-9]+)(?:\.([0-9]*))?([nmpu]?)', v)
    ip, fp, sc = m.group(1), m.group(2) or '', m.group(3)
    mant = float(int(ip + fp))
    e = -len(fp) + {'': 0, 'n': -9, 'p': -12, 'm': -3, 'u': -6}[sc]
    return mant * math.pow(10.0, e)

def build_seq(rng):
    tend = 450e-9
    sigs = ['clk', 'dat', 'jj', 'kk', 'en', 'ss', 'rr', 'set', 'rst', 'sr', 'hi', 'rb', 'lo', 'sp', 'dp', 'rq']
    waves = {}
    for s in sigs:
        gaps = [(1e-9, 3e-9), (4e-9, 12e-9), (8e-9, 30e-9)]
        w = [0.4, 0.4, 0.2]
        if s == 'clk': gaps = [(6e-9, 14e-9), (10e-9, 25e-9)]; w = [0.45, 0.45, 0.1]
        if s in ('set', 'rst', 'sr'): gaps = [(8e-9, 40e-9), (3e-9, 10e-9)]; w = [0.5, 0.35, 0.15]
        if s in ('jj', 'kk'): w = [0.35, 0.3, 0.35]
        waves[s] = wave(rng, tend, gaps, w)
    # hi holds set high for the whole run; rb starts in the unknown band, rises, then falls
    waves['hi'] = [(0.0, 5), (tend, 5)]
    waves['rb'] = [(0.0, 2.5), (40e-9, 2.5), (40.8e-9, 5), (120e-9, 5), (120.8e-9, 0), (tend, 0)]
    waves['lo'] = [(0.0, 0), (tend, 0)]
    # latch scenario: set pulse with enable high, data rise while the output is already high, then a
    # reset pulse and a data fall while the output is already low
    waves['sp'] = [(0.0, 0), (20e-9, 0), (20.8e-9, 5), (40e-9, 5), (40.8e-9, 0), (tend, 0)]
    waves['dp'] = [(0.0, 0), (60e-9, 0), (60.8e-9, 5), (100e-9, 5), (100.8e-9, 0), (tend, 0)]
    waves['rq'] = [(0.0, 0), (80e-9, 0), (80.8e-9, 5), (90e-9, 5), (90.8e-9, 0), (tend, 0)]
    insts = []
    n = 100
    def port(sig, inv_p=0.25):
        return [(f"d_{sig}", rng.random() < inv_p)]
    def maybe_null(sig, p=0.2):
        return [] if rng.random() < p else port(sig)
    for kind in ('d_dff', 'd_jkff', 'd_dlatch', 'd_srlatch'):
        for k in range(10):
            tie = k >= 7     # set and reset share the same net so they change together
            sn = 'sr' if tie else 'set'; rn = 'sr' if tie else 'rst'
            sc = port(sn) if tie or rng.random() > 0.15 else []
            rc = port(rn) if tie or rng.random() > 0.15 else []
            outs = [[(f"q{n}", False)], [(f"qn{n}", False)]]
            if rng.random() < 0.12: outs[0] = []
            elif rng.random() < 0.12: outs[1] = []
            ic = rng.choice([0, 1, 2, 2])
            if kind == 'd_dff':
                conns = [port('dat'), port('clk'), sc, rc] + outs
                names = ['clk_delay', 'set_delay', 'reset_delay']
            elif kind == 'd_jkff':
                conns = [port('jj'), port('kk'), port('clk'), sc, rc] + outs
                names = ['clk_delay', 'set_delay', 'reset_delay']
            elif kind == 'd_dlatch':
                conns = [port('dat'), port('en'), sc, rc] + outs
                names = ['data_delay', 'enable_delay', 'set_delay', 'reset_delay']
            else:
                conns = [port('ss'), port('rr'), port('en'), sc, rc] + outs
                names = ['sr_delay', 'enable_delay', 'set_delay', 'reset_delay']
            params = [(nm, delay(rng, 1.0, 6.0)) for nm in names] + [('ic', str(ic)), ('rise_delay', delay(rng, 1.0, 6.0)), ('fall_delay', delay(rng, 1.0, 6.0))]
            insts.append(Inst(f"a{n}", kind, conns, params))
            n += 1
    for ic in (0, 1):
        conns = [[('d_dp', False)], [('d_hi', False)], [('d_sp', False)], [('d_rq', False)], [(f"q{n}", False)], [(f"qn{n}", False)]]
        params = [(nm, delay(rng, 1.0, 6.0)) for nm in ('data_delay', 'enable_delay', 'set_delay', 'reset_delay')] + [('ic', str(ic)), ('rise_delay', delay(rng, 1.0, 6.0)), ('fall_delay', delay(rng, 1.0, 6.0))]
        insts.append(Inst(f"a{n}", 'd_dlatch', conns, params)); n += 1
    # set held high from the start while reset starts unknown and then rises: ic=2 gives an unknown
    # output that the reset change finds already unknown (and the mirror image with set and reset swapped)
    for kind in ('d_dff', 'd_jkff', 'd_dlatch', 'd_srlatch'):
        for swap in (False, True):
            sc, rc = ([('d_hi', False)], [('d_rb', False)])
            if swap: sc, rc = rc, sc
            outs = [[(f"q{n}", False)], [(f"qn{n}", False)]]
            if kind == 'd_dff': conns = [port('dat'), port('clk'), sc, rc] + outs; names = ['clk_delay', 'set_delay', 'reset_delay']
            elif kind == 'd_jkff': conns = [port('jj'), port('kk'), port('clk'), sc, rc] + outs; names = ['clk_delay', 'set_delay', 'reset_delay']
            elif kind == 'd_dlatch': conns = [port('dat'), [('d_lo', False)], sc, rc] + outs; names = ['data_delay', 'enable_delay', 'set_delay', 'reset_delay']
            else: conns = [port('ss'), port('rr'), port('en'), sc, rc] + outs; names = ['sr_delay', 'enable_delay', 'set_delay', 'reset_delay']
            params = [(nm, delay(rng, 1.0, 6.0)) for nm in names] + [('ic', '2'), ('rise_delay', delay(rng, 1.0, 6.0)), ('fall_delay', delay(rng, 1.0, 6.0))]
            insts.append(Inst(f"a{n}", kind, conns, params))
            n += 1
    return tend, sigs, waves, insts

def ff_conns(kind, rng, port, sc, rc, outs, tsig='tt', ssig='ss', rsig='rr', csig='clk'):
    # d_tff: t clk set reset out Nout; d_srff: s r clk set reset out Nout
    if kind == 'd_tff':
        return [port(tsig), port(csig), sc, rc] + outs
    return [port(ssig), port(rsig), port(csig), sc, rc] + outs

FF_DELAYS = ['clk_delay', 'set_delay', 'reset_delay']

def build_tsr(rng):
    tend = 450e-9
    sigs = ['clk', 'tt', 'ss', 'rr', 'set', 'rst', 'sr', 'hi', 'rb', 'lo']
    waves = {}
    for s in sigs:
        gaps = [(1e-9, 3e-9), (4e-9, 12e-9), (8e-9, 30e-9)]
        w = [0.4, 0.4, 0.2]
        if s == 'clk': gaps = [(6e-9, 14e-9), (10e-9, 25e-9)]; w = [0.45, 0.45, 0.1]
        if s in ('set', 'rst', 'sr'): gaps = [(8e-9, 40e-9), (3e-9, 10e-9)]; w = [0.5, 0.35, 0.15]
        if s in ('tt', 'ss', 'rr'): w = [0.35, 0.3, 0.35]
        waves[s] = wave(rng, tend, gaps, w)
    # hi holds set high for the whole run; rb starts in the unknown band, rises, then falls
    waves['hi'] = [(0.0, 5), (tend, 5)]
    waves['rb'] = [(0.0, 2.5), (40e-9, 2.5), (40.8e-9, 5), (120e-9, 5), (120.8e-9, 0), (tend, 0)]
    waves['lo'] = [(0.0, 0), (tend, 0)]
    insts = []
    n = 100
    def port(sig, inv_p=0.25):
        return [(f"d_{sig}", rng.random() < inv_p)]
    for kind in ('d_tff', 'd_srff'):
        for k in range(14):
            tie = k >= 10    # set and reset share the same net so they change together
            sn = 'sr' if tie else 'set'; rn = 'sr' if tie else 'rst'
            sc = port(sn) if tie or rng.random() > 0.15 else []
            rc = port(rn) if tie or rng.random() > 0.15 else []
            outs = [[(f"q{n}", False)], [(f"qn{n}", False)]]
            if rng.random() < 0.12: outs[0] = []
            elif rng.random() < 0.12: outs[1] = []
            ic = rng.choice([0, 1, 2, 2])
            conns = ff_conns(kind, rng, port, sc, rc, outs)
            params = [(nm, delay(rng, 1.0, 6.0)) for nm in FF_DELAYS] + [('ic', str(ic)), ('rise_delay', delay(rng, 1.0, 6.0)), ('fall_delay', delay(rng, 1.0, 6.0))]
            insts.append(Inst(f"a{n}", kind, conns, params))
            n += 1
    # set held high from the start while reset starts unknown and then rises: ic=2 gives an unknown
    # output that the reset change finds already unknown (and the mirror image with set and reset swapped)
    for kind in ('d_tff', 'd_srff'):
        for swap in (False, True):
            sc, rc = ([('d_hi', False)], [('d_rb', False)])
            if swap: sc, rc = rc, sc
            outs = [[(f"q{n}", False)], [(f"qn{n}", False)]]
            conns = ff_conns(kind, rng, port, sc, rc, outs)
            params = [(nm, delay(rng, 1.0, 6.0)) for nm in FF_DELAYS] + [('ic', '2'), ('rise_delay', delay(rng, 1.0, 6.0)), ('fall_delay', delay(rng, 1.0, 6.0))]
            insts.append(Inst(f"a{n}", kind, conns, params))
            n += 1
    return tend, sigs, waves, insts

# Directed sequence: one row per 10 ns step, the levels (0, 1 or U) the
# signals take at that step. Signals not named keep their level.
TSR_STEP = 10e-9
TSR_SCRIPT = [
    # step: changes                         # d_srff (s, r) / d_tff (t) expectation
    {},                                     # 0: all 0, out = ic
    {'ss': '1', 'tt': '1'},                 # 1
    {'clk': '1', 'sset': '1'},              # 2: S=1 R=0 -> 1; T=1 toggles; sharp set -> 1
    {'clk': '0'},                           # 3: inactive edge
    {'ss': '0', 'tt': '0', 'srst': '1'},    # 4: sharp reset with sharp set high -> U
    {'clk': '1'},                           # 5: S=R=0 / T=0 hold (output same as before)
    {'clk': '0', 'rr': '1', 'tt': '1', 'srst': '0'},  # 6: sharp reset release with sharp set high: U -> 1
    {'clk': '1'},                           # 7: S=0 R=1 -> 0; T=1 toggles
    {'clk': '0', 'ss': '1', 'tt': 'U', 'srst': '1'},  # 8: sharp reset -> U
    {'clk': '1'},                           # 9: S=R=1 -> U; T=U -> U
    {'clk': '0', 'sset': '0'},              # 10: sharp set release with sharp reset high: U -> 0
    {'clk': '1'},                           # 11: U again, output same as before
    {'clk': '0', 'ss': 'U', 'rr': '0', 'tt': '1', 'srst': '0'},  # 12
    {'clk': '1'},                           # 13: S=U -> U; T=1 toggles U (stays U)
    {'clk': '0', 'ss': '0', 'rr': 'U', 'tt': '0'},  # 14
    {'clk': '1'},                           # 15: R=U -> U; T=0 holds U
    {'clk': 'U', 'ss': '1', 'rr': '0', 'tt': '1', 'sset': '1'},  # 16: clock to unknown (inactive); sharp set with the d_tff output already 1
    {'clk': '1'},                           # 17: U -> 1 is an active edge: S=1 -> 1; T toggles U
    {'clk': '0', 'set': '1'},               # 18: set with output 1 (already set) / U -> 1
    {'set': '0', 'sset': '0'},              # 19: set release, output remains
    {'rst': '1'},                           # 20: reset -> 0
    {'set': '1'},                           # 21: set with reset high -> U
    {'set': '0'},                           # 22: set release with reset high -> 0 (reset condition)
    {'rst': '0'},                           # 23: reset release, output remains
    {'set': '1'},                           # 24: -> 1
    {'rst': '1'},                           # 25: reset with set high -> U
    {'rst': '0'},                           # 26: reset release with set high -> 1 (set condition)
    {'clk': '1'},                           # 27: clock blocked by set (data-change branch)
    {'ss': '0', 'rr': '1', 'tt': '0'},      # 28: data change only
    {'clk': '0'},                           # 29: clock blocked by set
    {'set': 'U'},                           # 30: set unknown, reset low: output kept
    {'rst': '1'},                           # 31: reset with set unknown -> 0
    {'set': '0'},                           # 32: set release with reset high, output already 0
    {'set': 'U'},                           # 33: set unknown with reset high -> 0 (already 0)
    {'rst': 'U'},                           # 34: reset unknown, set unknown: output kept
    {'set': '1'},                           # 35: set with reset unknown -> 1
    {'rst': '1'},                           # 36: reset with set high -> U
    {'rst': 'U'},                           # 37: reset unknown with set high -> 1
    {'rst': '0'},                           # 38: reset release with set high, output already 1
    {'set': '0'},                           # 39
    {'rst': '1'},                           # 40: reset -> 0
    {'rst': '0'},                           # 41
    {'rst': '1'},                           # 42: reset with output already 0
    {'rst': '0', 'set': 'U'},               # 43
    {'rst': 'U'},                           # 44: reset unknown with set unknown
    {'set': '0', 'rst': '0'},               # 45
    {'ss': '1', 'rr': '1', 'tt': 'U'},      # 46
    {'clk': '1'},                           # 47: -> U
    {'clk': '0', 'sr': '1'},                # 48: tied set and reset rise together with output U
    {'sr': 'U'},                            # 49
    {'sr': '1'},                            # 50
    {'sr': '0'},                            # 51
    {'ss': '0', 'rr': '1', 'tt': '1'},      # 52
    {'clk': '1'},                           # 53
    {'clk': '0', 'sr': '1'},                # 54: tied set and reset rise with output 0 / 1
    {'sr': '0'},                            # 55
    {},                                     # 56
]
TSR_LEVEL = {'0': 0, '1': 5, 'U': 2.5}
# A 0 <-> 5 V ramp crosses the adc1 unknown band, so a set or reset that
# falls from 1 passes through U first and the release never finds the output
# still unknown. sset and srst go through adc2 (in_low = in_high), which has
# no unknown band, so they switch directly between 0 and 1.
TSR_SHARP = ('sset', 'srst')

def build_tsrd(rng):
    nsteps = len(TSR_SCRIPT)
    tend = (nsteps + 1) * TSR_STEP
    sigs = ['clk', 'tt', 'ss', 'rr', 'set', 'rst', 'sr', 'hi', 'rb', 'sset', 'srst']
    waves = {}
    for s in ('clk', 'tt', 'ss', 'rr', 'set', 'rst', 'sr', 'sset', 'srst'):
        cur = 0
        pts = [(0.0, 0)]
        for k, row in enumerate(TSR_SCRIPT):
            if s in row and TSR_LEVEL[row[s]] != cur:
                t = k * TSR_STEP
                new = TSR_LEVEL[row[s]]
                pts.append((t, cur)); pts.append((t + 0.4e-9, new)); cur = new
        pts.append((tend, cur))
        waves[s] = pts
    waves['hi'] = [(0.0, 5), (tend, 5)]
    waves['rb'] = [(0.0, 2.5), (40e-9, 2.5), (40.4e-9, 5), (120e-9, 5), (120.4e-9, 0), (tend, 0)]
    insts = []
    n = 100
    def port(sig):
        return [(f"d_{sig}", False)]
    def params(ic):
        return [(nm, delay(rng, 1.0, 4.0)) for nm in FF_DELAYS] + [('ic', str(ic)), ('rise_delay', delay(rng, 1.0, 4.0)), ('fall_delay', delay(rng, 1.0, 4.0))]
    def add(kind, sc, rc, ic):
        # every instance three times: both outputs, out NULL, Nout NULL
        nonlocal n
        for nul in (None, 0, 1):
            outs = [[(f"q{n}", False)], [(f"qn{n}", False)]]
            if nul is not None: outs[nul] = []
            insts.append(Inst(f"a{n}", kind, ff_conns(kind, rng, port, sc, rc, outs), params(ic))); n += 1
    for kind in ('d_tff', 'd_srff'):
        # the scripted sequence with all three ic values
        for ic in (0, 1, 2):
            add(kind, port('set'), port('rst'), ic)
        # NULL set and reset: only the clock path
        add(kind, [], [], 1)
        # set and reset without an unknown band (adc2): releases that find the output unknown
        add(kind, port('sset'), port('srst'), 0)
        # set and reset on one net (they change together)
        add(kind, port('sr'), port('sr'), 0)
        # set held high, reset unknown then high then low, ic=2 (and the mirror image)
        add(kind, port('hi'), port('rb'), 2)
        add(kind, port('rb'), port('hi'), 2)
    return tend, sigs, waves, insts

NTRI = 40
def build_ine(rng):
    tend = 400e-9
    sigs = [f"p{i}" for i in range(6)]
    waves = {}
    for s in sigs:
        gaps = [(0.5e-9, 3e-9), (1e-9, 6e-9), (3e-9, 12e-9)]
        waves[s] = wave(rng, tend, gaps, [0.35, 0.35, 0.3], slew=(0.2e-9, 1.0e-9))
    insts = []
    n = 100
    for kind in ('d_and', 'd_nand'):
        for k in range(24):
            sz = rng.choice([2, 2, 3, 4])
            ins = rng.sample(sigs, sz)
            conns = [[(f"d{p[1:]}", False) for p in ins], [(f"y{n}", False)]]
            params = [('rise_delay', delay(rng, 2.0, 8.0)), ('fall_delay', delay(rng, 2.0, 8.0)), ('inertial_delay', 'true')]
            insts.append(Inst(f"a{n}", kind, conns, params, vec=[0]))
            n += 1
    for k in range(NTRI):
        i, e = rng.sample(sigs, 2)
        conns = [[(f"d{i[1:]}", False)], [(f"d{e[1:]}", False)], [(f"y{n}", False)]]
        params = [('delay', delay(rng, 1.5, 8.0)), ('inertial_delay', 'true')]
        insts.append(Inst(f"a{n}", 'd_tristate', conns, params))
        n += 1
    return tend, sigs, waves, insts

def main():
    kind, seed, out = sys.argv[1], int(sys.argv[2]), sys.argv[3]
    rng = random.Random(seed)
    tend, sigs, waves, insts = {'seq': build_seq, 'ine': build_ine, 'tsr': build_tsr, 'tsrd': build_tsrd}[kind](rng)
    title = {'seq': "Unknown-valued stimulus on the sequential models, coverage of the unknown-output and jk-evaluation branches",
             'ine': "Inertial-path and tristate reversion branches of d_and, d_nand and d_tristate, random unknown-band stimulus",
             'tsr': "Unknown-valued stimulus on d_tff and d_srff, coverage of the unknown-output and evaluation branches",
             'tsrd': "Directed set, reset, clock and data sequence on d_tff and d_srff"}[kind]
    desc = {'seq': ["* Tests: d_dff, d_jkff, d_dlatch and d_srlatch with random three-level (0, 5, 2.5 V) pwl",
                    "* stimulus so inputs sit in the adc unknown band, set and reset tied together in four instances",
                    "* of each model so they change at the same time (generated from seed %d)." % seed,
                    "* ngspice 47 source: xspice/icm/digital/{d_dff,d_jkff,d_dlatch,d_srlatch}/cfunc.mod."],
            'ine': ["* Tests: inertial_delay=true on d_and, d_nand (2..4 inputs) and d_tristate with fast three-level",
                    "* (0, 5, 2.5 V) pwl pulse trains shorter than the delays (generated from seed %d).",
                    "* ngspice 47 source: xspice/icm/digital/{d_and,d_nand,d_tristate}/cfunc.mod."],
            'tsr': ["* Tests: d_tff and d_srff with random three-level (0, 5, 2.5 V) pwl stimulus so the toggle,",
                    "* S, R, clock, set and reset inputs sit in the adc unknown band, set and reset tied together",
                    "* in four instances of each model, set high with reset unknown at the start (and the mirror",
                    "* image) with ic=2 (generated from seed %d).",
                    "* ngspice 47 source: xspice/icm/digital/{d_tff,d_srff}/cfunc.mod."],
            'tsrd': ["* Tests: d_tff and d_srff under one scripted 10 ns step sequence (TSR_SCRIPT in",
                     "* generate_coverage_decks.py): every S/R and toggle evaluation on a clock edge, clock to",
                     "* unknown and back, every set/reset change with the other line low, high and unknown,",
                     "* the clock blocked by set, data changes alone, tied set and reset with the output",
                     "* unknown, set/reset releases that find the output unknown (sset and srst through",
                     "* adc2, which has no unknown band), NULL set/reset; each instance also with out NULL",
                     "* and with Nout NULL; delays from seed %d.",
                     "* ngspice 47 source: xspice/icm/digital/{d_tff,d_srff}/cfunc.mod."]}[kind]
    if kind == 'ine': desc[1] = desc[1] % seed
    if kind == 'tsr': desc[3] = desc[3] % seed
    if kind == 'tsrd': desc[6] = desc[6] % seed
    lines = [title] + desc
    for s in sigs: lines.append(pwl(s, waves[s]))
    used = set()
    for i in insts:
        for c in i.conns:
            for n, _ in c: used.add(n)
    adcs = []
    for s in sigs:
        dn = f"d{s[1:]}" if kind == 'ine' else f"d_{s}"
        if dn in used:
            am = 'adc2' if kind == 'tsrd' and s in TSR_SHARP else 'adc1'
            adcs.append((f"ab_{s}", s, dn)); lines.append(f"ab_{s} [{s}] [{dn}] {am}")
    for i in insts: lines.append(deck_text(i))
    lines.append(".model adc1 adc_bridge (in_low=1.5 in_high=3.5)")
    if kind == 'tsrd': lines.append(".model adc2 adc_bridge (in_low=2.5 in_high=2.5)")
    lines.append(f".tran 0.5n {tend*1e9:g}n")
    lines.append(".end")
    open(f"{out}/{ {"seq":"seq_unknown","ine":"inertial_unknown","tsr":"tff_srff_unknown","tsrd":"tff_srff_directed"}[kind]}.cir", "w").write("\n".join(lines) + "\n")
    cpp = [f'            adc("{a}", "{p}", "{d}"),' for a, p, d in adcs]
    cpp += [cpp_entry(i) + ("," if k < len(insts) - 1 else "}});") for k, i in enumerate(insts)]
    open(f"{out}/{kind}.cpp.txt", "w").write("\n".join(cpp) + "\n")

main()
