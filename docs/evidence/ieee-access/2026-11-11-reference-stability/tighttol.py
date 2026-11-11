"""Diagnostic: rerun the unstable MISMATCH fixtures on both simulators with identical tightened tolerances."""
import json, glob, os, re, subprocess, sys
sys.path.insert(0, os.path.expanduser('~/Codes/neospice-corpus/tools'))
from compare_kicad_models import parse_raw_file
RUN = os.path.expanduser('~/Codes/corpus/final-83c3266/cases')
NG = os.path.expanduser('~/Codes/neospice/third_party/ngspice47-reference/cli/bin/ngspice')
SPINIT = os.path.expanduser('~/Codes/neospice/third_party/ngspice47-reference/cli/share/ngspice/scripts/spinit')
NEO = os.path.expanduser('~/Codes/neospice-corpus/build/neospice')
OUT = os.path.expanduser('~/Codes/corpus/tighttol'); os.makedirs(OUT, exist_ok=True)
OPTS = {'default': '', 'r1e-6': '.options reltol=1e-6', 'r1e-9': '.options reltol=1e-9 vntol=1e-12 abstol=1e-18'}
def vals(raw):
    try: r = parse_raw_file(raw)
    except Exception as e: return None
    return r
for f in sorted(glob.glob(RUN + '/*/isolated_driven/comparison.json')):
    c = json.load(open(f))
    if c['status'] != 'MISMATCH' or 'tube' in c['identity']['file']: continue
    name = c['identity']['name']; d = os.path.dirname(f)
    deck = open(d + '/fixture.cir').read()
    sig = c['required_signals']
    line = [name]
    for tag, opt in OPTS.items():
        t = deck.replace('\n.end', '\n' + opt + '\n.end') if opt else deck
        p = f'{OUT}/{name}-{tag}.cir'; open(p, 'w').write(t)
        e = dict(os.environ, SPICE_SCRIPTS=os.path.dirname(SPINIT))
        subprocess.run([NG, '-n', '-D', 'ngbehavior=psa', '-b', p, '-r', p[:-4] + '.ng.raw'], capture_output=True, timeout=120, cwd=OUT)
        subprocess.run([NEO, p, '-D', 'ngbehavior=psa', '-o', p[:-4] + '.neo.raw'], capture_output=True, timeout=120, cwd=OUT)
        a = vals(p[:-4] + '.ng.raw'); b = vals(p[:-4] + '.neo.raw')
        out = []
        for s in ('v(net_100)',) if 'v(net_100)' in sig else sig[:1]:
            def g(r):
                return None if not r else r.get(s)
            out.append(f'{tag}: ng={g(a):.7g} neo={g(b):.7g}' if g(a) is not None and g(b) is not None else f'{tag}: ng={g(a)} neo={g(b)}')
        line.append(' '.join(out))
    print(' | '.join(line), flush=True)
