#!/usr/bin/env python3
"""Regenerate every migrated device from the ngspice 47 (and v42) source and count
how many committed lines are unchanged tool output. Writes OUTDIR/summary.json."""
import subprocess,sys,json,os,pathlib,re,tempfile
R=pathlib.Path(__file__).resolve().parents[5]; O=pathlib.Path(sys.argv[1])  # usage: migrator_diff.py OUTDIR
S47=R/'third_party/ngspice47-reference/source/src/spicelib/devices'; S42=pathlib.Path.home()/'Codes/ngspice/src/spicelib/devices'
MAP={'hisimhv':'hisimhv1'}
def norm(p): return [re.sub(r'\s+',' ',l).strip() for l in p.read_text(errors='replace').splitlines() if l.strip()]
def same(a,b):
    with tempfile.NamedTemporaryFile('w',delete=False) as f: f.write('\n'.join(a)+'\n'); x=f.name
    with tempfile.NamedTemporaryFile('w',delete=False) as f: f.write('\n'.join(b)+'\n'); y=f.name
    o=subprocess.run(['diff','--unchanged-line-format=%L','--old-line-format=','--new-line-format=',x,y],capture_output=True,text=True).stdout
    os.unlink(x);os.unlink(y); return o.count('\n')
out={}
for d in sorted((R/'tools/descriptors').glob('*.yaml')):
    n=d.stem; rec={}
    for tag,src in (('47',S47),('42',S42)):
        od=O/tag/n; od.mkdir(parents=True,exist_ok=True)
        r=subprocess.run([sys.executable,'-m','ngspice_migrate',str(d),str(src/MAP.get(n,n)),str(od)],cwd=R/'tools',capture_output=True,text=True,env={**os.environ,'PYTHONDONTWRITEBYTECODE':'1'})
        c=R/'src/devices'/n; tot=gen=sm=0; files={}
        if r.returncode==0 and c.is_dir():
            for g in sorted(od.iterdir()):
                k=c/g.name
                if g.is_file() and k.is_file() and g.suffix in('.cpp','.hpp','.h'):
                    a=norm(g);b=norm(k);u=same(a,b);tot+=len(b);gen+=len(a);sm+=u;files[g.name]=[len(a),len(b),u]
        rec[tag]={'rc':r.returncode,'err':r.stderr[-300:] if r.returncode else '','committed_lines':tot,'generated_lines':gen,'unchanged':sm,'files':files}
    out[n]=rec
    print(f"{n:10s} rc47={rec['47']['rc']} rc42={rec['42']['rc']} committed={rec['47']['committed_lines']:6d} same47={rec['47']['unchanged']:6d} same42={rec['42']['unchanged']:6d}",rec['47']['err'][-120:].replace('\n',' '))
json.dump(out,open(O/'summary.json','w'),indent=1)
