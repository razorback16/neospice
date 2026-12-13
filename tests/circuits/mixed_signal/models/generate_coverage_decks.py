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
    tend, sigs, waves, insts = (build_seq if kind == 'seq' else build_ine)(rng)
    title = {'seq': "Unknown-valued stimulus on the sequential models, coverage of the unknown-output and jk-evaluation branches",
             'ine': "Inertial-path and tristate reversion branches of d_and, d_nand and d_tristate, random unknown-band stimulus"}[kind]
    desc = {'seq': ["* Tests: d_dff, d_jkff, d_dlatch and d_srlatch with random three-level (0, 5, 2.5 V) pwl",
                    "* stimulus so inputs sit in the adc unknown band, set and reset tied together in four instances",
                    "* of each model so they change at the same time (generated from seed %d)." % seed,
                    "* ngspice 47 source: xspice/icm/digital/{d_dff,d_jkff,d_dlatch,d_srlatch}/cfunc.mod."],
            'ine': ["* Tests: inertial_delay=true on d_and, d_nand (2..4 inputs) and d_tristate with fast three-level",
                    "* (0, 5, 2.5 V) pwl pulse trains shorter than the delays (generated from seed %d).",
                    "* ngspice 47 source: xspice/icm/digital/{d_and,d_nand,d_tristate}/cfunc.mod."]}[kind]
    if kind == 'ine': desc[1] = desc[1] % seed
    lines = [title] + desc
    for s in sigs: lines.append(pwl(s, waves[s]))
    used = set()
    for i in insts:
        for c in i.conns:
            for n, _ in c: used.add(n)
    adcs = []
    for s in sigs:
        dn = f"d_{s}" if kind == 'seq' else f"d{s[1:]}"
        if dn in used:
            adcs.append((f"ab_{s}", s, dn)); lines.append(f"ab_{s} [{s}] [{dn}] adc1")
    for i in insts: lines.append(deck_text(i))
    lines.append(".model adc1 adc_bridge (in_low=1.5 in_high=3.5)")
    lines.append(f".tran 0.5n {tend*1e9:g}n")
    lines.append(".end")
    open(f"{out}/{ {"seq":"seq_unknown","ine":"inertial_unknown"}[kind]}.cir", "w").write("\n".join(lines) + "\n")
    cpp = [f'            adc("{a}", "{p}", "{d}"),' for a, p, d in adcs]
    cpp += [cpp_entry(i) + ("," if k < len(insts) - 1 else "}});") for k, i in enumerate(insts)]
    open(f"{out}/{kind}.cpp.txt", "w").write("\n".join(cpp) + "\n")

main()
