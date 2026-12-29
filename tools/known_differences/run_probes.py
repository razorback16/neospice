#!/usr/bin/env python3
"""Run each known-difference probe deck through ngspice 47 and neospice and classify it.

Usage: run_probes.py --neospice BIN --ngspice BIN --output DIR [ID ...]

Classes: FIXED (both run and every listed signal agrees to 1e-6 relative),
SILENT (both run and a signal differs), LENIENT (47 rejects, neospice runs),
NEO_FAILS (47 runs, neospice refuses), BOTH_REJECT, and 47_DEFECT (a SILENT or
LENIENT probe whose item cites a proven ngspice 47 defect).
"""
import argparse, json, os, re, struct, subprocess, sys
KD = os.path.dirname(os.path.abspath(__file__))
ap = argparse.ArgumentParser()
ap.add_argument('--neospice', required=True)
ap.add_argument('--ngspice', required=True)
ap.add_argument('--output', required=True)
ap.add_argument('ids', nargs='*')
args = ap.parse_args()
NG = os.path.abspath(args.ngspice); NEO = os.path.abspath(args.neospice)
ONLY = set(args.ids)
items = json.load(open(os.path.join(KD, 'items.json')))
out = os.path.join(os.path.abspath(args.output), 'out'); os.makedirs(out, exist_ok=True)

def read_raw(path):
    try: b = open(path, 'rb').read()
    except OSError: return []
    plots = []; pos = 0
    while True:
        i = b.find(b'Title:', pos)
        if i < 0: break
        j = b.find(b'Binary:\n', i)
        if j < 0: break
        hdr = b[i:j].decode('latin1').split('\n')
        nv = npts = 0; cplx = False; names = []; inv = False; name = ''
        for ln in hdr:
            if ln.startswith('Plotname:'): name = ln.split(':',1)[1].strip()
            elif ln.startswith('Flags:'): cplx = 'complex' in ln
            elif ln.startswith('No. Variables:'): nv = int(ln.split(':')[1])
            elif ln.startswith('No. Points:'): npts = int(ln.split(':')[1])
            elif ln.startswith('Variables:'):
                inv = True
                rest = ln.split(':',1)[1].strip()
                if rest: p = rest.split(); names.append((p[1], p[2]))
            elif inv and ln.strip():
                p = ln.split(); 
                if len(p) >= 3: names.append((p[1], p[2]))
        w = 16 if cplx else 8
        start = j + 8; n = nv * npts
        data = b[start:start + n * w]
        npts = min(npts, len(data) // (w * max(nv,1)))
        n = nv * npts
        vals = struct.unpack('<%dd' % (n * (2 if cplx else 1)), data[:n * w])
        cols = {}
        for k, (nm, ty) in enumerate(names):
            if cplx: cols[(nm, ty)] = [complex(vals[2*(p*nv+k)], vals[2*(p*nv+k)+1]) for p in range(npts)]
            else: cols[(nm, ty)] = [vals[p*nv+k] for p in range(npts)]
        plots.append(dict(name=name, npts=npts, cplx=cplx, cols=cols))
        pos = start + n * w
    return plots

def norm(nm, ty):
    n = nm.lower()
    if n.endswith('#branch'): return 'i(%s)' % n[:-7]
    if ty == 'voltage' and not n.startswith('v('): return 'v(%s)' % n
    return n

def vecs(plot):
    d = {}
    for (nm, ty), v in plot['cols'].items(): d[norm(nm, ty)] = v
    return d

def run(cmd, timeout=180):
    """Exit status, output and process id of a command."""
    p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
                         errors="replace", cwd=KD)
    try:
        o, e = p.communicate(timeout=timeout)
        return p.returncode, o + e, p.pid
    except subprocess.TimeoutExpired:
        p.kill(); p.communicate()
        return 124, 'TIMEOUT', p.pid

NGBAD = re.compile(r'unable to find definition|not available as an intrinsic|repeat start time|Mismatch of|include statement failed|incomplete or empty|timestep too small|run simulation\(s\) aborted|Error on line|fatal error|no data saved|could not be simulated|doAnalyses|Fatal|unknown subckt|Undefined parameter|unknown parameter|could not find a valid modelname|too many nodes|no such function|Error:', re.I)

def modeflags(mode):
    return [] if mode == 'default' else ['-D', 'ngbehavior=' + mode]

res = []
for it in items:
    if ONLY and it['id'] not in ONLY: continue
    deck = os.path.join(KD, 'decks', it['deck'])
    ngraw = os.path.join(out, it['id'] + '.ng.raw'); neoraw = os.path.join(out, it['id'] + '.neo.raw')
    for f in (ngraw, neoraw):
        if os.path.exists(f): os.remove(f)
    rc1, o1, pid = run([NG, '-n', '-b'] + modeflags(it['mode']) + ['-r', ngraw, deck])
    # The random sources of 47 start from its process id.
    rnd = ['-D', 'rndprocess=%d' % pid] if it.get('random') else []
    rc2, o2, _ = run([NEO, deck] + modeflags(it['mode']) + rnd + ['-o', neoraw])
    ngp = read_raw(ngraw); neop = read_raw(neoraw)
    ng_ok = bool(ngp) and ngp[-1]['npts'] > 0 and not NGBAD.search(o1)
    ng_partial = bool(ngp) and NGBAD.search(o1) is not None
    neo_ok = rc2 == 0 and bool(neop) and neop[-1]['npts'] > 0
    r = dict(id=it['id'], mode=it['mode'], desc=it['desc'], deck=it['deck'])
    r['ng_msg'] = ' | '.join([l.strip() for l in o1.splitlines() if NGBAD.search(l)][:2])[:200]
    r['neo_msg'] = ' | '.join([l.strip() for l in o2.splitlines() if l.strip() and 'parse=' not in l][:2])[:200]
    if not r['ng_msg'] and not ng_ok: r['ng_msg'] = 'no output, rc=%d' % rc1
    r['neo_unsupported'] = bool(re.search('nsupported|not implemented|not supported', o2))
    if it.get('expect_47') == 'defect':
        pass
    if not ng_ok and not neo_ok: cls = 'BOTH_REJECT'
    elif not ng_ok and neo_ok: cls = 'LENIENT'
    elif ng_ok and not neo_ok: cls = 'NEO_FAILS'
    else:
        a = vecs(ngp[-1]); b = vecs(neop[-1])
        worst = 0.0; detail = []; ok = True
        if ngp[-1]['npts'] != neop[-1]['npts']:
            ok = False; detail.append('points ng=%d neo=%d' % (ngp[-1]['npts'], neop[-1]['npts']))
        else:
            for s in it['signals']:
                if s not in a or s not in b:
                    ok = False; detail.append('missing %s (ng:%s neo:%s)' % (s, s in a, s in b)); continue
                ab = 1e-12 if s.startswith('i(') else 1e-9
                for k, (x, y) in enumerate(zip(a[s], b[s])):
                    d = abs(x - y); lim = 1e-6 * abs(y) + ab
                    if d > lim:
                        ok = False; detail.append('%s[%d] ng=%.9g neo=%.9g' % (s, k, x.real if isinstance(x, complex) else x, y.real if isinstance(y, complex) else y)); break
                else:
                    detail.append('%s ok(last ng=%.9g)' % (s, (a[s][-1].real if isinstance(a[s][-1], complex) else a[s][-1])))
        cls = 'FIXED' if ok else 'SILENT'
        r['detail'] = '; '.join(detail)[:400]
        r['nplots'] = (len(ngp), len(neop))
    if cls in ('SILENT', 'LENIENT') and it.get('defect47'):
        r['class_observed'] = cls; cls = '47_DEFECT'; r['proof'] = it['defect47']
    r['class'] = cls; r['ng_rc'] = rc1; r['neo_rc'] = rc2
    res.append(r)
    print('%-22s %-11s %s' % (it['id'], cls, (r.get('detail') or ('ng:' + r['ng_msg'] + ' neo:' + r['neo_msg']))[:200]), flush=True)
json.dump(res, open(os.path.join(os.path.abspath(args.output), 'results.json'), 'w'), indent=1)
import collections
print(dict(collections.Counter(r['class'] for r in res)))
