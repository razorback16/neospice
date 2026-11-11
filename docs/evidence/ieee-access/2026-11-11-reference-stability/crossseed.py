"""Cross-seed the unstable MISMATCH fixtures: run 47 with .nodeset at neospice's OP, and neospice with .nodeset at 47's OP.
If each lands on the other's solution, the circuit has (at least) two operating points and the difference is basin selection."""
import json, os, re, subprocess, sys
RUN = os.path.expanduser(sys.argv[1]); OUT = os.path.expanduser('~/Codes/corpus/crossseed'); os.makedirs(OUT, exist_ok=True)
NG = os.path.expanduser('~/Codes/neospice/third_party/ngspice47-reference/cli/bin/ngspice')
NEO = os.path.expanduser('~/Codes/neospice-corpus/build/neospice')
def ok(a, b, cur): return abs(a - b) <= 1e-3 * abs(b) + (1e-9 if cur else 1e-6)
def ng_values(deck):
    p = subprocess.run([NG, '-n', '-D', 'ngbehavior=psa', '-b', deck], capture_output=True, text=True, errors='replace', timeout=120, cwd=os.path.dirname(deck))
    vals = {}
    for l in p.stdout.splitlines():
        m = re.match(r'^\s+(\S+)\s+([-+]?[0-9][-+0-9.eE]*)\s*$', l)
        if m:
            n = m.group(1).lower()
            if n.endswith('#branch'): n = 'i(' + n[:-7] + ')'
            elif not n.startswith(('v(', 'i(')): n = f'v({n})'
            vals[n] = float(m.group(2))
    return vals
def neo_values(deck):
    raw = deck[:-4] + '.raw'
    p = subprocess.run([NEO, deck, '-D', 'ngbehavior=psa', '-o', raw], capture_output=True, text=True, errors='replace', timeout=120, cwd=os.path.dirname(deck))
    if p.returncode: return {}
    data = open(raw, 'rb').read(); txt = data.decode('latin1')
    names = re.findall(r'^\s*\d+\s+(\S+)\s+\S+', txt.split('\nVariables:')[1].split('Binary:')[0].split('Values:')[0], re.M)
    if 'Binary:' in txt:
        import struct
        off = data.index(b'Binary:\n') + 8
        v = struct.unpack(f'<{len(names)}d', data[off:off + 8 * len(names)])
    else:
        v = [float(x.split()[-1]) for x in txt.split('Values:')[1].split('\n')[1:len(names) + 1]]
    return {n.lower(): x for n, x in zip(names, v)}
def seeded(fix, vals, tag):
    src = open(fix).read()
    ns = ''.join(f'.nodeset {k}={v!r}\n' for k, v in vals.items() if k.startswith('v(') and k != 'v(0)')
    deck = os.path.join(OUT, tag + '.cir'); open(deck, 'w').write(re.sub(r'(?im)^\.op\s*$', ns + '.op', src)); return deck
def agree(got, want, keys):
    bad = [k for k in keys if k not in got or not ok(got[k], want[k], k.startswith('i('))]
    return len(bad) == 0, [(k, got.get(k), want[k]) for k in bad[:2]]
for c in os.scandir(RUN + '/cases'):
    for v in os.scandir(c.path):
        p = v.path + '/comparison.json'
        if not os.path.exists(p): continue
        r = json.load(open(p))
        if r.get('status') != 'MISMATCH' or 'tube' in r['identity']['file']: continue
        neo, ref = r['neospice']['values'], r['reference']['values']; keys = r['required_signals']; tag = c.name[8:20] + v.name[:3]
        fix = v.path + '/fixture.cir'
        res = []
        for sname, seed in (('neoOP', neo), ('47OP', ref)):
            g = ng_values(seeded(fix, seed, tag + '-ng-' + sname)); n = neo_values(seeded(fix, seed, tag + '-neo-' + sname))
            same, bad = agree(n, g, keys)
            res.append(f"seed={sname}: same={same} {bad if not same else ''}")
        print(f"{r['identity']['name']:16s} " + ' | '.join(res), flush=True)
