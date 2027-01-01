"""Rerun neospice on every fixture of a finished run and compare the raw bytes. allneo.py BIN OUT JOBS"""
import json,subprocess,os,sys,tempfile,hashlib,shutil
from concurrent.futures import ThreadPoolExecutor
B=os.path.expanduser('~/Codes/neospice-ms-bench'); R=B+'/corpus-run-5c166a42/cases/'
fx=json.load(open(B+'/corpus-run-5c166a42/run.json'))['fixtures']; env=dict(os.environ,OMP_NUM_THREADS='1',OPENBLAS_NUM_THREADS='1')
fx=fx[::200] if len(sys.argv)>4 else fx
def body(p):
    if not os.path.exists(p): return None
    b=open(p,'rb').read(); i=b.find(b'Binary:'); h=b[:i].split(b'\n'); return b'\n'.join(l for l in h if not l.startswith((b'Date',b'Title')))+b[i:]
def run(f):
    d=R+f['case_id']+'/'+f['variant']; o=json.load(open(d+'/neospice.json')); w=tempfile.mkdtemp(); c=[sys.argv[1]]+o['command'][1:]; c[c.index('-o')+1]=w+'/o.raw'
    try: rc=subprocess.run(c,cwd=w,env=env,capture_output=True,timeout=120).returncode
    except subprocess.TimeoutExpired: rc='timeout'
    new,old=body(w+'/o.raw'),body(d+'/neospice.raw'); r=None
    if new!=old or (rc!=o['returncode'] and rc!='timeout'):
        k="ieee-v031/"+sys.argv[2]+'/'+f['case_id']+'_'+f['variant']+'.raw'; r=(f['case_id']+'/'+f['variant'],o['returncode'],rc)
        if os.path.exists(w+'/o.raw'): shutil.copy(w+'/o.raw',k)
    shutil.rmtree(w); return r
os.makedirs("ieee-v031/"+sys.argv[2],exist_ok=True)
with ThreadPoolExecutor(int(sys.argv[3])) as ex: ch=[r for r in ex.map(run,fx) if r]
json.dump(ch,open("ieee-v031/"+sys.argv[2]+'.json','w')); print('fixtures',len(fx),'changed',len(ch))
